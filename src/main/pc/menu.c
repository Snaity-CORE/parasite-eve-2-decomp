/*
 * The PC port's pause menu, for native builds only (the port compiles it as
 * an extra unit of the main image): Esc, or a controller's Guide button,
 * freezes the game and opens the game's own option dialogs over its last
 * picture, dimmed: Resume, Options (the host's settings, in a panel of the
 * game's options' look for each category), Quit to title (the game's soft
 * reset), Quit game, the last two confirmed with a Yes and No of its own.
 *
 * While it is open the main loop runs no game task: each frame runs only
 * the menu's own task list, draws its ordering table over the saved
 * picture and shows it (gamemain.c calls pcMenuFrame); it opens only where
 * the game loop draws the frames (gameplay, the title screen), not over
 * movies. The host asks for it and quits the game (the host's
 * pause_menu.rs).
 */
#ifdef PC_PORT

#include <psyq/sys/types.h>
#include <psyq/libgte.h>
#include <psyq/libgpu.h>

#include "common.h"
#include "main/display.h"
#include "main/display_types.h"
#include "main/fs.h"
#include "main/mc.h"
#include "main/mem.h"
#include "main/pad.h"
#include "main/sound.h"
#include "main/sound_ids.h"
#include "main/task.h"
#include "main/text.h"
#include "main/ui.h"
#include "main/ui_types.h"
#include "../display.h"
#include "../fs.h"
#include "../mc.h"
#include "../task.h"
#include "pc/ui_scene.h"

/* The host's side (pause_menu.rs). */
extern void pc_menu_available(s32 available);
extern s32 pc_menu_requested(void);
extern void pc_menu_taken(void);
extern s32 pc_menu_confirms_quit(void);
extern void pc_menu_quit(void);

/* The host's settings (settings.rs): categories, their rows, each row's
 * label and choices (NULL past the last; -1 the current one). */
extern s32       pc_options_categories(void);
extern const u8* pc_options_category(s32 category, s32 title);
extern s32       pc_options_count(s32 category);
extern const u8* pc_options_label(s32 category, s32 row);
extern const u8* pc_options_choice(s32 category, s32 row, s32 choice);
extern s32       pc_options_needs_restart(s32 category, s32 row, s32 ever);
extern const u8* pc_options_restart_text(void);
extern void      pc_options_change(s32 category, s32 row, s32 delta);
extern void      pc_options_save(void);
extern const u8* pc_options_category_help(s32 category);
extern const u8* pc_options_help(s32 category, s32 row);
extern const u8* pc_options_restart_prompt_text(s32 which);
extern s32       pc_options_restart_pending(void);
extern void      pc_options_restart_later(void);
extern void      pc_options_restart(void);
extern s32       pc_options_move(s32 category, s32 row, s32 delta);
extern void      pc_options_activate(s32 category, s32 row);
extern const u8* pc_options_header(s32 category, s32 column);
extern void      pcUiListSetTopInset(UiList* list, const UiPanel* panel, s32 inset);
extern void      pcUiDrawListHighlight(const UiList* list, UiPanel* panel, s32 rowBottom);

/* ui.c: the shared option-dialog state, kept across the menu. */
extern void pcUiSaveState(void);
extern void pcUiRestoreState(void);
extern void pcUiSelectDialogRow(s32 row);

/* The Options' first category, Game: the game's own options, as its
 * Configuration screen sets them (options.c in the fork's options overlay,
 * not loaded over the field), kept in the save and applied at once. The
 * game's button layout and movement are left out: PE2PC's Controls and its
 * movement setting do their work. The other categories are the host's. */
enum {
    PC_MENU_GAME_SOUND,
    PC_MENU_GAME_MUSIC,
    PC_MENU_GAME_CURSOR,
    PC_MENU_GAME_VIBRATION,
    PC_MENU_GAME_ROWS,
};

static u8 _gPcMenuGameText[]      = "Game";
static u8 _gPcMenuGameTitle[]     = "GAME";
static u8 _gPcMenuSoundText[]     = "Sound";
static u8 _gPcMenuStereoText[]    = "Stereo";
static u8 _gPcMenuMonoText[]      = "Mono";
static u8 _gPcMenuMusicText[]     = "Music";
static u8 _gPcMenuMusic3Text[]    = "3";
static u8 _gPcMenuMusic2Text[]    = "2";
static u8 _gPcMenuMusic1Text[]    = "1";
static u8 _gPcMenuOffText[]       = "Off";
static u8 _gPcMenuCursorText[]    = "Cursor";
static u8 _gPcMenuMemoryText[]    = "Memory";
static u8 _gPcMenuStandardText[]  = "Standard";
static u8 _gPcMenuVibrationText[] = "Vibration";
static u8 _gPcMenuOnText[]        = "On";
static u8 _gPcMenuGameHelp[]       = "The game's own options: sound,\nmusic, cursor and vibration.";
static u8 _gPcMenuSoundHelp[]      = "Stereo or mono sound.";
static u8 _gPcMenuMusicHelp[]      = "The music's volume.";
static u8 _gPcMenuCursorHelp[]     = "Memory: the menus' cursor stays\nwhere it was left.";
static u8 _gPcMenuVibrationHelp[]  = "Whether the game makes the\ncontroller vibrate.";
static u8* const _gPcMenuGameHelps[] = { _gPcMenuSoundHelp, _gPcMenuMusicHelp, _gPcMenuCursorHelp, _gPcMenuVibrationHelp };

static u8* const _gPcMenuGameLabels[PC_MENU_GAME_ROWS] = { _gPcMenuSoundText, _gPcMenuMusicText, _gPcMenuCursorText, _gPcMenuVibrationText };
static u8* const _gPcMenuSoundChoices[]     = { _gPcMenuStereoText, _gPcMenuMonoText, NULL };
static u8* const _gPcMenuMusicChoices[]     = { _gPcMenuMusic3Text, _gPcMenuMusic2Text, _gPcMenuMusic1Text, _gPcMenuOffText, NULL };
static u8* const _gPcMenuCursorChoices[]    = { _gPcMenuMemoryText, _gPcMenuStandardText, NULL };
static u8* const _gPcMenuVibrationChoices[] = { _gPcMenuOnText, _gPcMenuOffText, NULL };
static u8* const* const _gPcMenuGameChoices[PC_MENU_GAME_ROWS] = {
    _gPcMenuSoundChoices, _gPcMenuMusicChoices, _gPcMenuCursorChoices, _gPcMenuVibrationChoices,
};

/// The save's byte for a Game row.
static s8* _pcMenuGameValue(s32 row)
{
    McSaveState* state;

    state = &gMcSaveData[MEMORY_CARD_SAVE_LIVE].state;
    switch (row) {
        case PC_MENU_GAME_SOUND:
            return &state->soundMode;
        case PC_MENU_GAME_MUSIC:
            return &state->musicVolume;
        case PC_MENU_GAME_CURSOR:
            return &state->cursorMode;
        default:
            return &state->vibration;
    }
}

static s32 _pcMenuGameChoiceCount(s32 row)
{
    s32 count;

    for (count = 0; _gPcMenuGameChoices[row][count] != NULL; count++) {
    }
    return count;
}

/// Changes a Game row by `delta`, wrapping as the game's rows do, and
/// applies it as the game's screen does.
static void _pcMenuGameChange(s32 row, s32 delta)
{
    s8* value;
    s32 count;
    s32 next;

    value = _pcMenuGameValue(row);
    count = _pcMenuGameChoiceCount(row);
    next  = (*value + delta + count) % count;
    *value = next;
    if (row == PC_MENU_GAME_SOUND) {
        sndOutputSetStereo(next == MEMORY_CARD_OPTION_SOUND_MONO ? SOUND_OUTPUT_MONO : SOUND_OUTPUT_STEREO);
    } else if (row == PC_MENU_GAME_MUSIC) {
        midiApplyMusicVolume(MIDI_MUSIC_VOLUME_SAVED);
    }
}

/* The Options' categories as the menu shows them: Game, then the host's. */
static s32 _pcMenuCategories(void)
{
    return pc_options_categories() + 1;
}

static const u8* _pcMenuCategory(s32 category, s32 title)
{
    if (category == 0) {
        return title ? _gPcMenuGameTitle : _gPcMenuGameText;
    }
    return pc_options_category(category - 1, title);
}

static s32 _pcMenuRowCount(s32 category)
{
    return category == 0 ? PC_MENU_GAME_ROWS : pc_options_count(category - 1);
}

static const u8* _pcMenuRowLabel(s32 category, s32 row)
{
    return category == 0 ? _gPcMenuGameLabels[row] : pc_options_label(category - 1, row);
}

/// A row's choice `choice` (NULL past the last), or its current one for -1.
static const u8* _pcMenuRowChoice(s32 category, s32 row, s32 choice)
{
    s32 value;

    if (category != 0) {
        return pc_options_choice(category - 1, row, choice);
    }
    if (choice < 0) {
        value = *_pcMenuGameValue(row);
        if (value < 0 || value >= _pcMenuGameChoiceCount(row)) {
            value = 0;
        }
        return _gPcMenuGameChoices[row][value];
    }
    return choice < _pcMenuGameChoiceCount(row) ? _gPcMenuGameChoices[row][choice] : NULL;
}

static const u8* _pcMenuCategoryHelp(s32 category)
{
    return category == 0 ? _gPcMenuGameHelp : pc_options_category_help(category - 1);
}

static const u8* _pcMenuRowHelp(s32 category, s32 row)
{
    return category == 0 ? _gPcMenuGameHelps[row] : pc_options_help(category - 1, row);
}

static s32 _pcMenuRowNeedsRestart(s32 category, s32 row, s32 ever)
{
    return category != 0 && pc_options_needs_restart(category - 1, row, ever);
}

static void _pcMenuRowChange(s32 category, s32 row, s32 delta)
{
    if (category == 0) {
        _pcMenuGameChange(row, delta);
    } else {
        pc_options_change(category - 1, row, delta);
    }
}

/// Moves a row up or down within its category (a mod among the mods):
/// the row it is now on, or -1 where nothing moves.
static s32 _pcMenuRowMove(s32 category, s32 row, s32 delta)
{
    return category == 0 ? -1 : pc_options_move(category - 1, row, delta);
}

enum {
    PC_MENU_CLOSED,
    PC_MENU_PAUSE,
    PC_MENU_CONFIRM_TITLE,
    PC_MENU_CONFIRM_QUIT,
    PC_MENU_CATEGORIES,
    PC_MENU_SETTINGS,
    PC_MENU_SAVE,
    PC_MENU_CONFIRM_RESTART,
};

/* What happens once the menu's dialogs have closed. */
enum {
    PC_MENU_THEN_NOTHING,
    PC_MENU_THEN_PAUSE,
    PC_MENU_THEN_CONFIRM_TITLE,
    PC_MENU_THEN_CONFIRM_QUIT,
    PC_MENU_THEN_RESUME,
    PC_MENU_THEN_TITLE,
    PC_MENU_THEN_QUIT,
    PC_MENU_THEN_CATEGORIES,
    PC_MENU_THEN_SETTINGS,
    PC_MENU_THEN_SAVE,
    PC_MENU_THEN_CONFIRM_RESTART,
};

/* The restart prompt's texts (pc_options_restart_prompt_text). */
enum {
    PC_MENU_RESTART_TITLE,
    PC_MENU_RESTART_LATER,
    PC_MENU_RESTART_NOW,
    PC_MENU_RESTART_HELP,
};

static u8 _gPcMenuPauseTitle[]    = "PAUSE";
static u8 _gPcMenuTitleTitle[]    = "QUIT TO TITLE";
static u8 _gPcMenuQuitTitle[]     = "QUIT GAME";
static u8 _gPcMenuResumeText[]    = "Resume";
static u8 _gPcMenuSaveText[]      = "Save";
/* PE2PC's texts in the game's screens (item_menu.c, menu_prompt.c), listed
 * here with the menu's for translators. */
const u8 gPcTextMovedToBox[]  = "Moved to the item box.";
const u8 gPcTextQuantity[]    = "Quantity";
const u8 gPcTextSetNumber[]   = "Set the number with the directional\nbuttons. } button to confirm.";
const u8 gPcTextLevel[]       = "Lv.";
static u8 _gPcMenuOptionsText[]   = "Options";
static u8 _gPcMenuOptionsTitle[]  = "OPTIONS";
static u8 _gPcMenuToTitleText[]   = "Quit to title";
static u8 _gPcMenuQuitGameText[]  = "Quit game";
/* The confirmations' answers: as the game's (main/mc.c), but PE2PC's own,
 * so they follow PE2PC's language and not the disc's. */
static u8 _gPcMenuNoText[]        = "No";
static u8 _gPcMenuYesText[]       = "Yes";

static TaskNode              _gPcMenuTasks;
static UiOptionDialogRequest _gPcMenuRequest;
static UiDialogOption        _gPcMenuOptions[12];
static UiObject*             _gPcMenuDialog;
static s32                   _gPcMenuState;
static s32                   _gPcMenuThen;
/* What each row of the pause dialog does (its rows depend on the game's state). */
static s32 _gPcMenuPauseRows[5];
/* Where leaving the Options goes once the restart prompt says Later. */
static s32 _gPcMenuRestartThen;
/* Opened for the Options alone (the game's Configuration and its menu's
 * Options, pcMenuOpenOptions): the categories first, and Cancel there goes
 * back to the game rather than to the pause dialog. */
static s32 _gPcMenuOptionsRequested;
static s32 _gPcMenuOptionsOnly;
/* Set while the game menu's own panel shows the Options: rows write their
 * help in its help box, as the game's options rows do. */
static s32 _gPcMenuInGamePanel;
/* The settings' last row is fixed below the others (the controls' "Default
 * controls"), and has the cursor. */
static s32 _gPcMenuFooter;
static s32 _gPcMenuFooterFocus;
/* The settings' category shown, its panel and its row list. */
static s32       _gPcMenuCategory;
// The menus' font has no < or >: its guillemets point instead.
static u8        _gPcMenuCaretLeft[]  = "\xAB";
static u8        _gPcMenuCaretRight[] = "\xBB";
// A caret and the gap after it, in pixels; measured with the panel.
static s32       _gPcMenuCaretWidth;
enum { PC_MENU_CARET_GAP_PIXELS = 3 };
static UiObject* _gPcMenuPanel;
static void      _pcMenuDrawSettingRow(UiList* list, UiObject* object);
static UiListRowCallback _gPcMenuSettingRowCallbacks[] = { _pcMenuDrawSettingRow };
static UiList    _gPcMenuSettingList;
/* Where a row's choice is drawn, and each row's widest choice (content pixels). */
static s32 _gPcMenuChoiceX;
static s32 _gPcMenuRowChoiceWidth[64];
/* The game's last picture, shown dimmed behind the menu. */
static u16      _gPcMenuScreen[DISPLAY_SCREEN_WIDTH * DISPLAY_SCREEN_HEIGHT];
static TILE     _gPcMenuDimTile;
static DR_TPAGE _gPcMenuDimMode;
/* Quit to title asked, for gamemain.c's soft reset at the top of its loop. */
static s32 _gPcMenuTitleRequested;
/* Save anywhere ([gameplay] save_anywhere): the main-loop update gameplay
 * last found the player free to save in (pad_input.c), what it does before
 * and after a save, and the save dialog (main/mc.c's) while open. */
static u32       _gPcMenuSaveAllowedAt = (u32)-2;
static void      (*_gPcMenuSavePrepare)(void);
static void      (*_gPcMenuSaveDone)(void);
static UiObject* _gPcMenuSave;

/// Whether the game was free to save in the update before the menu opened.
static s32 _pcMenuCanSave(void)
{
    return gDisplayState.loopCount - _gPcMenuSaveAllowedAt <= 1;
}

/// Whether quitting to the title is possible: what the game's soft reset
/// needs (gamemain.c).
static s32 _pcMenuCanQuitToTitle(void)
{
    return gDisplayState.gameMode == DISPLAY_GAME_ACTIVE && gDisplayState.gameRunning != 0;
}

/// Whether the game is in the field: playing, with no menu or dialog open
/// or pending. Going from room to room (stage.c's DISPLAY_MODE_DESCRIPTOR,
/// a few seconds each time, most of them with the game modal while the
/// room loads) is still the field, and so is the game's own menu over its
/// frozen frame (gPcGameMenuOpen), but not a new area's loading screen
/// (fs.c's gameFlowBeginLoadScreen until it ends). The host's 16:9 view
/// enlarges the scene only then.
int gPcGameMenuOpen;

/// pc_game_in_field when this menu opened: kept while it is up, the picture
/// behind it being the one the game showed.
static s32 _gPcMenuInField;

s32 pc_game_in_field(void)
{
    if (_gPcMenuState != PC_MENU_CLOSED) {
        return _gPcMenuInField;
    }
    if (gPcGameMenuOpen) {
        return 1;
    }
    // The field comes after an area's loading screen: until the first one
    // since the game started, what shows is the title's or the memory card's.
    static s32 areaLoaded;

    if (gDisplayState.gameRunning == 0) {
        areaLoaded = 0;
        return 0;
    }
    if (gCdCmdQueue.bootLoadActive) {
        areaLoaded = 1;
        return 0;
    }
    if (!areaLoaded) {
        return 0;
    }
    if (gDisplayState.pendingMode == DISPLAY_MODE_DESCRIPTOR) {
        return 1;
    }
    // The game's menu asked for (its task sets gPcGameMenuOpen when it
    // starts, a frame later); not the map, which stays 4:3.
    if ((gDisplayState.pendingMode & DISPLAY_MODE_MENU_GROUP_MASK) == DISPLAY_MODE_GAME_MENU_GROUP &&
        gDisplayState.pendingMode != DISPLAY_MODE_MAP) {
        return 1;
    }
    return gDisplayState.gameMode == DISPLAY_GAME_ACTIVE && gDisplayState.pendingMode == DISPLAY_MODE_NONE;
}

/// Whether everything drawn now belongs to the interface: the game's menu
/// is up and the frame is held (no field drawn). The frozen scene is then
/// uploaded to the draw buffer, not drawn, and every packet (panels, the
/// portrait, the weapon icons) is the menu's.
s32 pc_game_all_ui(void)
{
    return gPcGameMenuOpen && (gDisplayState.control.flags.flipMode & 0xF) != DISPLAY_FLIP_FULL;
}

/// Widens `panel` (kept centred) to hold its title: the game's dialogs fit
/// their options only, its titles being short. The title is drawn in the
/// small face from three pixels in, on a tab a little wider.
static void _pcMenuFitTitle(UiPanel* panel, const u8* title)
{
    enum { PC_MENU_TITLE_MARGIN_PIXELS = 16 };
    TextDrawReq request;
    s32         wanted;

    request.glyphTable = TEXT_GLYPH_TABLE_SMALL;
    request.alignment  = TEXT_ALIGNMENT_RIGHT;
    request.x          = 0;
    request.y          = 0;
    textAlignLine(&request, title);
    wanted = -request.x + PC_MENU_TITLE_MARGIN_PIXELS;
    if ((s16)panel->bounds.unsignedRect.w < wanted) {
        panel->bounds.unsignedRect.w = wanted;
        panel->bounds.unsignedRect.x = -(wanted / 2);
    }
}

/// Opens an option dialog on the menu's task list, its cursor on `selected`.
static void _pcMenuOpenDialog(u8* title, u8** labels, s32 count, s32 selected)
{
    TaskNode* previous;
    s32       i;

    for (i = 0; i < count; i++) {
        _gPcMenuOptions[i].text = labels[i];
        _gPcMenuOptions[i].next = i + 1 < count ? &_gPcMenuOptions[i + 1] : NULL;
    }
    _gPcMenuRequest.optionCount = count;
    _gPcMenuRequest.options     = _gPcMenuOptions;
    _gPcMenuRequest.title       = (char*)title;
    _gPcMenuRequest.flags       = USER_INTERFACE_OPTION_DIALOG_CANCELLABLE;
    previous                    = taskGetActiveList();
    taskSetActiveList(&_gPcMenuTasks);
    _gPcMenuDialog = uiSpawnOptionDialog(&_gPcMenuRequest, 0, 0, 0);
    taskSetActiveList(previous);
    pcUiSelectDialogRow(selected);
    if (_gPcMenuDialog != NULL) {
        _pcMenuFitTitle(&_gPcMenuDialog->panel, title);
    }
}

static void _pcMenuOpenPause(void)
{
    u8* labels[5];
    s32 count;

    count                       = 0;
    _gPcMenuPauseRows[count]    = PC_MENU_THEN_RESUME;
    labels[count++]             = _gPcMenuResumeText;
    if (_pcMenuCanSave()) {
        _gPcMenuPauseRows[count] = PC_MENU_THEN_SAVE;
        labels[count++]          = _gPcMenuSaveText;
    }
    _gPcMenuPauseRows[count]    = PC_MENU_THEN_CATEGORIES;
    labels[count++]             = _gPcMenuOptionsText;
    if (_pcMenuCanQuitToTitle()) {
        _gPcMenuPauseRows[count] = PC_MENU_THEN_CONFIRM_TITLE;
        labels[count++]          = _gPcMenuToTitleText;
    }
    _gPcMenuPauseRows[count] = PC_MENU_THEN_CONFIRM_QUIT;
    labels[count++]          = _gPcMenuQuitGameText;
    _pcMenuOpenDialog(_gPcMenuPauseTitle, labels, count, 0);
    _gPcMenuState = PC_MENU_PAUSE;
}

static void _pcMenuOpenCategories(void)
{
    u8* labels[12];
    s32 count;
    s32 i;

    count = _pcMenuCategories();
    if (count > ARRAY_SIZE(labels)) {
        count = ARRAY_SIZE(labels);
    }
    for (i = 0; i < count; i++) {
        labels[i] = (u8*)_pcMenuCategory(i, 0);
    }
    // Back from a category, on that category.
    _pcMenuOpenDialog(_gPcMenuOptionsTitle, labels, count, _gPcMenuCategory < count ? _gPcMenuCategory : 0);
    _gPcMenuState = PC_MENU_CATEGORIES;
}

/// Draws a settings row: its label, then its choice between carets on the
/// selected row, "(restart)" beside a change that waits for one; Left and
/// Right change it. Laid out as the game's options rows are (options.c).
/// In the game menu's panel, the selected row's help in its help box.
static u8        _gPcMenuHelpText[256];
static const u8* _gPcMenuHelpSource;

/// Wraps `help` into _gPcMenuHelpText at spaces, so each line fits the help
/// box (the game's prompt draws two lines, each at contentLeft + 2): the
/// lines as written are joined, then broken where the next word would not fit.
static void _pcMenuWrapHelp(const u8* help)
{
    enum { PC_MENU_HELP_INSET_PIXELS = 2 };
    s32 width;
    s32 out;
    s32 lineStart;
    s32 lastSpace;
    u8  c;

    width = 0;
    if (gUiPromptObject != NULL) {
        width = gUiPromptObject->panel.contentRight.signedValue - gUiPromptObject->panel.contentLeft.signedValue -
                2 * PC_MENU_HELP_INSET_PIXELS;
    }
    out       = 0;
    lineStart = 0;
    lastSpace = -1;
    for (; (c = *help) != '\0' && out < (s32)sizeof(_gPcMenuHelpText) - 1; help++) {
        if (c == '\n') {
            c = ' ';
        }
        if (c == ' ' && (out == lineStart || _gPcMenuHelpText[out - 1] == ' ')) {
            continue;
        }
        _gPcMenuHelpText[out]     = c;
        _gPcMenuHelpText[out + 1] = '\0';
        if (width > 0 && lastSpace >= 0 && textMeasureLineWidth(&_gPcMenuHelpText[lineStart]) > width) {
            _gPcMenuHelpText[lastSpace] = '\n';
            lineStart                   = lastSpace + 1;
            lastSpace                   = -1;
        }
        if (c == ' ') {
            lastSpace = out;
        }
        out++;
    }
    _gPcMenuHelpText[out] = '\0';
}

static void _pcMenuShowHelp(UiList* list, UiObject* object, const u8* help)
{
    s32 control;

    control = object->panel.control.word;
    if (_gPcMenuInGamePanel && list->selectedItemIndex == list->currentItemIndex &&
        ((control >> 16) == USER_INTERFACE_PANEL_ACTIVE || control == USER_INTERFACE_PANEL_ACTIVE)) {
        if (help != _gPcMenuHelpSource) {
            _gPcMenuHelpSource = help;
            _pcMenuWrapHelp(help);
        }
        uiSetPromptText(_gPcMenuHelpText, 0, 0);
    }
}

/// Keeps the panel on the screen: a category with more rows than fit
/// scrolls. In the game menu's panel, it also ends above the help box.
static void _pcMenuFitAboveHelp(UiList* list, UiObject* object)
{
    enum {
        PC_MENU_HELP_GAP_PIXELS = 4,
        PC_MENU_TOP_PIXELS      = -104, // the screen's top, centred, with room for the title
        PC_MENU_BOTTOM_PIXELS   = 112,  // the screen's bottom, centred, less the game's margin
    };
    s32 bottom;
    s32 chrome;
    s32 rows;
    s32 inGame;

    inGame = _gPcMenuInGamePanel && gUiPromptObject != NULL;
    bottom = inGame ? gUiPromptObject->panel.bounds.rect.y - PC_MENU_HELP_GAP_PIXELS : PC_MENU_BOTTOM_PIXELS;
    if (object->panel.bounds.rect.y >= PC_MENU_TOP_PIXELS && object->panel.bounds.rect.y + object->panel.bounds.rect.h <= bottom) {
        return;
    }
    if (object->panel.bounds.rect.h > bottom - PC_MENU_TOP_PIXELS) {
        chrome = object->panel.bounds.rect.h - list->visibleRowCount.signedValue * list->rowHeight;
        rows   = (bottom - PC_MENU_TOP_PIXELS - chrome) / list->rowHeight;
        if (rows < 1) {
            rows = 1;
        }
        list->visibleRowCount.signedValue         = rows;
        list->firstVisibleItemIndex.unsignedValue = 0;
        uiFitPanelToList(list, &object->panel);
        list->flags = USER_INTERFACE_LIST_SHARED_ROW_CALLBACK;
    }
    if (inGame) {
        object->panel.bounds.rect.y = bottom - object->panel.bounds.rect.h;
    } else {
        // Centred between the top (room for the title) and the bottom.
        object->panel.bounds.rect.y = PC_MENU_TOP_PIXELS + (bottom - PC_MENU_TOP_PIXELS - object->panel.bounds.rect.h) / 2;
    }
}

static void _pcMenuDrawSettingRow(UiList* list, UiObject* object)
{
    s32       row;
    s32       x;
    s32       y;
    u32       dim;
    const u8* choice;

    row = list->currentItemIndex;
    y   = list->rowTextY.signedValue;
    x   = object->panel.contentLeft.signedValue;
    dim = uiGetTextColor(object, USER_INTERFACE_TEXT_COLOR_DIMMED);
    textDrawUiLine(object, x + 6, y, _pcMenuRowLabel(_gPcMenuCategory, row), list->colorRgb, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    x += _gPcMenuChoiceX;
    choice = _pcMenuRowChoice(_gPcMenuCategory, row, -1);
    // No carets around no choice (an action's row: Confirm does it).
    if (list->selectedItemIndex == row && choice[0] != '\0') {
        textDrawUiLine(object, x, y, _gPcMenuCaretLeft, dim, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
        textDrawUiLine(object, x + _gPcMenuCaretWidth + textMeasureLineWidth(choice) + PC_MENU_CARET_GAP_PIXELS, y,
                       _gPcMenuCaretRight, dim, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    }
    textDrawUiLine(object, x + _gPcMenuCaretWidth, y, choice, uiGetTextColor(object, USER_INTERFACE_TEXT_COLOR_NORMAL),
                   TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    _pcMenuShowHelp(list, object, _pcMenuRowHelp(_gPcMenuCategory, row));
    if (_pcMenuRowNeedsRestart(_gPcMenuCategory, row, 0)) {
        textDrawUiLine(object, x + 2 * _gPcMenuCaretWidth + _gPcMenuRowChoiceWidth[row < ARRAY_SIZE(_gPcMenuRowChoiceWidth) ? row : 0] + 4, y, pc_options_restart_text(),
                       dim, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    }
    if (list->rowInputEnabled == USER_INTERFACE_LIST_ROW_ACTIVE) {
        if (padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, PAD_BUTTON_RIGHT) != 0) {
            sndEvtRequestScriptStart(SOUND_MENU_CURSOR, 0, 0);
            _pcMenuRowChange(_gPcMenuCategory, row, 1);
        } else if (padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, PAD_BUTTON_LEFT) != 0) {
            sndEvtRequestScriptStart(SOUND_MENU_CURSOR, 0, 0);
            _pcMenuRowChange(_gPcMenuCategory, row, -1);
        } else if (_gPcMenuCategory != 0 && padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadConfirmButtonMask) != 0) {
            // A control's row waits for its new key or button.
            sndEvtRequestScriptStart(SOUND_MENU_CONFIRM, 0, 0);
            pc_options_activate(_gPcMenuCategory - 1, row);
        } else if (padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, PAD_BUTTON_L1 | PAD_BUTTON_R1) != 0) {
            // L1 up, R1 down: the row moves, and the cursor with it.
            s32 to;

            to = _pcMenuRowMove(_gPcMenuCategory, row,
                                padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, PAD_BUTTON_L1) != 0 ? -1 : 1);
            if (to >= 0) {
                sndEvtRequestScriptStart(SOUND_MENU_CURSOR, 0, 0);
                list->selectedItemIndex = to;
                if (to < list->firstVisibleItemIndex.signedValue) {
                    list->firstVisibleItemIndex.signedValue = to;
                } else if (to >= list->firstVisibleItemIndex.signedValue + list->visibleRowCount.signedValue) {
                    list->firstVisibleItemIndex.signedValue = to - list->visibleRowCount.signedValue + 1;
                }
            }
        }
    }
}

/// A category's column header ("BUTTON", "KEY"), or NULL for none.
static const u8* _pcMenuHeader(s32 category, s32 column)
{
    return category == 0 ? NULL : pc_options_header(category - 1, column);
}

/// The header above the rows, dimmed, over the labels and the choices.
static void _pcMenuDrawHeader(UiList* list, UiObject* object)
{
    const u8* label;
    const u8* choice;
    s32       x;
    s32       y;
    u32       dim;

    label  = _pcMenuHeader(_gPcMenuCategory, 0);
    choice = _pcMenuHeader(_gPcMenuCategory, 1);
    if (label == NULL || list->topInset == 0) {
        return;
    }
    x   = object->panel.contentLeft.signedValue;
    y   = object->panel.contentTop.signedValue + list->rowHeight;
    dim = uiGetTextColor(object, USER_INTERFACE_TEXT_COLOR_DIMMED);
    textDrawUiLine(object, x + 6, y, label, dim, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    if (choice != NULL) {
        textDrawUiLine(object, x + _gPcMenuChoiceX + _gPcMenuCaretWidth, y, choice, dim, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    }
}

/// The rows, and the fixed last row below them where there is one: Down
/// on the last of the rows moves to it, Up back, Confirm takes it. While
/// it has the cursor, the rows are drawn as an inactive panel's.
static void _pcMenuUpdateRows(UiList* list, UiObject* object)
{
    s32 control;
    s32 wasLast;
    s32 bottom;
    s32 last;
    s32 active;

    if (!_gPcMenuFooter) {
        uiUpdateList(list, &object->panel);
        return;
    }
    control = object->panel.control.word;
    active  = control == USER_INTERFACE_PANEL_ACTIVE;
    wasLast = list->selectedItemIndex == list->itemCount - 1;
    bottom  = object->panel.contentBottom.signedValue;
    last    = _pcMenuRowCount(_gPcMenuCategory) - 1;
    object->panel.contentBottom.signedValue = bottom - list->rowHeight;
    if (_gPcMenuFooterFocus) {
        object->panel.control.word = USER_INTERFACE_PANEL_INACTIVE;
    }
    uiUpdateList(list, &object->panel);
    object->panel.control.word              = control;
    object->panel.contentBottom.signedValue = bottom;
    if (_gPcMenuFooterFocus && active) {
        pcUiDrawListHighlight(list, &object->panel, bottom);
    }
    textDrawUiLine(object, object->panel.contentLeft.signedValue + 6, bottom - 1, _pcMenuRowLabel(_gPcMenuCategory, last),
                   uiGetTextColor(object, USER_INTERFACE_TEXT_COLOR_NORMAL), TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    if (!active || list->scrollDirection != USER_INTERFACE_LIST_STEP_NONE) {
        return;
    }
    if (!_gPcMenuFooterFocus) {
        if (wasLast && padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, PAD_BUTTON_DOWN) != 0) {
            sndEvtRequestScriptStart(SOUND_MENU_CURSOR, 0, 0);
            _gPcMenuFooterFocus = 1;
        }
        return;
    }
    if (padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, PAD_BUTTON_UP) != 0) {
        sndEvtRequestScriptStart(SOUND_MENU_CURSOR, 0, 0);
        _gPcMenuFooterFocus = 0;
    } else if (padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadConfirmButtonMask) != 0) {
        sndEvtRequestScriptStart(SOUND_MENU_CONFIRM, 0, 0);
        pc_options_activate(_gPcMenuCategory - 1, last);
    }
    if (_gPcMenuInGamePanel) {
        const u8* help = _pcMenuRowHelp(_gPcMenuCategory, last);

        if (help != _gPcMenuHelpSource) {
            _gPcMenuHelpSource = help;
            _pcMenuWrapHelp(help);
        }
        uiSetPromptText(_gPcMenuHelpText, 0, 0);
    }
}

/// The settings panel's task: fitted to its rows on its first update, then
/// its title and rows each frame; Cancel publishes a confirm for the menu
/// to close it (as the game's options panel does).
/// Lays the settings panel out for _gPcMenuCategory's rows: fitted to them,
/// columns measured, no wider than the screen, centred and titled.
static void _pcMenuLayoutSettings(UiObject* object)
{
    enum {
        PC_MENU_ROW_HEIGHT_PIXELS     = 16,
        PC_MENU_COLUMN_GAP_PIXELS     = 16,
        PC_MENU_COLUMN_GAP_MIN_PIXELS = 6,
        PC_MENU_SCREEN_MARGIN_PIXELS  = 8,
    };
    UiList*    list;
    const u8*  text;
    s32        rows;
    s32        row;
    s32        choice;
    s32        width;
    s32        labelWidth;
    s32        restartWidth;
    s32        rowWidth;
    s32        widest;
    s32        gap;
    s32        header;

    list = &_gPcMenuSettingList;
    rows                            = _pcMenuRowCount(_gPcMenuCategory);
    header                          = _pcMenuHeader(_gPcMenuCategory, 0) != NULL;
    // With a header, the last row stays below the others (_pcMenuUpdateRows).
    _gPcMenuFooter                  = header;
    _gPcMenuFooterFocus             = 0;
    list->rowCallbacks              = _gPcMenuSettingRowCallbacks;
    // A header takes a row's room above the rows (set below).
    list->itemCount                 = rows + header;
    list->visibleRowCount.unsignedValue = rows + header;
    list->wrapNavigation            = 0;
    list->rowHeight                 = PC_MENU_ROW_HEIGHT_PIXELS;
    list->selectedItemIndex         = 0;
    uiFitPanelToList(list, &object->panel);
    list->flags = USER_INTERFACE_LIST_SHARED_ROW_CALLBACK;
    // Columns: the widest label, then each row's widest choice, with
    // "(restart)" after it on a row that may need one.
    if (rows > ARRAY_SIZE(_gPcMenuRowChoiceWidth)) {
        rows = ARRAY_SIZE(_gPcMenuRowChoiceWidth);
    }
    restartWidth       = textMeasureLineWidth(pc_options_restart_text());
    _gPcMenuCaretWidth = textMeasureLineWidth(_gPcMenuCaretLeft) + PC_MENU_CARET_GAP_PIXELS;
    labelWidth         = 0;
    rowWidth           = 0;
    for (row = 0; row < rows; row++) {
        width = textMeasureLineWidth(_pcMenuRowLabel(_gPcMenuCategory, row));
        if (labelWidth < width) {
            labelWidth = width;
        }
        _gPcMenuRowChoiceWidth[row] = 0;
        for (choice = 0; (text = _pcMenuRowChoice(_gPcMenuCategory, row, choice)) != NULL; choice++) {
            width = textMeasureLineWidth(text);
            if (_gPcMenuRowChoiceWidth[row] < width) {
                _gPcMenuRowChoiceWidth[row] = width;
            }
        }
        width = 2 * _gPcMenuCaretWidth + _gPcMenuRowChoiceWidth[row];
        if (_pcMenuRowNeedsRestart(_gPcMenuCategory, row, 1)) {
            width += 4 + restartWidth;
        }
        if (rowWidth < width) {
            rowWidth = width;
        }
    }
    // No wider than the screen (with the game's eight-pixel margins):
    // a long translation first narrows the gap between the columns,
    // then lets the choices overlap the labels' ends.
    widest = DISPLAY_SCREEN_WIDTH - 2 * PC_MENU_SCREEN_MARGIN_PIXELS -
             (object->panel.bounds.rect.w - (object->panel.contentRight.signedValue - object->panel.contentLeft.signedValue));
    gap = PC_MENU_COLUMN_GAP_PIXELS;
    if (6 + labelWidth + gap + rowWidth + 6 > widest) {
        gap = widest - (6 + labelWidth + rowWidth + 6);
        if (gap < PC_MENU_COLUMN_GAP_MIN_PIXELS) {
            gap = PC_MENU_COLUMN_GAP_MIN_PIXELS;
        }
    }
    _gPcMenuChoiceX = 6 + labelWidth + gap;
    if (_gPcMenuChoiceX + rowWidth + 6 > widest) {
        _gPcMenuChoiceX = widest - rowWidth - 6;
    }
    uiSetPanelContentSize(&object->panel, _gPcMenuChoiceX + rowWidth + 6, 0);
    object->panel.bounds.rect.x = -(object->panel.bounds.rect.w / 2);
    object->panel.bounds.rect.y = -(object->panel.bounds.rect.h / 2);
    _pcMenuFitAboveHelp(list, object);
    if (header) {
        // The rows between the header and the fixed last row.
        list->itemCount = rows - _gPcMenuFooter;
        object->panel.contentBottom.signedValue -= _gPcMenuFooter * list->rowHeight;
        pcUiListSetTopInset(list, &object->panel, list->rowHeight);
        object->panel.contentBottom.signedValue += _gPcMenuFooter * list->rowHeight;
        list->flags = USER_INTERFACE_LIST_SHARED_ROW_CALLBACK;
    }
    _pcMenuFitTitle(&object->panel, _pcMenuCategory(_gPcMenuCategory, 1));
}

static void _pcMenuUpdateSettingsTask(Task* owningTask)
{
    UiObject* object;
    UiList*   list;

    object = owningTask->spawnArg2.pointer;
    list   = &_gPcMenuSettingList;
    if (owningTask->state == 0) {
        _pcMenuLayoutSettings(object);
        owningTask->state = 1;
    }
    object->result = USER_INTERFACE_RESULT_NONE;
    uiDrawPanelLabel(&object->panel, (const char*)_pcMenuCategory(_gPcMenuCategory, 1));
    _pcMenuDrawHeader(list, object);
    _pcMenuUpdateRows(list, object);
    if (object->panel.control.word == USER_INTERFACE_PANEL_ACTIVE &&
        padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadCancelButtonMask) != 0) {
        sndEvtRequestScriptStart(SOUND_MENU_CANCEL, 0, 0);
        object->result = USER_INTERFACE_RESULT_CONFIRM;
    }
}

/* The Options inside the game's own menu (its Options command opens its
 * options panel, ui.c): the panel shows the categories, then a category's
 * rows, as the pause menu's dialogs do. The game's menu holds its frame
 * there, where this menu's own frames cannot open. */
static s32 _gPcMenuPanelLevel;
static s32 _gPcMenuPanelEnter;
static void _pcMenuDrawCategoryRow(UiList* list, UiObject* object);
static UiListRowCallback _gPcMenuCategoryRowCallbacks[] = { _pcMenuDrawCategoryRow };

/// A category in the game menu's panel; Confirm opens it.
static void _pcMenuDrawCategoryRow(UiList* list, UiObject* object)
{
    s32 row;

    row = list->currentItemIndex;
    textDrawUiLine(object, object->panel.contentLeft.signedValue + 6, list->rowTextY.signedValue, _pcMenuCategory(row, 0),
                   list->colorRgb, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    _pcMenuShowHelp(list, object, _pcMenuCategoryHelp(row));
    if (list->rowInputEnabled == USER_INTERFACE_LIST_ROW_ACTIVE &&
        padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadConfirmButtonMask) != 0) {
        sndEvtRequestScriptStart(SOUND_MENU_CONFIRM, 0, 0);
        _gPcMenuPanelEnter = row + 1;
    }
}

/// Lays the game menu's panel out for the categories, on `selected`.
static void _pcMenuLayoutCategories(UiObject* object, s32 selected)
{
    enum { PC_MENU_ROW_HEIGHT_PIXELS = 16 };
    UiList* list;
    s32     rows;
    s32     row;
    s32     width;
    s32     widest;

    list                                = &_gPcMenuSettingList;
    rows                                = _pcMenuCategories();
    list->rowCallbacks                  = _gPcMenuCategoryRowCallbacks;
    list->itemCount                     = rows;
    list->visibleRowCount.unsignedValue = rows;
    list->wrapNavigation                = 1;
    list->rowHeight                     = PC_MENU_ROW_HEIGHT_PIXELS;
    list->selectedItemIndex             = selected;
    _gPcMenuFooter = 0;
    uiFitPanelToList(list, &object->panel);
    list->flags = USER_INTERFACE_LIST_SHARED_ROW_CALLBACK;
    widest      = 0;
    for (row = 0; row < rows; row++) {
        width = textMeasureLineWidth(_pcMenuCategory(row, 0));
        if (widest < width) {
            widest = width;
        }
    }
    uiSetPanelContentSize(&object->panel, 6 + widest + 6, 0);
    object->panel.bounds.rect.x = -(object->panel.bounds.rect.w / 2);
    object->panel.bounds.rect.y = -(object->panel.bounds.rect.h / 2);
    _pcMenuFitAboveHelp(list, object);
    _pcMenuFitTitle(&object->panel, _gPcMenuOptionsTitle);
}

static void _pcMenuDrawRestartRow(UiList* list, UiObject* object);
static UiListRowCallback _gPcMenuRestartRowCallbacks[] = { _pcMenuDrawRestartRow };

/// The restart prompt's answer in the game menu's panel; Confirm takes it
/// (_gPcMenuPanelEnter: PC_MENU_RESTART_LATER or _NOW).
static void _pcMenuDrawRestartRow(UiList* list, UiObject* object)
{
    s32 which;

    which = list->currentItemIndex == 0 ? PC_MENU_RESTART_LATER : PC_MENU_RESTART_NOW;
    textDrawUiLine(object, object->panel.contentLeft.signedValue + 6, list->rowTextY.signedValue,
                   pc_options_restart_prompt_text(which), list->colorRgb, TEXT_DRAW_OUTLINED, TEXT_ALIGNMENT_LEFT);
    _pcMenuShowHelp(list, object, pc_options_restart_prompt_text(PC_MENU_RESTART_HELP));
    if (list->rowInputEnabled == USER_INTERFACE_LIST_ROW_ACTIVE &&
        padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadConfirmButtonMask) != 0) {
        sndEvtRequestScriptStart(SOUND_MENU_CONFIRM, 0, 0);
        _gPcMenuPanelEnter = which;
    }
}

/// Lays the game menu's panel out for the restart prompt, on Later.
static void _pcMenuLayoutRestart(UiObject* object)
{
    enum { PC_MENU_ROW_HEIGHT_PIXELS = 16 };
    UiList*   list;
    const u8* title;
    s32       width;
    s32       widest;

    list                                = &_gPcMenuSettingList;
    list->rowCallbacks                  = _gPcMenuRestartRowCallbacks;
    list->itemCount                     = 2;
    list->visibleRowCount.unsignedValue = 2;
    list->wrapNavigation                = 1;
    list->rowHeight                     = PC_MENU_ROW_HEIGHT_PIXELS;
    list->selectedItemIndex             = 0;
    _gPcMenuFooter = 0;
    uiFitPanelToList(list, &object->panel);
    list->flags = USER_INTERFACE_LIST_SHARED_ROW_CALLBACK;
    list->selectedItemIndex = 0;
    widest = textMeasureLineWidth(pc_options_restart_prompt_text(PC_MENU_RESTART_LATER));
    width  = textMeasureLineWidth(pc_options_restart_prompt_text(PC_MENU_RESTART_NOW));
    if (widest < width) {
        widest = width;
    }
    uiSetPanelContentSize(&object->panel, 6 + widest + 6, 0);
    object->panel.bounds.rect.x = -(object->panel.bounds.rect.w / 2);
    object->panel.bounds.rect.y = -(object->panel.bounds.rect.h / 2);
    _pcMenuFitAboveHelp(list, object);
    title = pc_options_restart_prompt_text(PC_MENU_RESTART_TITLE);
    _pcMenuFitTitle(&object->panel, title);
}

/// The game menu's options panel, each frame (ui.c): the categories, then a
/// category's rows; Cancel in a category writes the settings and goes back
/// to the categories, and in the categories closes the panel (a confirm, as
/// the game's options panel closes).
void pcMenuUpdateGameOptionsPanel(Task* owningTask)
{
    UiObject* object;
    UiList*   list;

    object = owningTask->spawnArg2.pointer;
    list   = &_gPcMenuSettingList;
    _gPcMenuInGamePanel = 1;
    if (owningTask->state == 0) {
        _gPcMenuPanelLevel = 0;
        _gPcMenuPanelEnter = 0;
        _gPcMenuCategory   = 0;
        _gPcMenuHelpSource = NULL;
        _pcMenuLayoutCategories(object, 0);
        owningTask->state = 1;
    }
    object->result = USER_INTERFACE_RESULT_NONE;
    uiDrawPanelLabel(&object->panel, (const char*)(_gPcMenuPanelLevel == 0   ? _gPcMenuOptionsTitle
                                                   : _gPcMenuPanelLevel == 1 ? _pcMenuCategory(_gPcMenuCategory, 1)
                                                                             : pc_options_restart_prompt_text(PC_MENU_RESTART_TITLE)));
    if (_gPcMenuPanelLevel == 1) {
        _pcMenuDrawHeader(list, object);
        _pcMenuUpdateRows(list, object);
    } else {
        uiUpdateList(list, &object->panel);
    }
    if (_gPcMenuPanelLevel == 2) {
        if (_gPcMenuPanelEnter == PC_MENU_RESTART_NOW) {
            pc_options_restart(); // returns only if the game could not start again
        }
        if (_gPcMenuPanelEnter != 0 ||
            (object->panel.control.word == USER_INTERFACE_PANEL_ACTIVE &&
             padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadCancelButtonMask) != 0)) {
            if (_gPcMenuPanelEnter == 0) {
                sndEvtRequestScriptStart(SOUND_MENU_CANCEL, 0, 0);
            }
            pc_options_restart_later();
            _gPcMenuPanelEnter  = 0;
            object->result      = USER_INTERFACE_RESULT_CONFIRM;
            _gPcMenuInGamePanel = 0;
        }
        return;
    }
    if (_gPcMenuPanelEnter != 0) {
        _gPcMenuCategory   = _gPcMenuPanelEnter - 1;
        _gPcMenuPanelEnter = 0;
        _gPcMenuPanelLevel = 1;
        _pcMenuLayoutSettings(object);
        return;
    }
    if (object->panel.control.word == USER_INTERFACE_PANEL_ACTIVE &&
        padCheckButtons(0, PAD_BUTTON_QUERY_PRESSED, gPadCancelButtonMask) != 0) {
        sndEvtRequestScriptStart(SOUND_MENU_CANCEL, 0, 0);
        if (_gPcMenuPanelLevel != 0) {
            pc_options_save();
            _gPcMenuPanelLevel = 0;
            _pcMenuLayoutCategories(object, _gPcMenuCategory);
        } else if (pc_options_restart_pending()) {
            _gPcMenuPanelLevel = 2;
            _pcMenuLayoutRestart(object);
        } else {
            object->result      = USER_INTERFACE_RESULT_CONFIRM;
            _gPcMenuInGamePanel = 0;
        }
    }
}

/// The settings panel's recipe: a titled panel, sized on its first update.
static UiObjectDesc _gPcMenuSettingsDesc = {
    USER_INTERFACE_PANEL_TITLE_STYLE, { -100, -60, 200, 120 }, 32, 0, TASK_BODY_NONE, TASK_PRIORITY_CONTROL, _pcMenuUpdateSettingsTask, 0
};

static void _pcMenuOpenSettings(void)
{
    TaskNode*    previous;
    TaskSpawnArg none;

    none.value = 0;
    previous   = taskGetActiveList();
    taskSetActiveList(&_gPcMenuTasks);
    _gPcMenuPanel = uiSpawnObject(&_gPcMenuSettingsDesc, none, USER_INTERFACE_PANEL_ACTIVE, 1, NULL);
    taskSetActiveList(previous);
    _gPcMenuState = PC_MENU_SETTINGS;
}

/// Opens the game's save (as a telephone's) over the held game.
static void _pcMenuOpenSave(void)
{
    TaskNode*    previous;
    TaskSpawnArg none;

    _gPcMenuSavePrepare();
    none.value = 0;
    previous   = taskGetActiveList();
    taskSetActiveList(&_gPcMenuTasks);
    _gPcMenuSave = uiSpawnObject(&gMcDialogDescriptors[MEMORY_CARD_DIALOG_SAVE], none, USER_INTERFACE_PANEL_ACTIVE, 1, NULL);
    taskSetActiveList(previous);
    if (_gPcMenuSave == NULL) {
        _gPcMenuSaveDone();
    }
    _gPcMenuState = PC_MENU_SAVE;
}

static void _pcMenuOpenConfirm(s32 state)
{
    u8* labels[2];

    // No first, as the safe choice.
    labels[0] = _gPcMenuNoText;
    labels[1] = _gPcMenuYesText;
    _pcMenuOpenDialog(state == PC_MENU_CONFIRM_TITLE ? _gPcMenuTitleTitle : _gPcMenuQuitTitle, labels, 2, 0);
    _gPcMenuState = state;
}

/// Asks to restart, leaving the Options with a change that waits for one:
/// Later first, as the safe choice.
static void _pcMenuOpenRestart(void)
{
    u8* labels[2];

    labels[0] = (u8*)pc_options_restart_prompt_text(PC_MENU_RESTART_LATER);
    labels[1] = (u8*)pc_options_restart_prompt_text(PC_MENU_RESTART_NOW);
    _pcMenuOpenDialog((u8*)pc_options_restart_prompt_text(PC_MENU_RESTART_TITLE), labels, 2, 0);
    _gPcMenuState = PC_MENU_CONFIRM_RESTART;
}

/// Whether the game's frames are ones the menu's can stand in for: the game
/// loop's own, at 320x240.
static s32 _pcMenuAvailable(void)
{
    return gDisplayState.displayOwner == DISPLAY_OWNER_GAME_LOOP && gDisplayState.height == DISPLAY_SCREEN_HEIGHT;
}

/// Whether the menu may open now: available, with nothing holding the
/// screen or streaming a scene.
static s32 _pcMenuCanOpen(s32 blocked)
{
    return !blocked && _pcMenuAvailable() && gCdCmdQueue.paceToSceneTiming == 0;
}

static void _pcMenuOpen(void)
{
    RECT area;

    _gPcMenuInField = pc_game_in_field();
    // The last picture drawn, kept to be drawn again behind the menu.
    DrawSync(0);
    area   = gDisplayState.drawEnv[gDisplayState.otBuffer].clip;
    area.w = DISPLAY_SCREEN_WIDTH;
    area.h = DISPLAY_SCREEN_HEIGHT;
    StoreImage(&area, (u_long*)_gPcMenuScreen);
    DrawSync(0);

    _gPcMenuTasks.next = NULL;
    _gPcMenuTasks.prev = &_gPcMenuTasks;
    pcUiSaveState();
    sndEvtRequestScriptDuckAcquire();
    _gPcMenuCategory = 0;
    _gPcMenuThen = PC_MENU_THEN_NOTHING;
    if (_gPcMenuOptionsOnly) {
        _pcMenuOpenCategories();
    } else {
        _pcMenuOpenPause();
    }
}

/// After a dialog's answer: what to do once it has closed.
static void _pcMenuAnswer(s32 result)
{
    switch (_gPcMenuState) {
        case PC_MENU_PAUSE:
            _gPcMenuThen = result > 0 ? _gPcMenuPauseRows[result - 1] : PC_MENU_THEN_RESUME;
            break;
        case PC_MENU_CONFIRM_TITLE:
            _gPcMenuThen = result == 2 ? PC_MENU_THEN_TITLE : PC_MENU_THEN_PAUSE;
            break;
        case PC_MENU_CONFIRM_QUIT:
            _gPcMenuThen = result == 2 ? PC_MENU_THEN_QUIT : PC_MENU_THEN_PAUSE;
            break;
        case PC_MENU_CATEGORIES:
            if (result > 0) {
                _gPcMenuCategory = result - 1;
                _gPcMenuThen     = PC_MENU_THEN_SETTINGS;
            } else {
                _gPcMenuThen = _gPcMenuOptionsOnly ? PC_MENU_THEN_RESUME : PC_MENU_THEN_PAUSE;
                if (pc_options_restart_pending()) {
                    _gPcMenuRestartThen = _gPcMenuThen;
                    _gPcMenuThen        = PC_MENU_THEN_CONFIRM_RESTART;
                }
            }
            break;
        case PC_MENU_CONFIRM_RESTART:
            if (result == 2) {
                pc_options_restart(); // returns only if the game could not start again
            } else {
                pc_options_restart_later();
            }
            _gPcMenuThen = _gPcMenuRestartThen;
            break;
    }
    _gPcMenuDialog = NULL;
}

/// Once the dialogs have closed: the next one, or back to the game.
static void _pcMenuAfterClosing(void)
{
    s32 then;

    then         = _gPcMenuThen;
    _gPcMenuThen = PC_MENU_THEN_NOTHING;
    switch (then) {
        case PC_MENU_THEN_PAUSE:
            _pcMenuOpenPause();
            return;
        case PC_MENU_THEN_CONFIRM_TITLE:
            _pcMenuOpenConfirm(PC_MENU_CONFIRM_TITLE);
            return;
        case PC_MENU_THEN_CATEGORIES:
            _pcMenuOpenCategories();
            return;
        case PC_MENU_THEN_CONFIRM_RESTART:
            _pcMenuOpenRestart();
            return;
        case PC_MENU_THEN_SETTINGS:
            _pcMenuOpenSettings();
            if (_gPcMenuPanel != NULL) {
                return;
            }
            break;
        case PC_MENU_THEN_CONFIRM_QUIT:
            if (pc_menu_confirms_quit()) {
                _pcMenuOpenConfirm(PC_MENU_CONFIRM_QUIT);
                return;
            }
            pc_menu_quit();
            return;
        case PC_MENU_THEN_QUIT:
            pc_menu_quit();
            return;
        case PC_MENU_THEN_TITLE:
            _gPcMenuTitleRequested = 1;
            break;
        case PC_MENU_THEN_SAVE:
            _pcMenuOpenSave();
            if (_gPcMenuSave != NULL) {
                return;
            }
            break;
    }
    // Back to the game: its dialogs as they were, its sound, and no button
    // the menu took reaching it.
    pcUiRestoreState();
    sndEvtRequestScriptDuckRelease();
    padStartInputBlock(0);
    _gPcMenuState = PC_MENU_CLOSED;
}

/// Draws the menu's frame: the saved picture, dimmed, under its ordering
/// table, into buffer `bufferIndex`, then shows it.
static void _pcMenuPresent(s32 bufferIndex)
{
    RECT area;
    s32  i;

    area   = gDisplayState.drawEnv[bufferIndex].clip;
    area.w = DISPLAY_SCREEN_WIDTH;
    area.h = DISPLAY_SCREEN_HEIGHT;
    PutDrawEnv(&gDisplayState.drawEnv[bufferIndex]);
    LoadImage(&area, (u_long*)_gPcMenuScreen);
    DrawSync(0);

    // Halved, as the game's own pause screen dims (gamemain.c).
    setDrawTPage(&_gPcMenuDimMode, true, true, getTPage(0, GPU_BLEND_AVERAGE, 0, 0));
    DrawPrim(&_gPcMenuDimMode);
    setTile(&_gPcMenuDimTile);
    setRGB0(&_gPcMenuDimTile, 0, 0, 0);
    setSemiTrans(&_gPcMenuDimTile, true);
    _gPcMenuDimTile.x0 = -DISPLAY_SCREEN_WIDTH / 2;
    _gPcMenuDimTile.y0 = -DISPLAY_SCREEN_HEIGHT / 2 - gDisplayState.vramYOffset;
    _gPcMenuDimTile.w  = DISPLAY_SCREEN_WIDTH;
    _gPcMenuDimTile.h  = DISPLAY_SCREEN_HEIGHT;
    DrawPrim(&_gPcMenuDimTile);

    DrawOTag((u_long*)gGpuFrameOrderingTables[bufferIndex].tag);
    DrawSync(0);
    VSync(0);
    // The display area showing what was just drawn.
    for (i = 0; i < 2; i++) {
        if (gDisplayState.dispEnv[i].disp.y == area.y && gDisplayState.dispEnv[i].disp.x == area.x) {
            PutDispEnv(&gDisplayState.dispEnv[i]);
        }
    }
}

static void _pcMenuStep(void);

s32 pcMenuFrame(s32 blocked)
{
    TaskNode* previous;
    s32       bufferIndex;

    // Whether the game draws its own frames, where the menu can open (a
    // moment's block aside): elsewhere the host asks to quit at once.
    pc_menu_available(_pcMenuAvailable());
    if (_gPcMenuState == PC_MENU_CLOSED) {
        if (_gPcMenuOptionsRequested && _pcMenuCanOpen(blocked)) {
            _gPcMenuOptionsRequested = 0;
            _gPcMenuOptionsOnly      = 1;
            pc_menu_taken();
            _pcMenuOpen();
        } else if (!pc_menu_requested() || !_pcMenuCanOpen(blocked)) {
            return 0;
        } else {
            pc_menu_taken();
            _gPcMenuOptionsOnly = 0;
            _pcMenuOpen();
        }
    } else if (pc_menu_requested()) {
        // Esc again: as the dialog's Cancel.
        pc_menu_taken();
        if (_gPcMenuSave != NULL) {
            // The save answers for itself (the card may be busy).
        } else if (_gPcMenuDialog != NULL) {
            uiStartTreeClosing(_gPcMenuDialog, NULL);
            _pcMenuAnswer(-1);
        } else if (_gPcMenuPanel != NULL) {
            _gPcMenuPanel->result = USER_INTERFACE_RESULT_CONFIRM;
        }
    }

    // A frame of the menu's own: the buffers' other half, as the game's
    // frames alternate, and none of the game's clocks.
    bufferIndex              = gDisplayState.otBuffer ^ 1;
    gDisplayState.otBuffer   = bufferIndex;
    gDisplayState.drawBuffer = bufferIndex;
    gDisplayState.animFrame++;
    _gpuBeginOt(bufferIndex);
    gGpuSystemPrimCursor = gDisplayStaticPrimitiveArena + bufferIndex * (s32)(sizeof(gDisplayStaticPrimitiveArena) / 2);
    gGpuPrimCursor       = gGpuPrimitiveBufferBase + bufferIndex * (gGpuPrimitiveBufferBytes >> 1);

    previous = taskGetActiveList();
    taskExecList(&_gPcMenuTasks);
    taskSetActiveList(previous);
    _pcMenuStep();

    cdCmdService();
    _pcMenuPresent(bufferIndex);
    return 1;
}

/// After the menu's tasks have run: answers taken, closed panels acted on,
/// and the next dialog (or the way out) once they have all closed.
static void _pcMenuStep(void)
{
    if (_gPcMenuDialog != NULL && _gPcMenuRequest.result != 0) {
        _pcMenuAnswer(_gPcMenuRequest.result);
    }
    // The settings panel closed: its settings written, back to the categories.
    if (_gPcMenuPanel != NULL && _gPcMenuPanel->result == USER_INTERFACE_RESULT_CONFIRM) {
        pc_options_save();
        uiStartTreeClosing(_gPcMenuPanel, NULL);
        _gPcMenuPanel = NULL;
        _gPcMenuThen  = PC_MENU_THEN_CATEGORIES;
    }
    // The save answered (saved or not): back to the game.
    if (_gPcMenuSave != NULL && (_gPcMenuSave->result == USER_INTERFACE_RESULT_CONFIRM || _gPcMenuSave->result == USER_INTERFACE_RESULT_CANCEL)) {
        uiStartTreeClosing(_gPcMenuSave, NULL);
        _gPcMenuSave = NULL;
        _gPcMenuSaveDone();
        _gPcMenuThen = PC_MENU_THEN_RESUME;
    }
    if (_gPcMenuDialog == NULL && _gPcMenuPanel == NULL && _gPcMenuSave == NULL && _gPcMenuTasks.next == NULL) {
        _pcMenuAfterClosing();
    }
}

/// The menu's own texts (not the game's, so not on the disc), for the host's
/// extract to list for translators (mods' strings/ translate them as the
/// game's); `count` gets how many.
const u8* const* pcMenuTexts(s32* count)
{
    static const u8* const texts[] = {
        _gPcMenuPauseTitle, _gPcMenuResumeText, _gPcMenuSaveText, _gPcMenuOptionsText, gPcTextMovedToBox, gPcTextQuantity, gPcTextSetNumber, gPcTextLevel, _gPcMenuToTitleText, _gPcMenuQuitGameText, _gPcMenuTitleTitle, _gPcMenuQuitTitle, _gPcMenuNoText, _gPcMenuYesText,
        _gPcMenuGameText, _gPcMenuGameTitle, _gPcMenuSoundText, _gPcMenuStereoText, _gPcMenuMonoText, _gPcMenuMusicText, _gPcMenuOffText, _gPcMenuCursorText, _gPcMenuMemoryText, _gPcMenuStandardText, _gPcMenuVibrationText, _gPcMenuOnText,
        _gPcMenuGameHelp, _gPcMenuSoundHelp, _gPcMenuMusicHelp, _gPcMenuCursorHelp, _gPcMenuVibrationHelp,
    };

    *count = ARRAY_SIZE(texts);
    return texts;
}

/// Opens the Options (Game and the host's categories) at the next frame the
/// menu can open, for the game's own Configuration screen and its menu's
/// Options (ui.c), which close at once.
void pcMenuOpenOptions(void)
{
    _gPcMenuOptionsRequested = 1;
}

s32 pcMenuTakeTitleRequest(void)
{
    s32 requested;

    requested              = _gPcMenuTitleRequested;
    _gPcMenuTitleRequested = 0;
    return requested;
}

void pcMenuAllowSave(void (*prepare)(void), void (*done)(void))
{
    _gPcMenuSaveAllowedAt = gDisplayState.loopCount;
    _gPcMenuSavePrepare   = prepare;
    _gPcMenuSaveDone      = done;
}

#endif
