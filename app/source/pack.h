/* Reads data.pak, the file the converter makes from your own copy. */
#ifndef PACK_H
#define PACK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_SPRITES 800
#define MAX_WEAPONS 300
#define MAX_ITEMS 220
#define MAX_UPGRADES 80
#define MAX_SETS 20
#define MAX_KINDS 48
#define MAX_WAVES 30
#define MAX_GROUPS 330
#define MAX_UNITS 4
#define MAX_BONUSES 20
#define MAX_POWERS 4
#define MAX_CHARACTERS 52
#define MAX_NOTES 900
#define NOTE_LENGTH 52
#define MAX_SOUNDS 96
#define MAX_HELD 24            /* Baby can reach 24, Multitasker 12 */
#define BASE_SLOTS 6
#define MAX_GROUNDS 8
#define MAX_SHEETS 6            /* of sharper art */
#define NAME_LENGTH 32
#define MAX_GOALS 160
#define GOAL_LINES 5

/* Same order as STATS in converter/pack.py */
typedef enum {
    MAX_HP, REGEN, LIFESTEAL, DAMAGE, MELEE, RANGED, ELEMENTAL, ATTACK_SPEED, CRIT, ENGINEERING,
    RANGE, ARMOR, DODGE, SPEED, LUCK, HARVESTING, LEVELS,
    /* The rest aren't on the stats panel. EXTRAS in converter/effects.py says what each one is. */
    KNOCKBACK, PIERCING, BOUNCE, PROJECTILES, ACCURACY, PICKUP_RANGE, XP_GAIN, ENEMY_HEALTH,
    ENEMY_DAMAGE, ENEMY_SPEED, CROWD, ITEMS_PRICE, WEAPONS_PRICE, RECYCLING_GAINS, FREE_REROLLS,
    HARVESTING_GROWTH, FRUIT_HEAL, BLAST_DAMAGE, BLAST_SIZE, BURN_SPEED, BURNING_SPREAD, BURN_SHARE,
    GIANT_CRITS, PIERCING_DAMAGE, BOUNCE_DAMAGE, BOSS_DAMAGE, CHILL, BLEEDING, TORTURE, NO_HEAL,
    LOW_REGEN, PICKUP_HEAL, CRIT_KILL_HEAL, CRIT_KILL_GOLD, CRATE_GOLD, DOUBLE_CHANCE, GOLD_DROPS,
    ENEMY_GOLD, MAGNET, INTEREST, SHIELDS, START_HP, NEXT_START_HP, WEAK_TREES, MORE_TREES,
    MAP_SIZE, STRUCTURE_SPEED, STRUCTURE_DAMAGE, STRUCTURE_CRITS, STRUCTURE_SHARE,
    STRUCTURES_TOGETHER, SLOWEST_COOLDOWN, DODGE_CAP, SLOTS, MIN_WEAPON_TIER, MAX_WEAPON_TIER,
    MAX_MELEE_WEAPONS, MAX_RANGED_WEAPONS, NO_MELEE_WEAPONS, NO_RANGED_WEAPONS,
    NO_DUPLICATE_WEAPONS, SHOP_WEAPONS, DESTROY_WEAPONS, SHARED_CLASSES, CLASS_BOOST, XP_NEEDED,
    PACIFIST, CRYPTID, SHOOTS_MOVING, FREE_UPGRADES, EXTRA_LOOTERS, ONE_HIT, EARLY_TREES,
    BAIT, CHILLED_DAMAGE, CHILLED_SECONDS, FRUIT_DROPS, REWIND, CANDY, EXTRA_ELITE,
    STILL_INCOME, STILL_INCOME_MOST, HP_SHOP, SLOT_UPGRADES, UPGRADED_BAITS, PET_SCALING,
    STAT_COUNT
} StatId;

/* When a bonus counts. Same order as WHENS in converter/effects.py */
typedef enum {
    ALWAYS, SET, GAINS, WAVE_END, LEVEL_UP, NEXT_WAVE, WHILE_STILL, WHILE_MOVING, WHEN_HURT, WHEN_DODGING, LOW_HEALTH,
    TIMED, FULL_FRUIT, PER_STAT, PER_BASIC_STAT, PER_FAMILY, PER_WEAPON, PER_TOP_WEAPON, PER_LOW_WEAPON,
    CAP, SCALES, CLASS, NEW_ITEM, BURN_KILLS, PER_ITEM, HALF_WAVE, SWAP_MATERIALS, WHEN_COUNT
} When;
/* What PER_STAT can count besides stats. In the file, these start at 100. */
typedef enum { MATERIALS, ENEMIES, BURNING, MISSING_HEALTH, COMMON_ITEMS, TOP_ITEMS, STRUCTURES, TREES, PETS, COUNTED } Counted;
typedef enum { CLASS_SPEED, CLASS_RANGE, CLASS_DAMAGE, CLASS_LIFESTEAL, CLASS_PERCENT } ClassField;
/* What can unlock something. Same order as KINDS in converter/goals.py */
typedef enum {
    TOTAL_KILLS, TOTAL_GATHERED, TOTAL_TREES, TOTAL_GOBBLERS, TOTAL_JUICY, REACH_STAT, STAT_AND_BUILT, TWO_STATS, DIED_ONCE,
    HOLD_MATERIALS, HAVE_TURRETS, HEAL_IN_WAVE, KILL_IN_BLAST, RECYCLE_WEAPONS, EAT_THINGS, KILL_BOSS_FAST, HAVE_ITEM, KEEP_TREES,
    TOP_WEAPONS, REACH_LEVEL, END_WITH_HEALTH, TIER_ITEMS, LEVEL_BEFORE, DIFFERENT_WEAPONS, UNLOCK_THESE, TRY_AGAIN,
    WIN_WITHOUT_LOCKS, BURN_IN_WAVE, WEAPONS_GROW_WITH, LEAVE_BEHIND, SHOT_IN_WAVE, WIN_AS, WIN_DANGER, GOAL_KINDS
} GoalKind;
/* What sets a power off, and what it does */
typedef enum { ON_STRIKE, ON_KILL, ON_CRIT_KILL, ON_PICKUP, ON_DODGE, ON_HURT, ON_FRUIT, ON_HEAL, ON_TREE, AT_START, EVERY, KILLS, TRIGGER_COUNT } Trigger;
typedef enum { DO_STRIKE, DO_HEAL, DO_EXPLODE, DO_SHOOT, DO_BURN, DO_GOLD, DO_STAT, DO_TURRET, DO_MINE, DO_GARDEN, DO_MEDIC, DO_SLOW_SHOT, DO_ONE_SHOT, DO_SLOW, DO_PET, DO_PET_ARMS, ACTION_COUNT } Action;
typedef enum { RATZILLA, BONK_DOG, BLAZEMANDER, CATLING_GUN, BOT_O_MINE, DOC_MOTH, LOOTWORM, SCAPEGOAT, JELLYSHIELD, WANDERING_BOT, PET_TYPES } PetType;

typedef enum { FX_HIT, FX_CRIT, FX_OUCH, FX_PICKUP, FX_LEVEL, FX_EAT, FX_COUNT } Effect;

typedef struct { float x, y; } Vec;
typedef struct { Vec at; float radius; } Circle;
typedef struct { int stat; float amount; int when, of; float every; } Bonus;
/* chance: 0 to 1 (seconds for EVERY and AT_START, kills for KILLS). weapon: a hidden one it uses, or -1 */
typedef struct { int trigger, action; float chance, amount; int of, weapon; } Power;
typedef struct { int mood; char text[NOTE_LENGTH]; } Note;      /* mood: 1 good, -1 bad, 0 neither */

/* Something to do that unlocks an item, a weapon (all its tiers) or a character */
typedef enum { AN_ITEM, A_WEAPON, A_CHARACTER } Reward;
typedef struct {
    char name[NAME_LENGTH], text[GOAL_LINES][NOTE_LENGTH];
    uint32_t key;               /* stays the same when data.pak is made again */
    int kind, first, second, stat, target, line_count;     /* first, second: the numbers in its text */
    int reward, index;          /* index: of the item or character, or a weapon's family */
    int needs[8], need_count;   /* items to unlock before */
} Goal;

/* Everything special an item, weapon or character does */
typedef struct {
    Bonus bonuses[MAX_BONUSES], if_none;    /* if_none: given when there's no weapon to upgrade */
    Power powers[MAX_POWERS];
    int bonus_count, power_count, first_note, note_count;
} Perks;

typedef struct {
    char name[16];
    int x, y, w, h;         /* place in the texture, in pixels */
    float off_x, off_y;     /* middle of the art from its anchor, in game units */
    float width, height;    /* size in game units */
    int sheet, sharp_x, sharp_y, sharp_w, sharp_h;      /* place in the sharper art */
} Sprite;

typedef struct {
    char name[NAME_LENGTH];
    int goal;                           /* what unlocks it: a goal's number + 1, or 0 */
    int family, tier, price, better;    /* better: what two of these make, or -1. Hidden ones have tier -1 */
    bool melee, sweeps;
    int sprite, icon, bullet, empty;    /* empty: how it looks while reloading, or -1 */
    float cooldown, damage, accuracy, crit_chance, crit_damage, min_range, max_range, knockback, lifesteal;
    float recoil, recoil_time, shots, shot_spread, piercing, piercing_loss, bounce, bounce_loss, bullet_speed;
    float loudness, reload_every, reload_factor;    /* e.g. the Revolver pauses every 6 shots */
    int sounds[2], sound_count;
    float hit_radius, slow_radius, beam, beam_time, knock_through;    /* 0 when the files don't say */
    float press_length, press_radius, hits_trees;       /* for structures */
    float burn_time, bounce_on_crit, pierce_on_crit, alternates, faster_with_range, never_bounces, hits_twice, stacks, unhurt_damage, unhurt_every;
    struct { int stat; float amount; } scaling[4];
    Perks perks;
    int scaling_count, sets[3], set_count;
    Vec offset, art, muzzle;
    float area[4];              /* what a melee weapon hits: back, front, top, bottom, from its picture's middle */
} Weapon;

/* Shop items and level-up upgrades */
typedef struct {
    char name[NAME_LENGTH];
    int tier, price, most, icon, goal;
    Perks perks;
} Item;

typedef struct {
    char name[NAME_LENGTH];
    int icon, goal, picks;                  /* picks: how many weapons you choose */
    Perks perks;
    int choices[40], choice_count, items[6], item_count, weapons[4], weapon_count, parts[8], part_count;
    bool ban[MAX_ITEMS], want[MAX_ITEMS], no_upgrade[MAX_UPGRADES];
    bool picks_items;                       /* the choices are items, not weapons */
    int always, priced;                     /* an item every shop has, and one with its own price, or -1 */
    float price_change, tag_chance;    /* what its shops and level-ups offer */
} Character;

typedef struct { char name[NAME_LENGTH]; struct { int need; Bonus bonus; } steps[32]; int step_count; } Set;

typedef enum { STILL, CHASE, WANDER, CIRCLE, TRAIL, DISTANCE, EAT } Move;
typedef enum { SHOOT, CHARGE, SPAWN } AttackType;

typedef struct {
    AttackType type;
    int sprite;
    float cooldown, cooldown_spread, near, far, hurry, speed, damage, damage_per_wave;
    float count, spread, even, any_direction, charge_time, charge_speed, first_wait;
    float area, on_target, in_ring, outward, one_direct, turns_art;     /* where shots appear */
    float is_long, ahead, hit_radius, hurts_after, hurts_for;
    float spot_a, spot_b, from_spots;                  /* shots that appear on two set sides of you */
    float mid_charge, with_spawn, along_move, from_unit, spawns, windup, rest;    /* fired during a charge, or along with a spawn; spawns: kind of enemy it makes */
} Attack;

typedef struct {
    Move move;
    float range, range_spread;
    bool stays_within;
    Attack attacks[3];
    int attack_count;
    float below_health, after_seconds, faster;  /* when an elite switches to this one */
} Behavior;

typedef struct {
    char name[NAME_LENGTH];
    int sprite;
    float health, health_per_wave, speed, speed_spread, damage, damage_per_wave;
    float value, knockback_resistance, armor, body, drop_chance, crate_chance, always_drops, never_drops, never_buffed, leaves_first, shots_vanish;
    float is_boss, is_tree, is_flying;
    float shoot_when_hit, heal, heal_per_wave, aura;
    float buff_every, buff_count, buff_health, buff_damage, buff_speed;
    float hurry_every, hurry_speed, hurry_most, leaves_kind, leaves_count, hatches, eats, eats_slower, eats_health;
    float orbit[12], orbit_speed, orbit_radius, orbit_damage, orbit_growth;     /* shots that circle it, by distance */
    int orbit_count;
    Circle hurt, hit;
    Vec center;
    int grown[2], grown_count;           /* pictures after eating */
    Behavior behaviors[4];
    int behavior_count;
} EnemyKind;

typedef struct { int kind, least, most; float chance; } Unit;
typedef struct {
    float chance, start, interval, interval_step, interval_least, area, inset;
    int repeats, unit_count, least_danger, most_danger, first_wave, last_wave;
    bool calm_only;             /* stays away from elite and horde waves */
    bool at_edge;
    Unit units[MAX_UNITS];
} Group;
typedef struct { float seconds; int limit, first, count; } Wave;    /* first, count: its groups */

typedef struct { float health, damage; int special_waves; bool two_bosses; float speed, inflation; bool fog, hail; } Danger;    /* health, damage: % extra */

/* Nightmare's patterns of shots that cross the map: rows of places that each fire now and then */
typedef struct { int corner, along; Vec at, apart, dir, sway, sway_speed, stray; float slower, start, quicker, later; } HailRow;
typedef struct { float speed, every; HailRow rows[8]; int row_count; } Hail;
typedef struct { int sprite; float speed, health, hit, sees, zone, leap_time, leap_least, hurry, tree_damage, doubles, revive; } PetKind;
typedef struct { int sprite; Vec joint, art; } Leg;
typedef struct { uint32_t at, length; } Sound;      /* at: bytes into the sound data */

typedef struct {
    /* settings.ini */
    float scale, start_materials, base_max_hp, safe_longest, safe_shortest, safe_full_share, xp_offset;
    float worst_spread, turn_speed, bullet_radius, melee_width, knockback_push, sweep_width;
    float warning_seconds, safe_distance, spawner_count, horde_share, two_boss_health;
    float weapon_share, same_weapon, same_class, same_weapon_each, same_class_each, each_most;
    float same_weapon_early, same_class_early, two_weapons_until, one_weapon_until, tag_chance;
    float tier_first[3], tier_gain[3], tier_most[3];
    float zone_slow, bot_slow, slow_fades, fog_light, fog_light_last, zone_slow_radius, burn_seconds, mine_radius, blast_radius;
    float least_cooldown, drops_fall_from, drops_fall, least_drop_chance, horde_drops, most_on_ground, most_built, turret_luck;
    float bans, endless_harvesting;
    float far_zoom, ground_detail, volume, music_volume;

    char stat_names[STAT_COUNT][NAME_LENGTH];
    char zone_name[NAME_LENGTH];
    float zone_w, zone_h;
    struct { int first, count; uint8_t color[3], edge[3]; } grounds[MAX_GROUNDS];      /* each run gets one */
    int ground_count;
    uint8_t material_color[3], warning_color[3];

    float player_speed, player_body, attract_radius, touch_radius, fruit_heal, crate_heal, red_crate_heal;
    Circle player_hurt;
    Vec player_center, holds[BASE_SLOTS][BASE_SLOTS];
    int leg_count;
    Leg legs[2];

    Weapon weapons[MAX_WEAPONS];
    Item items[MAX_ITEMS], upgrades[MAX_UPGRADES];
    Character characters[MAX_CHARACTERS];
    Note notes[MAX_NOTES];
    Goal goals[MAX_GOALS];
    int goal_count;
    int character_count, note_count, looter;    /* looter: the kind of enemy, or -1 */
    Set sets[MAX_SETS];
    EnemyKind kinds[MAX_KINDS];
    Group groups[MAX_GROUPS];
    Wave every_wave, horde_wave, bait_wave, waves[MAX_WAVES];
    int bosses[4], elites[12];
    Danger dangers[7];
    Hail hails[12];
    int hail_count, endless[2][16], endless_count[2];       /* enemies that endless waves add: usual, Nightmare */
    PetKind pets[PET_TYPES];
    int weapon_count, item_count, upgrade_count, set_count, kind_count, group_count, wave_count, boss_count, elite_count, danger_count;

    Sprite sprites[MAX_SPRITES];
    int sprite_count;
    int spr_material, spr_material_icon, spr_warning, spr_fruit, spr_crate, spr_orbit, spr_hail;

    Sound sounds[MAX_SOUNDS];
    int sound_count, sound_rate;
    struct { float loudness; int count, sounds[3]; } events[FX_COUNT];

    uint32_t mark;              /* differs between packs, so a saved run only opens with its own */
    int texture_size;
    const uint8_t *texture, *sound_data;    /* these point into the loaded file */
    size_t texture_bytes, sound_bytes;
} Pack;

/* Fills pack from a loaded file. On failure, writes why into problem. */
bool pack_read(Pack *pack, const uint8_t *file, size_t size, char *problem, size_t problem_size);

#endif
