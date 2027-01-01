/* The pets that some items bring along. How fast they are and how far they see
   comes from the pack. */
#include "fight.h"

#define FRONT 40.0f             /* how far a pet's middle is above its feet */

static const PetKind *facts(const Game *g, const Pet *p) { return &g->pack->pets[p->type]; }
static Vec middle(const Pet *p) { return add(p->at, (Vec){0, -FRONT / 2}); }

void pets_add(Game *g, const Perks *from, const Power *power, int count) {
    for (int n = 0; n < count && g->pet_count < MAX_PETS; n++) {
        Pet *p = &g->pets[g->pet_count++];
        *p = (Pet){0};
        p->who = (int)(g->me - g->players);
        p->on = true;
        p->type = (PetType)power->of;
        p->arms = power->weapon >= 0 ? &g->pack->weapons[power->weapon] : NULL;
        for (int i = 0; i < from->power_count; i++) {
            const Power *other = &from->powers[i];
            if (other->action != DO_PET_ARMS || other->of != power->of) continue;
            p->other = &g->pack->weapons[other->weapon];
            p->amount = other->amount;
        }
        p->at = p->goal = keep_inside(g, add(g->me->at, times(along(luck(g) * 2 * PI), 90)), 40);
        p->health = facts(g, p)->health;
        p->other_wait = p->type == BOT_O_MINE ? p->amount : p->other ? p->other->cooldown / 60 : 0;
        p->walk = luck(g) * 6;
    }
}

/* ---- moving ------------------------------------------------------------- */

static void go(Game *g, Pet *p, Vec to, float stop) {
    Vec way = sub(to, p->at);
    float far = length(way), step = facts(g, p)->speed * g->me->pet_quick * STEP;
    if (far <= stop) return;
    if (step > far) step = far;
    p->at = keep_inside(g, add(p->at, times(way, step / far)), 24);
    if (fabsf(way.x) > 4) p->faces_left = way.x < 0;
    p->walk += STEP * 10;
}

static void stroll(Game *g, Pet *p) {
    p->goal_wait = cool(p->goal_wait);
    if (p->goal_wait <= 0 || within(p->at, p->goal, 24)) {
        p->goal = (Vec){g->zone_w * (0.5f + between(g, -0.4f, 0.4f)), g->zone_h * (0.5f + between(g, -0.4f, 0.4f))};
        p->goal_wait = 8;
    }
    go(g, p, p->goal, 20);
}

static void circle(Game *g, Pet *p, int index, float radius, float turn) {
    p->at = add(add(g->me->at, g->pack->player_center), times(along(g->time * turn + (float)index * 2.1f), radius));
    p->walk += STEP * 6;
}

/* ---- finding enemies -------------------------------------------------------- */

/* The closest one this kind of pet goes for. */
static Enemy *prey(Game *g, const Pet *p, float reach) {
    Enemy *best = NULL;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        const EnemyKind *kind = &g->pack->kinds[e->kind];
        if (!targetable(e) || kind->is_tree > 0) continue;
        if ((p->type == RATZILLA && kind->is_boss > 0) || (p->type == BLAZEMANDER && e->burns > 0)) continue;
        Vec to = sub(e->at, p->at);
        float far = dot(to, to);
        if (far > reach * reach) continue;
        reach = sqrtf(far);
        best = e;
    }
    return best;
}

static Enemy *toughest(Game *g, const Pet *p, float reach, float least) {
    Enemy *best = NULL;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e) || g->pack->kinds[e->kind].is_tree > 0 || within(e->at, p->at, least) || !within(e->at, p->at, reach)) continue;
        if (!best || e->max_health > best->max_health) best = e;
    }
    return best;
}

/* ---- attacking ------------------------------------------------------------------ */

static bool crits(Game *g, const Weapon *w) { return luck(g) < run_weapon_crit(g->me->run, w); }

static void bite(Game *g, Pet *p) {
    const Weapon *w = p->arms;
    if (p->wait > 0) return;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e) || g->pack->kinds[e->kind].is_tree > 0) continue;
        if (!within(hurt_spot(g->pack, e), middle(p), facts(g, p)->hit + g->pack->kinds[e->kind].hurt.radius)) continue;
        bool crit = crits(g, w);
        hit_enemy(g, e, (Blow){w, -1, run_pet_damage(g->me->run, w, SHOT) * (crit ? w->crit_damage : 1), crit, false, false, {0, 0}, false, true});
        p->wait = w->cooldown / 60;
    }
}

static void shoot(Game *g, Pet *p, const Weapon *w, float angle, bool structure) {
    bool crit = (!structure || g->me->run->stats[STRUCTURE_CRITS] > 0) && crits(g, w);
    Bullet *b = add_bullet(g, w, middle(p), angle, run_pet_damage(g->me->run, w, structure ? STRUCTURE : SHOT) * (crit ? w->crit_damage : 1), crit);
    if (!b) return;
    b->structure = structure;
    b->pet = !structure;
    b->pierce += (int)g->me->run->stats[PIERCING];
    b->bounce += (int)g->me->run->stats[BOUNCE];
    if (p->type == CATLING_GUN) b->left = fmaxf(100, b->left + g->me->run->stats[RANGE]);
    if (w->sound_count) noise_add(g->noises, w->sounds[0], w->loudness * 0.6f);
}

static void shoot_nearest(Game *g, Pet *p, float reach, bool structure, float seconds) {
    if (p->wait > 0) return;
    Enemy *e = prey(g, p, reach);
    if (!e) return;
    Vec to = sub(hurt_spot(g->pack, e), middle(p));
    p->faces_left = to.x < 0;
    float more = fmaxf(0, g->me->run->stats[PROJECTILES]) * 0.1f;
    for (int n = 0; n < 1 + (int)g->me->run->stats[PROJECTILES] || n == 0; n++) shoot(g, p, p->arms, atan2f(to.y, to.x) + between(g, -more, more), structure);
    p->wait = seconds;
}

/* Bonk Dog jumps at the toughest enemy and lands with a bang. */
static bool leap(Game *g, Pet *p) {
    const PetKind *k = facts(g, p);
    if (p->leaping > 0) {
        p->at = keep_inside(g, add(p->at, times(p->leap, STEP)), 24);
        p->leaping -= STEP;
        if (p->leaping > 0) return true;
        bool crit = crits(g, p->other);
        add_blast(g, p->at, p->amount, run_pet_damage(g->me->run, p->other, BLAST) * (crit ? p->other->crit_damage : 1), crit, 0);
        p->other_wait = p->other->cooldown / 60;
        return true;
    }
    if (!p->other || p->other_wait > 0) return false;
    Enemy *e = toughest(g, p, k->sees, k->leap_least);
    if (!e) return false;
    p->leaping = fmaxf(0.1f, k->leap_time);
    p->leap = times(sub(e->at, p->at), 1 / p->leaping);
    p->faces_left = p->leap.x < 0;
    return true;
}

/* ---- each kind -------------------------------------------------------------------- */

static void hunt(Game *g, Pet *p) {
    if (p->type == BONK_DOG && leap(g, p)) { bite(g, p); return; }
    Enemy *e = prey(g, p, facts(g, p)->sees);
    if (e) go(g, p, e->at, 6);
    else go(g, p, g->me->at, 110);
    bite(g, p);
    if (p->type != BLAZEMANDER || !p->other || p->other_wait > 0) return;
    float start = luck(g) * 2 * PI;
    for (int n = 0; n < 6; n++) shoot(g, p, p->other, start + between(g, -0.4f, 0.4f) + 2 * PI * (float)n / 6, false);
    p->other_wait = p->other->cooldown / 60;
}

static bool has_company(const Game *g, const Pet *p, float reach) {
    for (int i = 0; i < g->player_count; i++) if (!g->players[i].down && within(p->at, g->players[i].at, reach)) return true;
    for (int i = 0; i < g->pet_count; i++) {
        const Pet *o = &g->pets[i];
        if (o == p || o->type == CATLING_GUN || o->type == JELLYSHIELD || o->type == WANDERING_BOT) continue;
        if (within(p->at, o->at, reach)) return true;
    }
    return false;
}

/* Lootworm eats trees first, then goes for the closest material. */
static void gather(Game *g, Pet *p) {
    const PetKind *k = facts(g, p);
    Enemy *tree = NULL;
    Drop *loot = NULL;
    float near = 1e9f;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e) || g->pack->kinds[e->kind].is_tree <= 0) continue;
        float far = length(sub(e->at, p->at));
        if (far < near) { near = far; tree = e; }
    }
    for (int i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drops[i];
        if (!d->on || d->pulled || d->type != MATERIAL) continue;
        float far = length(sub(d->at, p->at));
        if (far < 60) {
            d->on = false;
            take_material(g, d->value, luck(g) < k->doubles || luck(g) * 100 < g->me->run->stats[DOUBLE_CHANCE]);
        } else if (!tree && far < near) { near = far; loot = d; }
    }
    if (tree) {
        go(g, p, tree->at, 30);
        if (near < k->sees && p->wait <= 0) {
            hit_enemy(g, tree, (Blow){NULL, -1, fmaxf(1, k->tree_damage), false, false, false, {0, 0}, false, false});
            p->wait = 5 * STEP;
        }
    } else if (loot) go(g, p, loot->at, 4);
    else go(g, p, g->me->at, 110);
}

static void be_goat(Game *g, Pet *p) {
    const PetKind *k = facts(g, p);
    if (!p->down) { stroll(g, p); return; }
    if (within(p->at, closest(g, p->at)->at, k->zone)) p->help += STEP;      /* what you did so far stays when you walk off */
    if (p->help < k->revive) return;
    p->down = false;
    p->help = 0;
    p->health = k->health;
}

static void slow_near(Game *g, const Pet *p) {
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e)) continue;
        bool in = within(e->at, p->at, facts(g, p)->hit);
        if (in && !e->near_bot) slow(e, g->pack->bot_slow);
        e->near_bot = in;
    }
}

void pets_run(Game *g) {
    for (int i = 0; i < g->player_count; i++) g->players[i].moths = 0;
    for (int i = 0; i < g->pet_count; i++) {
        Pet *p = &g->pets[i];
        const PetKind *k = facts(g, p);
        g->me = &g->players[p->who];
        p->wait = cool(p->wait);
        p->other_wait = cool(p->other_wait);
        p->safe = cool(p->safe);
        switch (p->type) {
            case RATZILLA: case BONK_DOG: case BLAZEMANDER: hunt(g, p); break;
            case CATLING_GUN:
                stroll(g, p);
                shoot_nearest(g, p, k->sees, false, p->arms->cooldown / 60 * (has_company(g, p, k->zone) ? k->hurry : 1));
                break;
            case BOT_O_MINE:
                go(g, p, g->me->at, 100);
                shoot_nearest(g, p, k->sees, true, structure_seconds(g, p->arms));
                if (p->other && p->other_wait <= 0) { build(g, DO_MINE, p->other, p->at); p->other_wait = fmaxf(1, p->amount); }
                break;
            case DOC_MOTH: stroll(g, p); EACH_PLAYER(g) g->me->moths += within(p->at, g->me->at, k->zone); break;
            case LOOTWORM: gather(g, p); break;
            case SCAPEGOAT: be_goat(g, p); break;
            case JELLYSHIELD: circle(g, p, i, k->zone, 1); break;
            case WANDERING_BOT: circle(g, p, i, k->zone, 0.35f); slow_near(g, p); break;
            default: break;
        }
        if (g->phase != FIGHTING) break;
    }
    g->me = g->players;
}

/* ---- what enemies do to them --------------------------------------------------------- */

Vec pets_bait(Game *g, Vec from) {
    Vec best = closest(g, from)->at;
    float near = length(sub(best, from));
    for (int i = 0; i < g->pet_count; i++) {
        const Pet *p = &g->pets[i];
        if (p->type != SCAPEGOAT || p->down) continue;
        float far = length(sub(p->at, from));
        if (far < near) { near = far; best = p->at; }
    }
    return best;
}

bool pets_take_hit(Game *g, Vec at, float radius) {
    for (int i = 0; i < g->pet_count; i++) {
        Pet *p = &g->pets[i];
        if (p->type != SCAPEGOAT || p->down || !within(at, middle(p), radius + 30)) continue;
        if (p->safe > 0) return true;
        p->safe = 0.6f;
        p->health -= 1;
        if (p->health <= 0) { p->down = true; p->help = 0; }
        return true;
    }
    return false;
}

bool pets_block(Game *g, Vec at, float radius) {
    for (int i = 0; i < g->pet_count; i++)
        if (g->pets[i].type == JELLYSHIELD && within(at, g->pets[i].at, radius + facts(g, &g->pets[i])->hit)) return true;
    return false;
}
