#ifndef PC_CHEAT_DAMAGE_H
#define PC_CHEAT_DAMAGE_H

extern int pc_cheat_one_hit_kill(void);

/* Apply only to accepted, damaging contacts, after the victim's critical
 * and resistance multipliers. HP is a signed halfword. Each bullet must
 * observe the current value, even within the same contact loop. */
static inline int pcOneHitDamage(int hp, int damage)
{
    if (damage <= 0 || !pc_cheat_one_hit_kill()) {
        return damage;
    }
    return hp > 0 ? hp : 0;
}

#endif
