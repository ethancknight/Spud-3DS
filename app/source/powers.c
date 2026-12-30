/* What items, characters and special weapons do during a fight: explosions,
   burning, extra shots, turrets and so on. The rules are data from the pack. */
#include "fight.h"

#include <string.h>

#define MOST_CHAINED 4          /* a hit can cause a hit that causes a hit ... up to this deep */

static const float *stats(const Game *g) { return g->run->stats; }
static bool is_boss(const Game *g, const Enemy *e) { return g->pack->kinds[e->kind].is_boss > 0; }
static bool chance(Game *g, float share) { return share >= 1 || luck(g) < share; }

/* ---- explosions ------------------------------------------------------------- */

Blast *add_blast(Game *g, Vec at, float size, float damage, bool crit, int skip) {
    for (int i = 0; i < MAX_BLASTS; i++) {
        if (g->blasts[i].on) continue;
        g->blasts[i] = (Blast){true, false, crit, false, skip, at, g->pack->blast_radius * size * fmaxf(0.1f, 1 + stats(g)[BLAST_SIZE] / 100), damage, 0};
        return &g->blasts[i];
    }
    return NULL;
}

static void run_blasts(Game *g) {
    for (int i = 0; i < 8; i++) if (g->beams[i].on && (g->beams[i].age += STEP) > g->beams[i].time) g->beams[i].on = false;
    for (int i = 0; i < MAX_BLASTS; i++) {
        Blast *b = &g->blasts[i];
        if (!b->on) continue;
        b->age += STEP;
        if (b->age > 0.25f) { b->on = false; continue; }
        if (b->done) continue;
        b->done = true;
        Blast now = *b;
        for (int n = 0; n < MAX_ENEMIES; n++) {
            Enemy *e = &g->enemies[n];
            if (!targetable(e) || e->id == now.skip) continue;
            if (within(hurt_spot(g->pack, e), now.at, now.radius + g->pack->kinds[e->kind].hurt.radius)) {
                if (!now.quiet) powers_fire(g, ON_STRIKE, e, e->at);
                if (e->on) hit_enemy(g, e, (Blow){NULL, -1, now.damage, now.crit, false, false, {0, 0}, false, false});
            }
        }
    }
}

/* ---- burning and slowing ------------------------------------------------------- */

static void set_alight(Enemy *e, float damage, int burns) {
    if (e->burns > 0 && e->burn_damage > damage) damage = e->burn_damage;
    e->burn_damage = damage;
    if (burns > e->burns) e->burns = burns;
}

static Enemy *next_to_burn(Game *g, Vec from) {
    Enemy *best = NULL;
    float reach = 200;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e) || e->burns > 0 || g->pack->kinds[e->kind].is_tree > 0) continue;
        float far = length(sub(e->at, from));
        if (far <= reach) { reach = far; best = e; }
    }
    return best;
}

static void burn(Game *g, Enemy *e, const Weapon *fire) {
    float damage = g->by_pet ? run_pet_damage(g->run, fire, FIRE) : run_power_damage(g->run, fire, g->by_structure ? STRUCTURE : FIRE);
    /* Scared Sausage adds to every other burn, and each extra copy to its own. */
    float more = g->ember_damage - (fire == g->ember ? fire->damage : 0);
    if (more > 0) damage += roundf(more * (g->by_structure ? 1 : fmaxf(0, 1 + stats(g)[DAMAGE] / 100)));
    set_alight(e, damage, (int)fire->burn_time);
    for (int n = 0; n < (int)stats(g)[BURNING_SPREAD]; n++) {       /* each jump starts from the last one */
        if (!(e = next_to_burn(g, e->at))) return;
        set_alight(e, damage, (int)fire->burn_time);
    }
}

static void run_burning(Game *g) {
    float quick = stats(g)[BURN_SPEED] / 100;
    float seconds = g->pack->burn_seconds * fmaxf(0.1f, 1 - quick);     /* 20% faster means 20% less waiting */
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e)) continue;
        e->slowed = fmaxf(0, e->slowed - g->pack->slow_fades * STEP);
        e->weak_left = cool(e->weak_left);
        if (e->burns <= 0) continue;
        e->burn_wait += STEP;
        if (e->burn_wait < seconds) continue;
        e->burn_wait = 0;
        e->burns--;
        float extra = e->health * stats(g)[BURN_SHARE] / (is_boss(g, e) ? 1000 : 100) / fmaxf(1, g->endless / 5);
        hit_enemy(g, e, (Blow){NULL, -1, e->burn_damage + extra, false, false, false, {0, 0}, true, false});
    }
}

/* Takes away speed, which comes back bit by bit. Enemies that are already slow
   barely get slower (in-game codex). */
void slow(Enemy *e, float speed) {
    float share = e->slowed / fmaxf(1, e->speed);
    if (share > 0.7f || speed <= 0) return;
    if (share > 0.45f) speed /= 20;
    e->slowed = fminf(e->speed * 0.9f, e->slowed + speed);
}

void powers_slow_around(Game *g, Vec at, const Weapon *w) {
    float reach = w && w->slow_radius > 0 ? w->slow_radius : g->pack->zone_slow_radius;
    for (int i = 0; i < MAX_ENEMIES; i++)
        if (targetable(&g->enemies[i]) && within(g->enemies[i].at, at, reach)) slow(&g->enemies[i], g->pack->zone_slow);
}

/* ---- extra shots ------------------------------------------------------------------ */

/* Each shot looks for its own target, starting with the nearest. */
static void shoot_around(Game *g, const Weapon *w, Vec at, int count, const Enemy *from, bool aimed, bool slows) {
    int seen[MAX_PIERCED] = {from ? from->id : 0}, known = from ? 1 : 0;
    float start = luck(g) * 2 * PI;
    for (int n = 0; n < count; n++) {
        float angle = start + 2 * PI * (float)n / (float)count;
        Enemy *target = aimed ? nearest(g, at, 600, seen, known) : NULL;
        if (target) {
            Vec to = sub(hurt_spot(g->pack, target), at);
            angle = atan2f(to.y, to.x);
            if (known < MAX_PIERCED) seen[known++] = target->id;
        }
        bool crit = luck(g) < run_weapon_crit(g->run, w);
        Bullet *b = add_bullet(g, w, at, angle, run_power_damage(g->run, w, SHOT) * (crit ? w->crit_damage : 1), crit);
        if (!b) return;
        b->slows = slows;
        if (from) b->hits[b->hit_count++] = from->id;
    }
}

/* ---- structures ---------------------------------------------------------------------- */

void build(Game *g, Action type, const Weapon *w, Vec at) {
    int count = 0, spot = -1, any = 0;
    for (int i = 0; i < MAX_BUILT; i++) {
        if (!g->built[i].on) { if (spot < 0) spot = i; continue; }
        if (luck(g) * (float)++count < 1) any = i;
    }
    if (spot < 0 || count >= (int)g->pack->most_built) spot = any;      /* a random old one makes room */
    g->built[spot] = (Built){true, false, false, type, w, keep_inside(g, at, 50), type == DO_GARDEN ? structure_seconds(g, w) : 0, 0};
}

static Vec building_spot(Game *g, bool mine) {
    if (stats(g)[STRUCTURES_TOGETHER] > 0 && !mine)
        return add((Vec){g->zone_w / 2, g->zone_h / 2}, (Vec){between(g, -160, 160), between(g, -120, 120)});
    return (Vec){between(g, 80, g->zone_w - 80), between(g, 80, g->zone_h - 80)};
}

/* How much longer or shorter everything takes that structures do. */
static float structure_wait(const Game *g) {
    float quick = (stats(g)[STRUCTURE_SPEED] + stats(g)[ATTACK_SPEED] * stats(g)[STRUCTURE_SHARE] / 100) / 100;
    return quick >= 0 ? 1 / (1 + quick) : 1 - quick;
}

float structure_seconds(const Game *g, const Weapon *w) {
    return w->cooldown / 60 * structure_wait(g);
}

static void turret_fire(Game *g, Built *t, const Enemy *target) {
    const Weapon *w = t->weapon;
    Vec to = sub(hurt_spot(g->pack, target), t->at);
    float aim = atan2f(to.y, to.x), stray = fmaxf(0, 1 - w->accuracy) * g->pack->worst_spread * PI / 180;
    int shots = (int)w->shots;
    t->faces_left = to.x < 0;
    for (int n = 0; n < shots; n++) {
        bool crit = stats(g)[STRUCTURE_CRITS] > 0 && luck(g) < stats(g)[CRIT] / 100;
        float angle = shots > 3 ? aim + 2 * PI * (float)n / (float)shots : aim + between(g, -stray, stray);
        Bullet *b = add_bullet(g, w, add(t->at, (Vec){0, -20}), angle, run_power_damage(g->run, w, STRUCTURE) * (crit ? w->crit_damage : 1), crit);
        if (!b) return;
        b->structure = true;
        b->pierce += (int)stats(g)[PIERCING];           /* these stats do count for structures (codex) */
        b->bounce += (int)stats(g)[BOUNCE];
    }
    if (w->sound_count) noise_add(g->noises, w->sounds[0], w->loudness * 0.6f);
}

static float mine_size(const Weapon *w) {
    for (int i = 0; i < w->perks.power_count; i++) if (w->perks.powers[i].action == DO_EXPLODE) return w->perks.powers[i].amount;
    return 1;
}

/* Turrets go for enemies first, then trees if they can see them. */
static Enemy *turret_target(Game *g, const Built *t) {
    Enemy *e = nearest(g, t->at, t->weapon->max_range, NULL, 0);
    return e && (t->weapon->hits_trees > 0 || g->pack->kinds[e->kind].is_tree <= 0) ? e : NULL;
}

/* Whether you or an enemy stand on it. The plate is a lying pill shape. */
static bool on_mine(const Game *g, const Built *t) {
    const Weapon *w = t->weapon;
    float radius = w->press_radius > 0 ? w->press_radius : g->pack->mine_radius, half = fmaxf(0, w->press_length - radius);
    Vec feet = {clamp(g->at.x, t->at.x - half, t->at.x + half), t->at.y};
    if (within(g->at, feet, radius + g->pack->player_body)) return true;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &g->enemies[i];
        if (!targetable(e) || g->pack->kinds[e->kind].is_tree > 0) continue;
        if (within(e->at, (Vec){clamp(e->at.x, t->at.x - half, t->at.x + half), t->at.y}, radius + g->pack->kinds[e->kind].body)) return true;
    }
    return false;
}

static void run_built(Game *g) {
    for (int i = 0; i < MAX_BUILT; i++) {
        Built *t = &g->built[i];
        if (!t->on) continue;
        const Weapon *w = t->weapon;
        t->pop = cool(t->pop);
        t->wait = cool(t->wait);
        if (t->wait > 0) continue;
        if (t->type == DO_GARDEN) {
            drop(g, FRUIT, add(t->at, (Vec){0, 40}), 1);
            t->wait = structure_seconds(g, w);
        } else if (t->type == DO_MEDIC) {
            if (g->health >= (float)run_max_hp(g->run) || !within(t->at, g->at, w->max_range)) continue;
            heal(g, (int)run_power_damage(g->run, w, STRUCTURE));
            t->wait = structure_seconds(g, w);
        } else {
            bool stepped_on = false;
            Enemy *e = NULL;
            if (t->type == DO_TURRET) {
                e = turret_target(g, t);
                if (!e) continue;
                turret_fire(g, t, e);
                t->wait = structure_seconds(g, w) * between(g, 1 - g->pack->turret_luck, 1 + g->pack->turret_luck);
            } else {                    /* a landmine clicks when stepped on, and explodes when stepped off */
                stepped_on = on_mine(g, t);
                if (stepped_on) t->pressed = true;
                if (stepped_on || !t->pressed) continue;
                add_blast(g, t->at, mine_size(w), run_power_damage(g->run, w, STRUCTURE_BLAST), false, 0);
                t->on = false;
            }
        }
        t->pop = 0.15f;
    }
}

/* ---- setting powers off ------------------------------------------------------------- */

static Enemy *random_enemy(Game *g) {
    Enemy *pick = NULL;
    int seen = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (targetable(e) && !(g->pack->kinds[e->kind].is_tree > 0) && luck(g) * (float)++seen < 1) pick = e;
    }
    return pick;
}

static void act(Game *g, const Power *w, Enemy *e, Vec at) {
    const Weapon *arms = w->weapon >= 0 ? &g->pack->weapons[w->weapon] : NULL;
    switch ((Action)w->action) {
        case DO_STRIKE:
            e = w->trigger == ON_DODGE ? nearest(g, g->at, 400, NULL, 0) : random_enemy(g);
            if (e) hit_enemy(g, e, (Blow){NULL, -1, fmaxf(1, roundf(w->amount * stats(g)[w->of])), false, false, false, {0, 0}, false, false});
            break;
        case DO_HEAL: heal(g, (int)w->amount); break;
        case DO_GOLD: run_gain(g->run, (int)w->amount); break;
        case DO_EXPLODE: {
            bool crit = luck(g) < run_weapon_crit(g->run, arms);
            Blast *b = add_blast(g, at, w->amount, run_power_damage(g->run, arms, BLAST) * (crit ? arms->crit_damage : 1), crit, 0);
            if (b) b->quiet = w->trigger == ON_KILL || w->trigger == ON_FRUIT;      /* Rip and Tear, Spicy Sauce (wiki) */
            break;
        }
        case DO_SHOOT: case DO_SLOW_SHOT: shoot_around(g, arms, at, (int)w->amount, e, w->of > 0, w->action == DO_SLOW_SHOT); break;
        case DO_BURN: if (e) burn(g, e, arms); break;
        case DO_TURRET: case DO_GARDEN: case DO_MEDIC: case DO_MINE: build(g, (Action)w->action, arms, at); break;
        default: break;
    }
}

void powers_fire(Game *g, Trigger trigger, Enemy *e, Vec at) {
    if (g->chain >= MOST_CHAINED) return;
    g->chain++;
    for (int i = 0; i < g->power_count; i++) {
        const Power *w = g->powers[i].power;
        if (w->trigger != (int)trigger) continue;
        if (w->action == DO_BURN) {         /* four 25% chances make a sure 100% (wiki) */
            if (chance(g, w->chance * (float)g->powers[i].copies)) act(g, w, e, at);
        } else for (int n = 0; n < g->powers[i].copies; n++) if (chance(g, w->chance)) act(g, w, e, at);
    }
    g->chain--;
}

float powers_strike(Game *g, Enemy *e, const Blow *blow) {
    const Weapon *w = blow->weapon;
    float stronger = 1;
    if (!w || g->chain >= MOST_CHAINED) return 1;
    g->chain++;
    g->by_structure = blow->structure;
    g->by_pet = blow->pet;
    /* A turret's shots don't use % Damage, but its explosions do. */
    float boost = blow->structure ? run_power_damage(g->run, w, STRUCTURE_BLAST) / run_power_damage(g->run, w, STRUCTURE) : run_blast_boost(g->run, w);
    for (int i = 0; i < w->perks.power_count; i++) {
        const Power *power = &w->perks.powers[i];
        if (power->trigger != ON_STRIKE || !chance(g, power->chance)) continue;
        if (power->action == DO_EXPLODE) {
            add_blast(g, hurt_spot(g->pack, e), power->amount, blow->damage * boost, blow->crit, w->melee ? 0 : e->id);
            if (!w->melee) stronger = boost;
            g->no_push = true;
        } else if (power->action == DO_ONE_SHOT) { if (!is_boss(g, e)) stronger = 1e6f; }
        else if (power->action == DO_SLOW) {
            if (power->amount > 0) slow(e, clamp(power->amount * stats(g)[power->of] / 100, 0, 0.9f) * e->speed);
            else powers_slow_around(g, e->at, w);
        } else act(g, power, e, hurt_spot(g->pack, e));
    }
    g->by_structure = g->by_pet = false;
    g->chain--;
    if (!blow->pet && e->on) powers_fire(g, ON_STRIKE, e, e->at);      /* turrets and items' shots count too */
    return stronger;
}

void powers_kill(Game *g, Enemy *e, const Blow *blow) {
    bool tree = g->pack->kinds[e->kind].is_tree > 0;
    if (blow->crit && blow->slot >= 0) {
        if (chance(g, stats(g)[CRIT_KILL_HEAL] / 100)) heal(g, 1);
        if (chance(g, stats(g)[CRIT_KILL_GOLD] / 100)) run_gain(g->run, 1);
    }
    if (blow->slot >= 0 && blow->slot < g->run->weapon_count && !tree) {
        const Weapon *w = &g->pack->weapons[g->run->weapons[blow->slot]];
        g->held[blow->slot].kills++;
        for (int i = 0; i < w->perks.power_count; i++) {
            const Power *power = &w->perks.powers[i];
            if (power->trigger == ON_CRIT_KILL && blow->crit && chance(g, power->chance)) act(g, power, e, e->at);
            if (power->trigger == KILLS && g->held[blow->slot].kills % (int)fmaxf(1, power->chance) == 0) {
                g->run->earned[power->of] += power->amount;
                run_refresh(g->run);
            }
        }
    }
    if (!tree && (e->burns > 0 || blow->fire)) run_count_burn_kill(g->run);
    powers_fire(g, tree ? ON_TREE : ON_KILL, e, e->at);
}

/* ---- the clock ------------------------------------------------------------------------ */

static void look_around(Game *g) {
    g->run->live.enemies = g->run->live.burning = g->run->live.trees = g->run->live.structures = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &g->enemies[i];
        if (!targetable(e)) continue;
        if (g->pack->kinds[e->kind].is_tree > 0) g->run->live.trees++;
        else g->run->live.enemies++;
        g->run->live.burning += e->burns > 0;
    }
    for (int i = 0; i < MAX_BUILT; i++) g->run->live.structures += g->built[i].on && g->built[i].type != DO_MINE;
    for (int i = 0; i < g->pet_count; i++) g->run->live.structures += g->pets[i].type == WANDERING_BOT || g->pets[i].type == BOT_O_MINE;
    g->run->live.health = clamp(g->health / (float)run_max_hp(g->run), 0, 1);
    g->run->live.still = g->walk <= 0;
    run_refresh(g->run);
    g->health = fminf(g->health, (float)run_max_hp(g->run));
}

/* True when a step crosses another multiple of that many seconds. */
static bool rings(const Game *g, float every) { return floorf(g->time / every) > floorf((g->time - STEP) / every); }

void powers_start(Game *g) {
    int copies;
    const Perks *k;
    for (int i = 0; (k = run_perks(g->run, i, &copies)); i++) {
        bool weapon = i > 0 && i <= g->run->weapon_count;
        for (int n = 0; copies > 0 && n < k->power_count; n++) {
            const Power *w = &k->powers[n];
            if (weapon && w->trigger != AT_START) continue;     /* handled where it hits and kills */
            if (w->trigger == ON_FRUIT) g->wants_fruit = true;
            if (w->action == DO_PET) pets_add(g, k, w, copies * (int)w->amount);
            if (w->action == DO_PET || w->action == DO_PET_ARMS) continue;
            if (g->power_count < MAX_ACTIVE) {
                g->powers[g->power_count].power = w;
                g->powers[g->power_count++].copies = copies;
            }
            if (w->trigger == ON_STRIKE && w->action == DO_BURN) {
                g->ember = &g->pack->weapons[w->weapon];
                g->ember_damage += g->ember->damage * (float)copies;
            }
            if (w->trigger != AT_START) continue;           /* the first landmine is there at the start too */
            for (int c = 0; c < copies * (int)clamp(w->amount, 1, 8); c++) act(g, w, NULL, building_spot(g, w->action == DO_MINE));
        }
        for (int n = 0; copies > 0 && n < k->bonus_count; n++) {
            if (k->bonuses[n].when == FULL_FRUIT) g->wants_fruit = true;
            if (k->bonuses[n].when == TIMED) g->has_timed = true;
        }
    }
    look_around(g);
}

static void run_timed_bonuses(Game *g) {
    int copies;
    const Perks *k;
    if (!g->has_timed) return;
    for (int i = 0; (k = run_perks(g->run, i, &copies)); i++)
        for (int n = 0; copies > 0 && n < k->bonus_count; n++)
            if (k->bonuses[n].when == TIMED && rings(g, k->bonuses[n].every))
                g->run->now[k->bonuses[n].stat] += k->bonuses[n].amount * (float)copies;
}

void powers_run(Game *g) {
    for (int i = 0; i < g->power_count; i++) {
        const Power *w = g->powers[i].power;
        bool mines = w->trigger == AT_START && w->action == DO_MINE;
        if ((w->trigger != EVERY && !mines) || !rings(g, fmaxf(0.5f, w->chance * (mines ? structure_wait(g) : 1)))) continue;
        for (int n = 0; n < g->powers[i].copies * (mines ? (int)fmaxf(1, w->amount) : 1); n++)
            act(g, w, NULL, mines ? building_spot(g, true) : add(g->at, g->pack->player_center));
    }
    run_timed_bonuses(g);
    if (rings(g, 1)) {
        if (stats(g)[BLEEDING] > 0) hurt_yourself(g, stats(g)[BLEEDING]);
        if (stats(g)[TORTURE] > 0) heal(g, -(int)stats(g)[TORTURE]);        /* minus: the one kind still allowed */
    }
    run_built(g);
    run_burning(g);
    run_blasts(g);
    if (rings(g, 0.1f)) look_around(g);
}
