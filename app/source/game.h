/* One wave of fighting. Knows nothing about screens or buttons. */
#ifndef GAME_H
#define GAME_H

#include "noise.h"
#include "run.h"

#define MAX_ENEMIES 128
#define MAX_BULLETS 160
#define MAX_SHOTS 320
#define MAX_DROPS 80
#define MAX_POPUPS 28
#define MAX_PIERCED 24
#define MAX_TIMERS 64
#define MAX_BOSSES 8
#define MAX_PETS 24
#define MAX_BLASTS 24
#define MAX_BUILT 64
#define MAX_ACTIVE 64
#define MAX_PLAYERS 2
#define STEP (1.0f / 60.0f)

typedef enum { FIGHTING, CLEARED, DIED } Phase;

/* "who" in the things below is the player they belong to: a place in players. */

typedef struct {
    bool on, faces_left, buffed;
    int kind, id;
    float warning;              /* counts down while only the red X shows */
    float health, max_health, speed, power, flash, walk, age;   /* power: damage multiplier */
    Vec at, push, goal, aim;    /* aim: where whoever it hunts is */
    float goal_wait, range, spin, usual_speed;   /* spin: angle of the shots that circle it */
    int eaten, meals;           /* Gobblers eat materials and grow */
    int state;                  /* which behavior: bosses switch between several */
    float waits[3];
    int winding;                /* attack being prepared, or -1 */
    float windup, charge_left, rest, pulse, hurry_wait;
    int hurried;
    Vec charge;
    bool was_weak;              /* takes extra damage only once */
    int burns, spread;          /* how many more times it burns, and how often that jumps on */
    uint32_t near_healers;      /* which healers' circles it is inside, by their place in the list */
    float burn_damage, burn_wait, slowed, chill, weak_left;     /* slowed: speed lost for now, chill: % for good */
    bool near_bot;
    int burner;                 /* who set it on fire */
} Enemy;

typedef struct {
    bool on, crit, slows, structure, pet, bounced;
    const Weapon *weapon;
    int slot, who;              /* slot: the held weapon it came from, or -1 */
    Vec at, dir;
    float left, damage, speed;  /* left: distance to fly */
    int pierce, bounce, hit_count, hits[MAX_PIERCED];
} Bullet;

/* Fired by enemies. Some appear in place: they show first, then hurt. */
typedef struct { bool on, turns; int sprite, owner; Vec at, speed; float damage, left, delay, angle, is_long, radius; bool hail; Vec sway, sway_speed; float age; } Shot;

typedef enum { MATERIAL, FRUIT, CRATE, RED_CRATE } DropType;
typedef struct { bool on, pulled; DropType type; Vec at; float speed; int value, who; } Drop;
typedef enum { NORMAL_HIT, CRIT_HIT, PLAYER_HIT, HEALED } PopupType;
typedef struct { bool on; PopupType type; Vec at; float age; int amount; } Popup;
/* quiet: sets off no "on hit" items */
typedef struct { bool on, done, crit, quiet; int skip; Vec at; float radius, damage, age; int who; } Blast;
/* Turrets, landmines and gardens */
typedef struct { bool on, faces_left, pressed; Action type; const Weapon *weapon; Vec at; float wait, pop; int who; } Built;
typedef struct { bool on; int sprite; Vec from, to; float width, age, time; } Beam;
typedef struct { const Group *group; float next, interval; int left; } Timer;

typedef struct {
    bool on, faces_left, down;  /* down: a Scapegoat that waits for help */
    PetType type;
    const Weapon *arms, *other; /* other: what a pet does now and then, if anything */
    float amount;               /* size of the leap's explosion, or seconds between landmines */
    Vec at, goal, leap;
    float goal_wait, wait, other_wait, leaping, health, safe, help, walk;
    int who;
} Pet;

typedef struct {
    float angle, wait, kick;
    float swing;                /* seconds into a melee attack, below 0 when resting */
    Swing times;
    float distance;             /* how far this attack goes */
    bool sweeping;              /* for weapons that switch between two kinds of attack */
    bool reloading;             /* in the long wait after every few shots */
    int shots_fired, kills, hit_count, hits[64];
} Held;

typedef struct {
    Run *run;
    Vec at;
    bool down;                  /* out until the next wave */
    float health, safe, walk, regen_wait, steal_wait, still_time;
    bool faces_left;
    int harvested, most_health;
    int shields;                /* hits that will do nothing */
    float unhurt;               /* seconds since you last took damage */
    bool has_timed;
    const Weapon *ember;        /* the burn that makes other burns stronger (Scared Sausage), and by how much */
    float ember_damage;
    int moths;                  /* Doc Moths close enough to help */
    float pet_quick;
    Held held[MAX_HELD];
    struct { const Power *power; int copies; } powers[MAX_ACTIVE];
    int power_count;
} Player;

typedef struct {
    Player players[MAX_PLAYERS], *me;       /* me: who is having their turn. Between steps, whose screen this is */
    int player_count, seat;                 /* seat: whose screen this is */
    int turn;                               /* who gets the next single material */
    const Pack *pack;
    Noises *noises;
    Phase phase;
    uint32_t ground_seed;
    float time, length, phase_time, zone_w, zone_h;
    int next_id, crates_dropped, lit;       /* lit: who the last hit set on fire */
    int bosses[MAX_BOSSES];     /* bosses, then elites: places in enemies, or -1 */
    int real_bosses, elites;    /* how many of each there were */
    bool last_wave, boss_gone, half_done;
    float endless;              /* how much harder an endless wave is */
    Group made[24];             /* groups that endless waves and special Baits add */
    int made_count;
    const Hail *hail;
    float hail_wait[8];
    float light;                /* how far you see in the fog, or 0 without fog */

    int wave_kills, sent_away;  /* sent_away: enemies that left to make room */
    bool by_structure, by_pet, no_push;
    int looters_sent;
    int chain;                  /* how deep powers are setting each other off */

    Enemy enemies[MAX_ENEMIES];
    Bullet bullets[MAX_BULLETS];
    Shot shots[MAX_SHOTS];
    Drop drops[MAX_DROPS];
    Popup popups[MAX_POPUPS];
    Timer timers[MAX_TIMERS];
    int timer_count;
    Blast blasts[MAX_BLASTS];
    Beam beams[8];
    Built built[MAX_BUILT];
    Pet pets[MAX_PETS];
    int pet_count;
} Game;

/* partner is a second player's run, or NULL to play alone. */
void game_start(Game *game, Run *run, Run *partner, Noises *noises);
/* One 60th of a second. sticks has the direction each player walks, length 0 to 1. */
void game_step(Game *game, const Vec *sticks);

int game_enemy_count(const Game *game);
Vec game_weapon_spot(const Game *game, const Player *who, int slot);
/* Where a melee weapon is mid-swing: how far out, and turned how much. */
typedef struct { Vec at; float turn; bool hurts; } SwingPose;     /* at: from its resting place, forwards and sideways */
SwingPose game_swing(const Game *game, const Player *who, int slot);
Vec game_orbit_spot(const Game *game, const Enemy *enemy, int index);

#endif
