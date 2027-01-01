/* Everything you keep between waves: stats, weapons, items, levels, shop. */
#ifndef RUN_H
#define RUN_H

#include "pack.h"

#define OFFERS 4

typedef struct { bool weapon, sold, locked; int index, price; } Offer;   /* index is -1 if there was nothing to offer */

/* Things that count over all your runs. Same order as the first GoalKinds. */
#define TOTALS (TOTAL_JUICY + 1)

/* What happened in this run, for unlocking things. goals.c looks at it. */
typedef struct {
    int fresh[TOTALS];              /* not added to the totals yet */
    int eaten, recycled, best_blast, left_behind, trees_left;
    int healed, burned, shot;       /* in this wave */
    int end_health;                 /* after the last finished wave, or -1 */
    float fastest_boss, best_regen, best_steal;     /* seconds it took to kill one */
    bool locked, won, died, came_back;      /* locked: used a lock in the shop. came_back: left a wave late and played it again */
} Feats;

typedef struct {
    const Pack *pack;
    uint32_t seed;
    int character;
    int wave, danger;               /* wave counts from 1 */
    bool endless;                   /* keep going after the last wave */
    bool beaten;                    /* the last wave's bosses died, so the run counts as won */
    uint32_t plan;                  /* random number behind the elites of endless waves */
    uint32_t fog, hail;             /* Nightmare: one bit for each wave with fog, and with flying shots */
    int special[3];                 /* waves with a horde or an elite, 0 if none */
    bool horde[3];                  /* which of those are hordes */
    int elites[3];
    float stats[STAT_COUNT];        /* totals, kept up to date by run_refresh */
    float basic[STAT_COUNT];        /* the same, without anything that comes and goes */
    float earned[STAT_COUNT];       /* gained for good: upgrades, level-ups, ends of waves */
    float now[STAT_COUNT];          /* gained until this wave ends */
    float next[STAT_COUNT];         /* waiting for the next wave */
    float gains[STAT_COUNT];           /* how much every change of a stat counts, usually 1 */
    float scales[LEVELS];           /* extra ways every weapon grows, in % of a stat */
    bool capped[LEVELS];
    float caps[LEVELS];
    struct {                        /* what the fight looks like right now, kept up to date by game.c */
        bool fighting, still;
        int enemies, burning, trees, structures;
        float health;               /* 0 to 1 */
    } live;
    int fruit_gains, burn_kills, free_rerolls_used;
    int weapons[MAX_HELD], weapon_count;
    int owned[MAX_ITEMS];
    int materials, bag, level, kills;
    float xp;
    int levels_waiting, crates_waiting, red_crates_waiting;
    int choices[OFFERS];            /* upgrades to pick from */
    int crate_item;
    Offer offers[OFFERS], before[OFFERS];   /* what the shop shows, and what it showed before a reroll */
    int rerolls, level_rerolls;
    int bans;                       /* left to use */
    bool banned[MAX_ITEMS];
    bool no_item[MAX_ITEMS], no_weapon[MAX_WEAPONS];        /* still locked when this run started */
    Feats feats;
} Run;

float run_random(Run *run);                             /* 0 up to, not including, 1 */
float run_between(Run *run, float low, float high);

void run_start(Run *run, const Pack *pack, int character, const int *weapons, int count, int danger, uint32_t seed);
/* For a second player: the same elites, hordes, fog and so on as the first. */
void run_join(Run *run, const Run *first);
/* Everything that does something: the character, held weapons, then items.
   Returns NULL past the end. copies is how many of it you have. */
const Perks *run_perks(const Run *run, int index, int *copies);
void run_begin_wave(Run *run);
void run_earn_now(Run *run, When when);                 /* adds every bonus given at that moment, until the wave ends */
void run_eat_when_full(Run *run);
void run_count_burn_kill(Run *run);                      /* a burning enemy died */
float run_endless(const Run *run, int wave);            /* how much harder an endless wave is, 0 up to wave 20 */
int run_usual_wave(const Run *run, int wave);           /* endless waves reuse waves 11 to 20: which one? */
const Wave *run_wave_data(const Run *run, int wave);
float run_wave_seconds(const Run *run, int wave);
int run_elites(const Run *run, int wave, int *kinds, int room);     /* fills in the elites of that wave */
void run_half_wave(Run *run);
void run_stand_still(Run *run);                         /* a full second without moving */
int run_next_wave(const Run *run);                      /* the wave after this shop */
void run_leave_shop(Run *run);
void run_refresh(Run *run);
int run_max_hp(const Run *run);
float run_xp_needed(const Run *run);
void run_gain(Run *run, int materials);                 /* materials also give XP */
int run_slots(const Run *run);                          /* how many weapons you can hold */
void run_finish_wave(Run *run, int left_on_ground, int *harvested);

int run_weapon_damage(const Run *run, const Weapon *weapon);
typedef enum { SHOT, BLAST, FIRE, STRUCTURE, STRUCTURE_BLAST } PowerKind;
float run_power_damage(const Run *run, const Weapon *weapon, PowerKind kind);      /* for hidden weapons */
float run_pet_damage(const Run *run, const Weapon *weapon, PowerKind kind);
float run_blast_boost(const Run *run, const Weapon *weapon);        /* how much more a held weapon's explosion does */
int run_weapon_shots(const Run *run, const Weapon *weapon);
float run_weapon_lifesteal(const Run *run, const Weapon *weapon);  /* 0 to 1, without your own */
float run_weapon_seconds(const Run *run, const Weapon *weapon);  /* from one attack to the next */
float run_reload_seconds(const Run *run, const Weapon *weapon);  /* the same, when a gun reloads after its last shot */
float run_weapon_cooldown(const Run *run, const Weapon *weapon); /* the part spent waiting */
typedef struct { float windup, out, back; } Swing;               /* seconds. Only "out" hurts */
Swing run_swing(const Run *run, const Weapon *weapon, float distance);
int run_special(const Run *run, int wave);                       /* 0 to 2 if that wave has elites or a horde, else -1 */
float run_weapon_range(const Run *run, const Weapon *weapon);
float run_weapon_crit(const Run *run, const Weapon *weapon);    /* 0 to 1 */

void run_roll_choices(Run *run);
void run_take_choice(Run *run, int choice);
int run_level_reroll_price(const Run *run);
bool run_reroll_choices(Run *run);
void run_open_crate(Run *run);
void run_close_crate(Run *run, bool keep);

int run_item_value(const Run *run, int item);           /* materials for recycling it */
int run_reroll_price(const Run *run);
void run_open_shop(Run *run);
bool run_reroll(Run *run);
bool run_affords(const Run *run, int price);            /* some characters pay with Max HP */
bool run_can_buy(const Run *run, int offer);
bool run_can_ban(const Run *run, int offer);
bool run_ban(Run *run, int offer);
bool run_buy(Run *run, int offer);
int run_combine_partner(const Run *run, int slot);      /* another held copy, or -1 */
bool run_combine(Run *run, int slot);
int run_recycle_value(const Run *run, int slot);
bool run_recycle(Run *run, int slot);

#endif
