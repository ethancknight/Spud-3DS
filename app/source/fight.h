/* Shared between game.c and powers.c only: small helpers and the parts of a
   fight they both need. */
#ifndef FIGHT_H
#define FIGHT_H

#include <math.h>

#include "game.h"

#define PI 3.14159265f

static inline Vec add(Vec a, Vec b) { return (Vec){a.x + b.x, a.y + b.y}; }
static inline Vec sub(Vec a, Vec b) { return (Vec){a.x - b.x, a.y - b.y}; }
static inline Vec times(Vec a, float n) { return (Vec){a.x * n, a.y * n}; }
static inline Vec along(float angle) { return (Vec){cosf(angle), sinf(angle)}; }
static inline float dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y; }
static inline float length(Vec a) { return sqrtf(dot(a, a)); }
static inline float clamp(float v, float low, float high) { return v < low ? low : v > high ? high : v; }
static inline float cool(float v) { return v > STEP ? v - STEP : 0; }
static inline bool within(Vec a, Vec b, float reach) { Vec d = sub(a, b); return dot(d, d) <= reach * reach; }
/* All of a fight's chance comes from one place, so two systems roll the same. */
static inline float luck(Game *g) { return run_random(g->players[0].run); }
static inline float between(Game *g, float low, float high) { return run_between(g->players[0].run, low, high); }
static inline bool targetable(const Enemy *e) { return e->on && e->warning <= 0; }
static inline Vec hurt_spot(const Pack *p, const Enemy *e) { return add(e->at, p->kinds[e->kind].hurt.at); }
static inline Vec keep_inside(const Game *g, Vec at, float edge) {
    return (Vec){clamp(at.x, edge, g->zone_w - edge), clamp(at.y, edge, g->zone_h - edge)};
}

/* One hit on an enemy. direct hits come from the weapons you hold, and are the
   only ones that steal life and set off "on hit" powers of items. */
typedef struct {
    const Weapon *weapon;       /* NULL for burns and the like */
    int slot;                   /* the weapon you hold, or -1 */
    float damage;
    bool crit, direct, structure;
    Vec dir;
    bool fire;                  /* from burning */
    bool pet;
} Blow;

/* Does something for every player still standing, who is g->me meanwhile. */
#define EACH_PLAYER(g) for (Player *was_ = (g)->me, *p_ = (g)->players; p_ || ((g)->me = was_, false); \
                            p_ = p_ + 1 < (g)->players + (g)->player_count ? p_ + 1 : NULL) \
                           if (!((g)->me = p_)->down)

/* game.c */
Player *closest(Game *g, Vec from);                 /* the nearest player still standing */
float team(const Game *g, int stat);               /* that stat of both players added up */
void hit_enemy(Game *g, Enemy *e, Blow blow);
Enemy *nearest(Game *g, Vec from, float reach, const int *skip, int skip_count);
Enemy *nearest_edge(Game *g, Vec from, float least, float reach, float *far);
bool touches_player(const Game *g, Vec at, float radius);
Bullet *add_bullet(Game *g, const Weapon *w, Vec at, float angle, float damage, bool crit);
void heal(Game *g, int amount);
void hurt_yourself(Game *g, float damage);
void drop(Game *g, DropType type, Vec at, int value);
void effect(Game *g, Effect which);

void take_material(Game *g, int value, bool doubled);

/* pets.c */
void pets_add(Game *g, const Perks *from, const Power *power, int count);
void pets_run(Game *g);
Vec pets_bait(Game *g, Vec from);             /* the closest thing enemies want to attack */
bool pets_take_hit(Game *g, Vec at, float radius);  /* a Scapegoat was there */
bool pets_block(Game *g, Vec at, float radius);     /* a Jellyshield was there */

/* powers.c */
Blast *add_blast(Game *g, Vec at, float size, float damage, bool crit, int skip);     /* NULL if there are too many */
void build(Game *g, Action type, const Weapon *w, Vec at);
float structure_seconds(const Game *g, const Weapon *w);
void slow(Enemy *e, float speed);
void powers_start(Game *g);                         /* at the start of a wave */
void powers_run(Game *g);                           /* every step */
/* Sets off every power of the character and items that waits for this. */
void powers_fire(Game *g, Trigger trigger, Enemy *e, Vec at);
/* Sets off the "on hit" powers of a weapon. Returns how much stronger the hit
   itself gets, because an exploding shot does explosion damage. */
float powers_strike(Game *g, Enemy *e, const Blow *blow);
void powers_slow_around(Game *g, Vec at, const Weapon *w);
void powers_kill(Game *g, Enemy *e, const Blow *blow);

#endif
