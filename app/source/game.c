#include "fight.h"

#include <string.h>

#define SHOT_RADIUS 15.0f
/* How much further than their range your weapons notice enemies, attack them and shoot (game wiki) */
#define SEES_EXTRA 200
#define ATTACKS_EXTRA 50
#define SHOT_EXTRA 100
#define WINDUP 0.8f             /* seconds an enemy winds up before attacking */

/* ---- small helpers ---------------------------------------------------- */

static float turn_between(float from, float to) {
    float d = fmodf(to - from, 2 * PI);
    return d > PI ? d - 2 * PI : d < -PI ? d + 2 * PI : d;
}

/* Each point of armor is worth a bit less than the one before it. */
static float after_armor(float damage, float armor) {
    float share = armor >= 0 ? 15 / (15 + armor) : 2 - 15 / (15 - armor);
    return fmaxf(1, roundf(damage * share));
}

/* Giant Belt and Greek Fire: part of the health an enemy still has. Much less
   for bosses, and less and less in endless waves. */
static float share_of_health(const Game *g, const Enemy *e, float percent) {
    return floorf(e->health * percent / (g->pack->kinds[e->kind].is_boss > 0 ? 1000 : 100) / fmaxf(1, g->endless / 5) + 0.001f);
}

/* ---- playing together ----------------------------------------------------

   How two players share a fight follows brotato.unpacked.wiki/topics/coop. */

#define EXTRA_ENEMIES 0.3f      /* for each player after the first */
#define EXTRA_HEALTH 0.3f
#define EXTRA_DAMAGE 0.08f

static float others(const Game *g) { return (float)(g->player_count - 1); }

float team(const Game *g, int stat) {
    float sum = g->players[0].run->stats[stat];
    for (int i = 1; i < g->player_count; i++) sum += g->players[i].run->stats[stat];
    return sum;
}

Player *closest(Game *g, Vec from) {
    Player *best = NULL;
    float near = 0;
    for (int i = 0; i < g->player_count; i++) {
        Vec d = sub(g->players[i].at, from);
        if (g->players[i].down || (best && dot(d, d) >= near)) continue;
        best = &g->players[i];
        near = dot(d, d);
    }
    return best ? best : g->players;
}

static float grown(const Game *g, float base, float per_wave) { return roundf(base + per_wave * (float)(g->me->run->wave - 1)); }

static void popup(Game *g, Vec at, float amount, PopupType type) {
    int pick = 0;
    for (int i = 0; i < MAX_POPUPS; i++) {
        if (!g->popups[i].on) { pick = i; break; }
        if (g->popups[i].age > g->popups[pick].age) pick = i;
    }
    g->popups[pick] = (Popup){true, type, at, 0, (int)amount};
}

void effect(Game *g, Effect which) { noise_effect(g->noises, g->pack, which, luck(g)); }

/* Some items stop all healing but their own, which passes a negative amount. */
void heal(Game *g, int amount) {
    int most = run_max_hp(g->me->run);
    if (g->phase != FIGHTING || g->me->down || g->me->run->stats[NO_HEAL] > 0 || g->me->health >= (float)most) return;
    if (amount > 0 && g->me->run->stats[TORTURE] > 0) return;
    if (amount < 0) amount = -amount;
    if (amount == 0) return;
    float before = g->me->health;
    g->me->health = fminf((float)most, g->me->health + (float)amount);
    g->me->run->feats.healed += (int)(g->me->health - before);
    popup(g, add(g->me->at, (Vec){0, -70}), (float)amount, HEALED);
    powers_fire(g, ON_HEAL, NULL, g->me->at);
}

static const Danger *danger(const Game *g) { return &g->pack->dangers[g->me->run->danger]; }

/* ---- spawning ---------------------------------------------------------- */

int game_enemy_count(const Game *g) {
    int count = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) count += g->enemies[i].on;
    return count;
}

/* Elites and bosses that come early are weaker (game wiki). */
static float early(const Game *g, float up_to_8, float up_to_12) {
    return g->me->run->wave <= 8 ? up_to_8 : g->me->run->wave <= 12 ? up_to_12 : 1;
}

static float next_wait(Game *g, const Attack *a) { return fmaxf(0, a->cooldown + between(g, -a->cooldown_spread, a->cooldown_spread)) / 60; }

/* A full wait comes before the first attack too, some with a bit extra. */
static void first_waits(Game *g, Enemy *e) {
    const Behavior *b = &g->pack->kinds[e->kind].behaviors[e->state];
    for (int a = 0; a < b->attack_count; a++) e->waits[a] = b->attacks[a].first_wait / 60 + next_wait(g, &b->attacks[a]);
}

static Enemy *spawn(Game *g, int kind_index, Vec at, float warning) {
    const Pack *p = g->pack;
    const EnemyKind *kind = &p->kinds[kind_index];
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (e->on) continue;
        memset(e, 0, sizeof *e);
        e->on = true;
        e->kind = kind_index;
        e->id = ++g->next_id;
        e->warning = warning;
        e->health = grown(g, kind->health, kind->health_per_wave) * fmaxf(0.05f, 1 + (danger(g)->health + team(g, ENEMY_HEALTH)) / 100) * (1 + EXTRA_HEALTH * others(g));
        e->health *= 1 + 2.25f * g->endless;
        if (kind->is_boss > 0) e->health *= g->last_wave && danger(g)->two_bosses ? p->two_boss_health : early(g, 0.5f, 0.75f);
        e->max_health = e->health = fmaxf(1, roundf(e->health));
        e->speed = fmaxf(0, kind->speed + between(g, -kind->speed_spread, kind->speed_spread)) * fmaxf(0.1f, 1 + (danger(g)->speed + g->players[0].run->stats[ENEMY_SPEED]) / 100)
                   * (1 + fminf(1.75f, g->endless / 13.33f));
        for (int n = 1; n < g->player_count; n++) e->speed *= fmaxf(0.25f, 1 + g->players[n].run->stats[ENEMY_SPEED] / 100);
        e->walk = luck(g) * 2 * PI;
        e->range = kind->behaviors[0].range + between(g, -1, 1) * kind->behaviors[0].range_spread;
        e->winding = -1;
        e->power = kind->is_boss > 0 ? early(g, 1, 0.75f) : 1;
        e->usual_speed = e->speed;
        e->spin = kind->orbit_count ? (luck(g) < 0.5f ? -1.0f : 1.0f) : 0;
        e->aim = closest(g, at)->at;
        e->pulse = kind->buff_every;
        first_waits(g, e);
        e->at = keep_inside(g, at, fmaxf(24, kind->body));
        return e;
    }
    return NULL;
}

/* Only so many enemies fit. Past that, a random one makes room, without loot. */
static void make_room(Game *g) {
    int limit = run_wave_data(g->me->run, g->me->run->wave)->limit, seen = 0, all = game_enemy_count(g), count = 0;
    bool weak = false;          /* the simplest enemies go first */
    Enemy *pick = NULL;
    if (g->endless > 0) limit = limit * (134 + (int)fminf(10, (float)(g->me->run->wave - g->pack->wave_count))) / 100;
    limit += limit / 8 * (g->player_count - 1);
    for (int i = 0; i < MAX_ENEMIES; i++)           /* bosses and trees don't count */
        count += g->enemies[i].on && !(g->pack->kinds[g->enemies[i].kind].is_boss > 0) && !(g->pack->kinds[g->enemies[i].kind].is_tree > 0);
    if (count < limit && all < MAX_ENEMIES - 4) return;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        const EnemyKind *kind = &g->pack->kinds[e->kind];
        if (!e->on || kind->is_boss > 0 || kind->is_tree > 0 || (weak && kind->leaves_first <= 0)) continue;
        if (!weak && kind->leaves_first > 0) { weak = true; seen = 0; }
        if (luck(g) * (float)++seen < 1) pick = e;
    }
    if (!pick) return;
    pick->on = false;
    g->sent_away++;
}

static Vec spawn_spot(Game *g, const Group *group, Vec middle) {
    const Pack *p = g->pack;
    const float edge = 48 + group->inset;
    Vec at = {0, 0};
    for (int tries = 0; tries < 16; tries++) {
        if (group->at_edge) {
            float way = luck(g);
            switch ((int)(luck(g) * 4)) {
                case 0: at = (Vec){way * g->zone_w, edge}; break;
                case 1: at = (Vec){way * g->zone_w, g->zone_h - edge}; break;
                case 2: at = (Vec){edge, way * g->zone_h}; break;
                default: at = (Vec){g->zone_w - edge, way * g->zone_h}; break;
            }
        } else if (group->area > 0) at = add(middle, times(along(luck(g) * 2 * PI), sqrtf(luck(g)) * group->area));
        else at = (Vec){between(g, edge, g->zone_w - edge), between(g, edge, g->zone_h - edge)};
        at = keep_inside(g, at, 48);
        if (!within(at, closest(g, at)->at, p->safe_distance)) break;
    }
    return at;
}

static void spawn_group(Game *g, const Group *group) {
    const Pack *p = g->pack;
    if (luck(g) >= group->chance) return;
    Vec middle = {between(g, 0, g->zone_w), between(g, 0, g->zone_h)};
    for (int u = 0; u < group->unit_count; u++) {
        const Unit *unit = &group->units[u];
        int count = unit->least + (int)(luck(g) * (float)(unit->most - unit->least + 1));
        bool trees = p->kinds[unit->kind].is_tree > 0;
        if (trees) {                /* each extra tree is one more try, evened out (game wiki) */
            float likely = ((float)(unit->least + unit->most) / 2 + team(g, MORE_TREES)) * unit->chance;
            count = (int)fmaxf(0, likely) + (luck(g) < likely - floorf(likely));
        } else {     /* some items bring more or fewer enemies */
            float crowd = (float)count * (1 + EXTRA_ENEMIES * others(g)) * fmaxf(0, 1 + team(g, CROWD) / 100);
            count = (int)crowd + (luck(g) < crowd - floorf(crowd));
        }
        for (int n = 0; n < count; n++) {
            if (!trees && luck(g) >= unit->chance) continue;
            make_room(g);
            if (!spawn(g, unit->kind, spawn_spot(g, group, middle), p->warning_seconds)) return;
        }
    }
}

static void run_timers(Game *g) {
    for (int i = 0; i < g->timer_count; i++) {
        Timer *t = &g->timers[i];
        if (t->left < 0 || g->time < t->next) continue;
        spawn_group(g, t->group);
        t->left--;
        t->next += fmaxf(0.25f, t->interval);
        t->interval = fmaxf(t->group->interval_least, t->interval - t->group->interval_step);
    }
}

static void add_timers(Game *g, const Wave *wave) {
    for (int i = 0; i < wave->count && g->timer_count < MAX_TIMERS; i++) {
        const Group *group = &g->pack->groups[wave->first + i];
        if (g->me->run->danger < group->least_danger || g->me->run->danger > group->most_danger) continue;
        if (g->me->run->wave < group->first_wave || g->me->run->wave > group->last_wave) continue;
        if (group->calm_only && run_special(g->me->run, g->me->run->wave) >= 0) continue;
        g->timers[g->timer_count++] = (Timer){group, group->start, group->interval, group->repeats > 0 ? group->repeats : 0};
    }
}

/* A group the pack doesn't list. repeats: how often it comes back. */
static void add_made(Game *g, int kind, int least, int most, float start, int repeats) {
    if (g->made_count == (int)(sizeof g->made / sizeof g->made[0]) || g->timer_count == MAX_TIMERS) return;
    Group *group = &g->made[g->made_count++];
    *group = (Group){0};
    group->chance = 1;
    group->area = 250;
    group->interval_least = 1;
    group->unit_count = 1;
    group->units[0] = (Unit){kind, least, most, 1};
    g->timers[g->timer_count++] = (Timer){group, start, between(g, 6, 8), repeats};
}

static int endless_kind(Game *g) {
    int list = danger(g)->fog, count = g->pack->endless_count[list];
    return count ? g->pack->endless[list][(int)(luck(g) * (float)count)] : -1;
}

/* Endless waves add groups of special enemies on top of the usual ones (codex, wiki). */
static void add_endless_groups(Game *g) {
    int groups = g->me->run->wave / 5, more = groups / 5;
    if (groups > 16) groups = 16;
    for (int i = 0; i < groups; i++) {
        int kind = endless_kind(g);
        if (kind >= 0) add_made(g, kind, 1 + more, 2 + 2 * more, 1 + 50 * (float)i / (float)groups, 999);
    }
}

/* Fisherman: every 10 Baits add a group of Lampreys to each wave. */
static void add_bait_groups(Game *g) {
    const Wave *bait = &g->pack->bait_wave;
    int baits = 0, item = g->pack->characters[g->me->run->character].always;
    if (g->me->run->stats[UPGRADED_BAITS] <= 0 || item < 0 || !bait->count) return;
    baits = g->me->run->owned[item];
    if (!baits) return;
    int kind = g->pack->groups[bait->first].units[0].kind;
    for (int i = 0; i < 1 + baits / 10 && i < 6; i++) add_made(g, kind, 1 + baits / 15, 2 + baits / 15, 15 + (float)i, 999);
}

/* ---- things on the ground -------------------------------------------------- */

void drop(Game *g, DropType type, Vec at, int value) {
    int count = 0, free_slot = -1, pick = -1;
    for (int i = 0; i < MAX_DROPS; i++) {
        if (!g->drops[i].on) { if (free_slot < 0) free_slot = i; continue; }
        if (g->drops[i].type != MATERIAL) continue;
        count++;
        if (luck(g) * (float)count < 1) pick = i;
    }
    /* Past 50 materials, new ones make an old one worth more instead. */
    if (type == MATERIAL && count >= (int)g->pack->most_on_ground) { g->drops[pick].value += value; return; }
    for (int i = 0; free_slot < 0 && type != MATERIAL && type != FRUIT && i < MAX_DROPS; i++) if (g->drops[i].type == FRUIT) free_slot = i;
    if (free_slot < 0) return;
    if (type == MATERIAL && g->players[0].run->bag > 0) { g->players[0].run->bag--; value++; }       /* one you missed last wave */
    at = keep_inside(g, add(at, (Vec){between(g, -28, 28), between(g, -28, 28)}), 16);
    int puller = -1;
    if (type == MATERIAL) EACH_PLAYER(g) if (puller < 0 && luck(g) * 100 < g->me->run->stats[MAGNET]) puller = (int)(g->me - g->players);
    g->drops[free_slot] = (Drop){true, puller >= 0, type, at, 0, value, puller};
}

/* Chance that an enemy drops its materials. It falls over the run (game wiki). */
static float pays(const Game *g) {
    const Pack *p = g->pack;
    int wave = g->me->run->wave, special = run_special(g->me->run, wave);
    float chance = (float)wave < p->drops_fall_from ? 1 : fmaxf(p->least_drop_chance, 1 - p->drops_fall * (float)wave);
    return special >= 0 && g->me->run->horde[special] && g->endless <= 0 ? chance * p->horde_drops : chance;
}

static void drop_loot(Game *g, const EnemyKind *kind, Vec at) {
    bool tree = kind->is_tree > 0, sure = kind->always_drops > 0 || kind->is_boss > 0;
    float lucky = fmaxf(0, 1 + team(g, LUCK) / 100), all = (float)g->player_count;
    float plenty = fmaxf(0.5f, 1 + (team(g, GOLD_DROPS) + (tree ? 0 : team(g, ENEMY_GOLD))) / all / 100);
    plenty *= 1 + 0.8f * (all / (1 + EXTRA_ENEMIES * others(g)) - 1);        /* more to share, but not twice as much */
    float materials = !tree && !sure && luck(g) >= pays(g) ? 0 : kind->value * plenty;
    int count = (int)materials + (luck(g) < materials - floorf(materials));
    for (int n = 0; n < count; n++) drop(g, MATERIAL, at, 1);
    if (kind->is_boss > 0 && g->endless <= 0) { drop(g, RED_CRATE, at, 1); return; }
    if (kind->never_drops > 0) return;
    if (!sure && luck(g) >= fminf(1, kind->drop_chance * lucky) / (1 + g->endless)) {
        if (!tree && luck(g) * 100 < team(g, FRUIT_DROPS)) drop(g, FRUIT, at, 1);        /* Luck doesn't help this one (game wiki) */
        return;
    }
    /* Loot aliens always carry a crate, but not in endless waves. */
    if ((kind->crate_chance >= 1 && g->endless <= 0) || luck(g) < kind->crate_chance * lucky / (float)(1 + g->crates_dropped)) {
        g->crates_dropped++;
        drop(g, CRATE, at, 1);
    } else drop(g, FRUIT, at, 1);
}

void take_material(Game *g, int value, bool doubled) {
    int level = g->me->run->level, share[MAX_PLAYERS] = {0};
    g->me->run->feats.fresh[TOTAL_GATHERED]++;
    /* Dealt out one by one, also to who is down. The rest is for who picked it up. */
    for (int left = value * (doubled ? 2 : 1); left > 0; left--) share[g->turn++ % g->player_count]++;
    for (int i = 0; i < g->player_count; i++) if (share[i]) run_gain(g->players[i].run, share[i]);
    effect(g, FX_PICKUP);
    if (luck(g) * 100 < g->me->run->stats[PICKUP_HEAL]) heal(g, 1);
    powers_fire(g, ON_PICKUP, NULL, g->me->at);
    if (g->me->run->level > level) effect(g, FX_LEVEL);
}

static float eaten(const Game *g, DropType type) {
    const Pack *p = g->pack;
    return fmaxf(0, (type == FRUIT ? p->fruit_heal : type == CRATE ? p->crate_heal : p->red_crate_heal) + g->me->run->stats[FRUIT_HEAL]);
}

static void open_later(Game *g, DropType type) {
    if (type == CRATE) g->me->run->crates_waiting++;
    else if (type == RED_CRATE) g->me->run->red_crates_waiting++;
    else return;
    g->me->run->materials += (int)g->me->run->stats[CRATE_GOLD];        /* gives no XP */
}

static void run_drops(Game *g) {
    const Pack *p = g->pack;
    for (int i = 0; i < MAX_DROPS; i++) {
        Drop *d = &g->drops[i];
        if (!d->on) continue;
        /* Fruit and crates only fly to you when you're hurt. Otherwise, walk over them. */
        if (d->pulled && g->players[d->who].down) { d->pulled = false; d->speed = 0; }
        g->me = d->pulled ? &g->players[d->who] : closest(g, d->at);
        bool wanted = d->type == MATERIAL || g->me->health < (float)run_max_hp(g->me->run) || within(d->at, add(g->me->at, p->player_center), p->touch_radius + p->player_body);
        if (wanted && within(d->at, g->me->at, p->attract_radius * fmaxf(0.2f, 1 + g->me->run->stats[PICKUP_RANGE] / 100))) { d->pulled = true; d->who = (int)(g->me - g->players); }
        if (!d->pulled) continue;
        Vec to = sub(add(g->me->at, p->player_center), d->at);
        d->speed = fminf(1400, d->speed + 2400 * STEP);
        float far = length(to), step = d->speed * STEP;
        if (far > p->touch_radius + step) { d->at = add(d->at, times(to, step / far)); continue; }
        d->on = false;
        if (d->type == MATERIAL) { take_material(g, d->value, luck(g) * 100 < g->me->run->stats[DOUBLE_CHANCE]); continue; }
        open_later(g, d->type);
        effect(g, d->type == FRUIT ? FX_EAT : FX_PICKUP);
        /* Crates are consumables too, so they heal like fruit and set off the same items. */
        if (g->me->health >= (float)run_max_hp(g->me->run)) run_eat_when_full(g->me->run);
        powers_fire(g, ON_FRUIT, NULL, g->me->at);
        g->me->run->feats.eaten++;
        if (d->type == FRUIT && g->me->health >= (float)run_max_hp(g->me->run)) g->me->run->feats.fresh[TOTAL_JUICY]++;
        heal(g, (int)eaten(g, d->type));
    }
}

/* ---- the player -------------------------------------------------------------- */

static void run_player(Game *g, Vec stick) {
    const Pack *p = g->pack;
    const float *stats = g->me->run->stats;
    float push = length(stick);
    if (push > 1) stick = times(stick, 1 / push);
    float speed = p->player_speed * fmaxf(0, 1 + stats[SPEED] / 100);
    g->me->at = keep_inside(g, add(g->me->at, times(stick, speed * STEP)), p->player_body);
    if (push > 0.05f) g->me->walk += STEP * 14;
    else g->me->walk = 0;
    g->me->still_time = push > 0.05f ? 0 : g->me->still_time + STEP;
    if (g->me->still_time >= 1) { g->me->still_time -= 1; run_stand_still(g->me->run); }
    if (fabsf(stick.x) > 0.05f) g->me->faces_left = stick.x < 0;
    g->me->safe = cool(g->me->safe);
    g->me->steal_wait = cool(g->me->steal_wait);
    float regen = floorf(stats[REGEN]);
    if (regen > 0 && g->me->health < (float)run_max_hp(g->me->run)) {
        g->me->regen_wait += STEP;
        if (g->me->regen_wait >= 5 / (1 + (regen - 1) / 2.25f)) {
            g->me->regen_wait = 0;
            heal(g, 1 + g->me->moths + (stats[LOW_REGEN] > 0 && g->me->health < (float)run_max_hp(g->me->run) / 2));
        }
    }
}

static void lose_health(Game *g, float damage) {
    g->me->health -= damage;
    popup(g, add(g->me->at, (Vec){0, -70}), damage, PLAYER_HIT);
    if (g->me->health > 0) return;
    g->me->health = g->me->walk = 0;
    g->me->down = true;
    g->me->run->feats.died = true;
    for (int i = 0; i < MAX_HELD; i++) g->me->held[i].swing = -1;
    for (int i = 0; i < g->player_count; i++) if (!g->players[i].down) return;      /* the wave goes on */
    g->phase = DIED;
    g->phase_time = 0;
}

/* Losing health starts the wait for the next regenerated point again, and sets
   off everything that reacts to being hurt. */
static void feel_it(Game *g, float damage) {
    g->me->unhurt = g->me->regen_wait = 0;
    lose_health(g, damage);
    if (g->me->down) return;
    run_earn_now(g->me->run, WHEN_HURT);
    powers_fire(g, ON_HURT, NULL, g->me->at);
}

/* Damage from your own items. It can't be dodged and gives no protection, but a
   shield stops it and items react to it (game wiki). */
void hurt_yourself(Game *g, float damage) {
    if (g->phase != FIGHTING || g->me->down) return;
    if (g->me->shields > 0) g->me->shields--;
    else feel_it(g, damage);
}

/* Endless waves give less time to recover. */
static void protect(Game *g, float seconds) { g->me->safe = seconds / fmaxf(1, g->endless); }

static Enemy *enemy_by_id(Game *g, int id) {
    for (int i = 0; i < MAX_ENEMIES; i++) if (g->enemies[i].on && g->enemies[i].id == id) return &g->enemies[i];
    return NULL;
}

/* from: the id of the enemy that did it. Returns true if the hit reached the player, dodged or not. */
static bool hurt_player(Game *g, float damage, int from) {
    const float *stats = g->me->run->stats;
    if (g->phase != FIGHTING || g->me->down || g->me->safe > 0 || damage <= 0) return false;
    const Pack *p = g->pack;
    if (luck(g) * 100 < fminf(stats[DODGE_CAP], stats[DODGE])) {
        protect(g, p->safe_shortest);
        run_earn_now(g->me->run, WHEN_DODGING);
        powers_fire(g, ON_DODGE, enemy_by_id(g, from), g->me->at);
        return true;
    }
    if (g->me->shields > 0) { g->me->shields--; protect(g, p->safe_shortest); return true; }
    damage = after_armor(damage, stats[ARMOR]);
    /* Bigger hits protect you for longer, within limits. */
    protect(g, clamp(p->safe_longest * damage / (float)run_max_hp(g->me->run) / p->safe_full_share, p->safe_shortest, p->safe_longest));
    effect(g, FX_OUCH);
    feel_it(g, damage);
    return true;
}

bool touches_player(const Game *g, Vec at, float radius) {
    return within(at, add(g->me->at, g->pack->player_hurt.at), radius + g->pack->player_hurt.radius);
}

/* ---- hitting enemies ------------------------------------------------------------ */

static void enemy_shoot(Game *g, const Enemy *e, const Attack *a);

static void kill(Game *g, Enemy *e, const Blow *blow) {
    const EnemyKind *kind = &g->pack->kinds[e->kind];
    e->on = false;
    Feats *feats = &g->me->run->feats;
    if (kind->is_tree > 0) feats->fresh[TOTAL_TREES]++;
    else { g->me->run->kills++; g->wave_kills++; feats->fresh[TOTAL_KILLS]++; }
    if (kind->eats > 0) feats->fresh[TOTAL_GOBBLERS]++;
    if (kind->is_boss > 0) feats->fastest_boss = fminf(feats->fastest_boss, e->age);
    if (blow->fire) feats->burned++;
    drop_loot(g, kind, e->at);
    for (int left = e->eaten * (1 + e->meals), pile = left / 10 + 1; left > 0; left -= pile)
        drop(g, MATERIAL, e->at, pile < left ? pile : left);
    if (kind->leaves_kind >= 0)
        for (int n = 0; n < (int)(kind->leaves_count > 0 ? kind->leaves_count : g->pack->spawner_count); n++)
            spawn(g, (int)kind->leaves_kind, add(e->at, times(along(luck(g) * 2 * PI), 40)), 0);
    for (int b = 0; b < MAX_BOSSES; b++) if (g->bosses[b] >= 0 && e == &g->enemies[g->bosses[b]]) g->bosses[b] = -1;
    for (int i = 0; kind->shots_vanish > 0 && i < MAX_SHOTS; i++) if (g->shots[i].owner == e->id) g->shots[i].on = false;
    powers_kill(g, e, blow);
}

static bool is_elemental(const Weapon *w) {
    for (int i = 0; w && i < w->scaling_count; i++) if (w->scaling[i].stat == ELEMENTAL && w->scaling[i].amount > 0) return true;
    return false;
}

void hit_enemy(Game *g, Enemy *e, Blow blow) {
    const Pack *p = g->pack;
    const float *stats = g->me->run->stats;
    const EnemyKind *kind = &p->kinds[e->kind];
    bool boss = kind->is_boss > 0, tree = kind->is_tree > 0;
    g->no_push = false;
    g->lit = 0;
    float damage = blow.damage * powers_strike(g, e, &blow);
    if (!e->on) return;                 /* a power already finished it */
    if (boss && stats[BOSS_DAMAGE] > 0) damage = floorf(damage * (1 + stats[BOSS_DAMAGE] / 100) + 0.001f);
    if (tree && stats[WEAK_TREES] > 0) damage = fmaxf(damage, e->health);
    if (e->weak_left > 0) damage *= 1 + stats[CHILLED_DAMAGE] / 100;
    if (stats[CHILLED_DAMAGE] > 0 && !e->was_weak && (blow.fire || is_elemental(blow.weapon))) {
        e->was_weak = true;
        e->weak_left = stats[CHILLED_SECONDS];
    }
    damage = blow.fire ? roundf(damage) : after_armor(damage, kind->armor);
    if (blow.crit) damage += share_of_health(g, e, stats[GIANT_CRITS]);
    if (blow.fire || g->lit == e->id) damage += share_of_health(g, e, stats[BURN_SHARE]);
    damage = fminf(damage, 99999);
    e->health -= damage;
    e->flash = 0.12f;
    e->hurried = 0;
    /* Always away from you, whichever way the hit came from. Not by hits that
       explode, or shots that already bounced (game wiki). */
    if (blow.weapon && !blow.fire && !g->no_push && (blow.dir.x != 0 || blow.dir.y != 0)) {
        Vec away = sub(e->at, g->me->at);
        blow.dir = times(away, 1 / fmaxf(1, length(away)));
        float push = fmaxf(0, blow.weapon->knockback + stats[KNOCKBACK]);
        push *= p->knockback_push * (1 - clamp(kind->knockback_resistance - blow.weapon->knock_through, 0, 1));
        if (push > 0) e->push = times(blow.dir, push);      /* a new push takes the place of the last (game wiki) */
    }
    if (blow.slot >= 0) {
        e->chill = fmaxf(e->chill, fminf(20, e->chill + stats[CHILL]));
    }
    popup(g, add(e->at, (Vec){between(g, -14, 14), -80}), damage, blow.crit ? CRIT_HIT : NORMAL_HIT);
    effect(g, blow.crit ? FX_CRIT : FX_HIT);
    if ((blow.direct || blow.pet) && g->me->steal_wait <= 0 && luck(g) < stats[LIFESTEAL] / 100 + run_weapon_lifesteal(g->me->run, blow.weapon)) {
        heal(g, g->me->moths ? 2 : 1);
        g->me->steal_wait = 0.1f;
    }
    if (blow.weapon && !blow.weapon->melee && kind->shoot_when_hit > 0 && luck(g) < kind->shoot_when_hit && kind->behaviors[0].attack_count)
        enemy_shoot(g, e, &kind->behaviors[0].attacks[0]);
    if (e->health <= 0) kill(g, e, &blow);
}

static bool listed(const int *ids, int count, int id) {
    for (int i = 0; i < count; i++) if (ids[i] == id) return true;
    return false;
}

/* The nearest enemy, saving trees for when nothing else is in reach. */
Enemy *nearest(Game *g, Vec from, float reach, const int *skip, int skip_count) {
    Enemy *best = NULL;
    float best_far = reach * reach;
    bool best_tree = true;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e) || listed(skip, skip_count, e->id)) continue;
        Vec d = sub(hurt_spot(g->pack, e), from);
        bool tree = g->pack->kinds[e->kind].is_tree > 0;
        float far = dot(d, d);
        if (far > reach * reach || (tree && !best_tree)) continue;
        if (far <= best_far || (best_tree && !tree)) { best = e; best_far = far; best_tree = tree; }
    }
    return best;
}

static void weaken(Bullet *b, float loss) { b->damage = fmaxf(1, floorf(b->damage * (1 - clamp(loss, 0, 1)) + 0.001f)); }

/* What the weapons you hold aim at: whatever is nearest, trees too, measured to
   the edge of its body (game wiki). */
Enemy *nearest_edge(Game *g, Vec from, float least, float reach, float *far) {
    Enemy *best = NULL;
    *far = reach;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e)) continue;
        float radius = g->pack->kinds[e->kind].hurt.radius;
        Vec spot = hurt_spot(g->pack, e);
        if (!within(spot, from, *far + radius)) continue;
        float edge = length(sub(spot, from)) - radius;
        if (edge < least) continue;
        *far = edge;
        best = e;
    }
    return best;
}

/* A bounced shot goes for any simple enemy but the one it just hit (game wiki). */
static Enemy *bounce_target(Game *g, const Enemy *from) {
    Enemy *pick = NULL;
    int seen = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        const EnemyKind *kind = &g->pack->kinds[e->kind];
        if (!targetable(e) || e == from || kind->is_tree > 0 || kind->is_boss > 0) continue;
        if (luck(g) * (float)++seen < 1) pick = e;
    }
    return pick;
}

/* Bullets move far in one step, so check the whole line they travelled. */
static void run_bullets(Game *g) {
    const Pack *p = g->pack;
    for (int i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullets[i];
        if (!b->on) continue;
        g->me = &g->players[b->who];
        float travel = fminf(b->left, b->speed * STEP);
        float thick = b->weapon->hit_radius > 0 ? b->weapon->hit_radius : b->weapon->beam > 0 ? b->weapon->beam : p->bullet_radius;
        if (b->weapon->beam > 0) travel = b->left;          /* beams reach all the way at once */
        while (b->on) {
            Enemy *first = NULL;
            float near = travel;
            for (int n = 0; n < MAX_ENEMIES; n++) {
                Enemy *e = &g->enemies[n];
                if (!targetable(e) || listed(b->hits, b->hit_count, e->id)) continue;
                Vec to = sub(hurt_spot(p, e), b->at);
                float way = clamp(dot(to, b->dir), 0, travel);
                if (way <= near && within(to, times(b->dir, way), p->kinds[e->kind].hurt.radius + thick)) {
                    near = way;
                    first = e;
                }
            }
            if (!first) break;
            b->hits[b->hit_count++] = first->id;
            hit_enemy(g, first, (Blow){b->weapon, b->slot, b->damage, b->crit, b->slot >= 0, b->structure, b->bounced ? (Vec){0, 0} : b->dir, false, b->pet});
            if (b->slows) powers_slow_around(g, first->at, b->weapon);
            float losses = g->me->run->stats[PIERCING_DAMAGE] / 100;
            if (b->hit_count == MAX_PIERCED) b->on = false;
            else if (b->bounce > 0) {
                b->bounce--;
                b->bounced = true;
                b->at = add(b->at, times(b->dir, near));
                b->hits[0] = first->id;             /* it may come back to others */
                b->hit_count = 1;
                Enemy *next = bounce_target(g, first);
                Vec to = next ? sub(hurt_spot(p, next), b->at) : along(luck(g) * 2 * PI);
                b->dir = times(to, 1 / fmaxf(0.01f, length(to)));
                b->left = 10000;
                weaken(b, b->weapon->bounce_loss - g->me->run->stats[BOUNCE_DAMAGE] / 100);
                travel = 0;
                break;
            } else if (b->pierce-- > 0) weaken(b, b->weapon->piercing_loss - losses);
            else b->on = false;
        }
        if (!b->on) continue;
        b->at = add(b->at, times(b->dir, travel));
        b->left -= travel;
        if (b->left <= 0 || b->at.x < 0 || b->at.y < 0 || b->at.x > g->zone_w || b->at.y > g->zone_h) b->on = false;
    }
}

/* ---- your weapons ------------------------------------------------------------------ */

Vec game_weapon_spot(const Game *g, const Player *who, int slot) {
    int count = who->run->weapon_count;
    Vec hold = {0, 0}, offset = g->pack->weapons[who->run->weapons[slot]].offset;
    if (count <= BASE_SLOTS) hold = g->pack->holds[count - 1][slot];
    else {                      /* more hands than usual: in a circle, or two */
        int outer = count > 12 ? count / 2 : 0, inner = count - outer;
        bool out = slot >= inner;
        float way = 2 * PI * ((float)(out ? slot - inner : slot) + (out ? 0.5f : 0)) / (float)(out ? outer : inner);
        hold = add(g->pack->player_center, times(along(way), out ? 92 : 56));
    }
    if (count == 1 && who->faces_left) offset.x = -offset.x;
    return add(who->at, add(hold, offset));
}

/* Where a melee weapon is during an attack. It first draws back, and then a
   thrust goes straight out to its full range, while a sweep starts turned almost
   all the way round on one side, passes in front of you at three quarters of its
   range and ends on the other side. Then it returns. Worked out from the reach
   the game wiki gives for each weapon. */
SwingPose game_swing(const Game *g, const Player *who, int slot) {
    const Held *h = &who->held[slot];
    const Weapon *w = &g->pack->weapons[who->run->weapons[slot]];
    SwingPose pose = {{0, 0}, 0, false};
    if (h->swing < 0) return pose;
    float t = h->swing - h->times.windup, back = -w->recoil, side = h->distance * g->pack->sweep_width, round = 0.9f * PI;
    if (t < 0) {
        float part = h->swing / fmaxf(STEP, h->times.windup);
        pose.at = (Vec){back * part, h->sweeping ? -side * part : 0};
        pose.turn = h->sweeping ? -round * part : 0;
    } else if (t < h->times.out) {
        float part = t / h->times.out;
        pose.hurts = true;
        if (h->sweeping) {
            float way = part * 2 - 1;       /* -1 on one side, 0 in front, 1 on the other */
            pose.at = (Vec){back + (h->distance * 0.75f - back) * (1 - fabsf(way)), side * way};
            pose.turn = round * way;
        } else pose.at.x = back + (h->distance - back) * (1 - powf(2, -10 * part));
    } else {
        float part = fmaxf(0, 1 - (t - h->times.out) / fmaxf(STEP, h->times.back));
        pose.at = (Vec){(h->sweeping ? back : h->distance) * part, h->sweeping ? side * part : 0};
        pose.turn = h->sweeping ? round * part : 0;
        pose.hurts = w->hits_twice > 0;
    }
    float flip = cosf(h->angle) < 0 ? -1 : 1;       /* mirrored when aiming left */
    pose.at.y *= flip;
    pose.turn *= flip;
    return pose;
}

/* Damage of a weapon in your hands, with what it gains while you stay unhurt. */
static float held_damage(const Game *g, const Weapon *w) {
    float damage = (float)run_weapon_damage(g->me->run, w);
    if (w->unhurt_every > 0) damage += floorf(g->me->unhurt / w->unhurt_every) * w->unhurt_damage * fmaxf(0, 1 + g->me->run->stats[DAMAGE] / 100);
    return damage;
}

static void strike(Game *g, int slot) {
    const Pack *p = g->pack;
    Held *h = &g->me->held[slot];
    const Weapon *w = &p->weapons[g->me->run->weapons[slot]];
    SwingPose pose = game_swing(g, g->me, slot);
    if (!pose.hurts) return;
    /* The hit area is a box that turns with the picture. */
    float box[4] = {-24, fmaxf(24, w->muzzle.x - w->art.x), -p->melee_width / 2, p->melee_width / 2};
    if (w->area[1] > w->area[0]) memcpy(box, w->area, sizeof box);
    float flip = cosf(h->angle) < 0 ? -1 : 1;
    Vec aim = along(h->angle), dir = along(h->angle + pose.turn);
    float ahead = pose.at.x + w->art.x, aside = pose.at.y + w->art.y * flip;
    Vec from = add(game_weapon_spot(g, g->me, slot), (Vec){aim.x * ahead - aim.y * aside, aim.y * ahead + aim.x * aside});
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!targetable(e) || h->hit_count == (int)(sizeof h->hits / sizeof h->hits[0]) || listed(h->hits, h->hit_count, e->id)) continue;
        Vec to = sub(hurt_spot(p, e), from);
        Vec spot = {dot(to, dir), (to.y * dir.x - to.x * dir.y) * flip};
        if (!within(spot, (Vec){clamp(spot.x, box[0], box[1]), clamp(spot.y, box[2], box[3])}, p->kinds[e->kind].hurt.radius)) continue;
        h->hits[h->hit_count++] = e->id;
        bool crit = luck(g) < run_weapon_crit(g->me->run, w);
        hit_enemy(g, e, (Blow){w, slot, held_damage(g, w) * (crit ? w->crit_damage : 1), crit, true, false, along(h->angle), false, false});
    }
}

Bullet *add_bullet(Game *g, const Weapon *w, Vec at, float angle, float damage, bool crit) {
    for (int i = 0; i < MAX_BULLETS; i++) {
        Bullet *b = &g->bullets[i];
        if (b->on) continue;
        memset(b, 0, sizeof *b);
        b->on = true;
        b->weapon = w;
        b->slot = -1;
        b->who = (int)(g->me - g->players);
        b->at = at;
        b->dir = along(angle);
        b->left = fminf(w->max_range, 1500) + SHOT_EXTRA;
        b->crit = crit;
        b->damage = damage;
        b->speed = w->bullet_speed;
        b->pierce = (int)w->piercing;
        b->bounce = (int)w->bounce;
        return b;
    }
    return NULL;
}

static void fire(Game *g, int slot, const Weapon *w, Vec pivot, float angle) {
    const Held *h = &g->me->held[slot];
    const float *stats = g->me->run->stats;
    float flip = cosf(h->angle) < 0 ? -1 : 1;
    Vec dir = along(angle), across = {-dir.y * flip, dir.x * flip};
    Vec muzzle = add(pivot, add(times(dir, w->muzzle.x), times(across, w->muzzle.y)));
    int shots = run_weapon_shots(g->me->run, w);
    float fan = w->shot_spread + 0.1f * fmaxf(0, (float)(shots - (int)w->shots));
    if (w->beam > 0)
        for (int i = 0; i < 8; i++) {
            if (g->beams[i].on) continue;
            g->beams[i] = (Beam){true, w->bullet, muzzle, add(muzzle, times(dir, run_weapon_range(g->me->run, w))), w->beam * 2, 0,
                                 w->beam_time > 0 ? w->beam_time : 0.3f};
            break;
        }
    for (int n = 0; n < shots; n++) {
        bool crit = luck(g) < run_weapon_crit(g->me->run, w);
        float way = angle + between(g, -fan, fan);
        Bullet *b = add_bullet(g, w, muzzle, way, held_damage(g, w) * (crit ? w->crit_damage : 1), crit);
        if (!b) return;
        b->slot = slot;
        b->left = run_weapon_range(g->me->run, w) + (w->beam > 0 ? 0 : SHOT_EXTRA);
        if (w->faster_with_range > 0) b->speed = clamp(floorf(b->speed * (1 + stats[RANGE] / 300)), 50, 6000);
        b->pierce += (int)(stats[PIERCING] + (crit ? w->pierce_on_crit : 0));
        if (w->never_bounces <= 0) b->bounce += (int)(stats[BOUNCE] + (crit ? w->bounce_on_crit : 0));
    }
}

/* Pauses differ a bit each time, more so with more weapons (game wiki). */
static float some_pause(Game *g, float seconds) {
    float ticks = seconds * 60, most = fminf(6, (float)g->me->run->weapon_count) * fminf(5, ticks / 5);
    return fmaxf(1, roundf(ticks + between(g, -most, most))) / 60;
}

static void run_weapons(Game *g) {
    const Pack *p = g->pack;
    bool stuck = g->me->walk > 0 && g->me->run->stats[SHOOTS_MOVING] <= 0;      /* some characters must stand still to attack */
    for (int i = 0; i < g->me->run->weapon_count; i++) {
        Held *h = &g->me->held[i];
        const Weapon *w = &p->weapons[g->me->run->weapons[i]];
        h->kick = cool(h->kick);
        if (h->swing >= 0) {
            strike(g, i);
            h->swing += STEP;
            if (h->swing >= h->times.windup + h->times.out + h->times.back) {
                h->swing = -1;
                h->wait = some_pause(g, run_weapon_cooldown(g->me->run, w));
            }
            continue;
        }
        h->wait = cool(h->wait);
        Vec pivot = game_weapon_spot(g, g->me, i);
        float reach = run_weapon_range(g->me->run, w), far;
        Enemy *target = nearest_edge(g, pivot, w->min_range, reach + SEES_EXTRA, &far);
        float want = g->me->faces_left ? PI : 0;
        if (target) { Vec d = sub(hurt_spot(p, target), pivot); want = atan2f(d.y, d.x); }
        float turn = turn_between(h->angle, want), most = p->turn_speed * PI / 180 * STEP;
        h->angle += clamp(turn, -most, most);
        if (!target || far > reach + ATTACKS_EXTRA || stuck || h->wait > 0 || fabsf(turn) > most + 0.02f) continue;
        if (w->sound_count) noise_add(g->noises, w->sounds[luck(g) < 0.5f ? 0 : w->sound_count - 1], w->loudness);
        float stray = fmaxf(0, 1 - w->accuracy - g->me->run->stats[ACCURACY] / 100) * p->worst_spread * PI / 180;
        float angle = h->angle + between(g, -stray, stray);
        if (w->melee) {
            h->swing = 0;
            h->angle = angle;
            h->sweeping = w->alternates > 0 ? !h->sweeping : w->sweeps;
            /* A sweep only goes as far as its target, but at least 250. */
            h->distance = h->sweeping ? fminf(reach, fmaxf(250, length(sub(hurt_spot(p, target), pivot)))) : reach;
            h->times = run_swing(g->me->run, w, h->distance);
            h->hit_count = 0;
        } else {
            fire(g, i, w, pivot, angle);
            float pause = run_weapon_cooldown(g->me->run, w), busy = run_weapon_seconds(g->me->run, w) - pause;
            h->kick = w->recoil_time;
            h->reloading = w->reload_every > 0 && ++h->shots_fired >= (int)w->reload_every;
            if (h->reloading) {
                h->shots_fired = 0;
                h->wait = run_reload_seconds(g->me->run, w);
            } else h->wait = busy + some_pause(g, pause);
        }
    }
}

/* ---- enemies ------------------------------------------------------------------------- */

static float strength(const Game *g, const Enemy *e) {
    return e->power * (1 + g->endless) * fmaxf(0, 1 + (danger(g)->damage + team(g, ENEMY_DAMAGE)) / 100) * (1 + EXTRA_DAMAGE * others(g));
}

static void enemy_shoot(Game *g, const Enemy *e, const Attack *a) {
    const Pack *p = g->pack;
    const EnemyKind *kind = &p->kinds[e->kind];
    Vec from = add(e->at, kind->center), player = add(e->aim, p->player_center);
    Vec middle = a->on_target > 0 ? e->aim : from;
    int count = (int)clamp(a->count, 1, 60);
    bool in_place = a->speed <= 0;
    float start = luck(g) * 2 * PI;
    for (int n = 0, slot = 0; n < count; n++) {
        while (slot < MAX_SHOTS && g->shots[slot].on) slot++;
        if (slot == MAX_SHOTS) return;
        float way = start + 2 * PI * (float)n / (float)count, share = count > 1 ? 2 * (float)n / (float)(count - 1) - 1 : 0;
        Vec at = middle;
        if (a->from_spots > 0) at = add(middle, times(along(n % 2 ? a->spot_b : a->spot_a), a->area));
        else if (a->in_ring > 0) at = add(middle, times(along(way), a->area / 2));
        else if (a->area > 0 && !(a->one_direct > 0 && n == 0))
            at = add(middle, (Vec){between(g, -0.5f, 0.5f) * a->area, between(g, -0.5f, 0.5f) * a->area});
        /* Most head from where they appear to whoever it hunts, or to the middle of their circle. */
        Vec to = sub(a->on_target > 0 ? middle : player, a->from_unit > 0 ? from : at);
        float angle = a->outward > 0 ? way : a->any_direction > 0 || dot(to, to) < 1 ? luck(g) * 2 * PI :
                      a->along_move > 0 && e->charge_left > 0 ? atan2f(e->charge.y, e->charge.x) : atan2f(to.y, to.x);
        angle += a->even > 0 ? a->spread * share : between(g, -a->spread, a->spread);
        float damage = roundf(grown(g, a->damage, a->damage_per_wave) * strength(g, e));
        Shot *s = &g->shots[slot];
        *s = (Shot){true, a->turns_art > 0 || !in_place, a->sprite, e->id, 
                    add(at, times(along(angle), a->ahead)), times(along(angle), a->speed), damage, 0, 0, angle, a->is_long,
                    a->hit_radius > 0 ? a->hit_radius : SHOT_RADIUS, false, {0, 0}, {0, 0}, 0};
        s->delay = a->hurts_after;
        s->left = a->hurts_for > 0 ? a->hurts_for : in_place ? 0.5f : 4;
    }
}

/* Slashes are lines, so test the point on them closest to the player. */
static bool shot_touches(const Game *g, const Shot *s) {
    if (s->is_long <= 0) return touches_player(g, s->at, s->radius);
    Vec way = along(s->angle), to = sub(add(g->me->at, g->pack->player_hurt.at), s->at);
    return touches_player(g, add(s->at, times(way, clamp(dot(to, way), -s->is_long, s->is_long))), 14);       /* the hit area in the scene is about this thick midway */
}

static bool shot_hits(Game *g, const Shot *s) {
    bool hit = false;
    EACH_PLAYER(g) {
        float before = g->me->health;
        if (hit || !shot_touches(g, s) || !hurt_player(g, s->damage, s->owner)) continue;
        g->me->run->feats.shot += g->me->health < before;
        hit = true;
    }
    return hit;
}

static void run_shots(Game *g) {
    for (int i = 0; i < MAX_SHOTS; i++) {
        Shot *s = &g->shots[i];
        if (!s->on) continue;
        s->at = add(s->at, times(s->speed, STEP));         /* some move while they can't hurt yet */
        if (s->delay > 0) { s->delay -= STEP; continue; }
        s->left -= STEP;
        if (s->hail) {
            s->age += STEP;
            s->at = add(s->at, times((Vec){s->sway.x * cosf(s->age * s->sway_speed.x), s->sway.y * cosf(s->age * s->sway_speed.y)}, STEP));
            if (s->left <= 0 || (shot_hits(g, s)) || pets_block(g, s->at, s->radius)) s->on = false;
            continue;
        }
        if (s->left <= 0 || s->at.x < 0 || s->at.y < 0 || s->at.x > g->zone_w || s->at.y > g->zone_h) s->on = false;
        else if (shot_hits(g, s)) s->on = false;
        else if (g->pet_count && (pets_take_hit(g, s->at, s->radius) || (s->is_long <= 0 && pets_block(g, s->at, s->radius)))) s->on = false;
    }
}

/* Nightmare: rows of shots that start past the edge and cross the whole map. */
static void run_hail(Game *g) {
    const Hail *h = g->hail;
    if (!h) return;
    float wave = (float)g->me->run->wave, share = (1 + (danger(g)->damage + team(g, ENEMY_DAMAGE)) / 100) * (1 + EXTRA_DAMAGE * others(g));
    for (int i = 0; i < h->row_count; i++) {
        const HailRow *r = &h->rows[i];
        g->hail_wait[i] -= STEP;
        if (g->hail_wait[i] > 0) continue;
        g->hail_wait[i] += fmaxf(0.4f, h->every - (wave - 1) / 20) * fmaxf(0.1f, r->slower);
        float speed = (h->speed + 2 * (wave - 1)) * fmaxf(0.1f, r->quicker), size = r->along == 2 ? g->zone_h : g->zone_w;
        Vec from = {g->zone_w * (float)((r->corner - 1) % 3) / 2, g->zone_h * (float)((r->corner - 1) / 3) / 2}, way = times(r->dir, speed);
        float gap = fabsf(r->along == 2 ? r->apart.y : r->apart.x);
        bool back = r->along == 2 ? from.y > 0 : from.x > 0;
        from = add(add(from, r->at), (Vec){between(g, 0, r->stray.x), between(g, 0, r->stray.y)});
        for (int n = 0, slot = 0; n < 40 && (n == 0 || (r->along && gap > 40 && (float)n * gap <= size)); n++) {
            while (slot < MAX_SHOTS && g->shots[slot].on) slot++;
            if (slot == MAX_SHOTS) return;
            float off = (float)n * gap * (back ? -1.0f : 1.0f), late = (float)n * r->later;
            Vec at = add(from, r->along == 2 ? (Vec){0, off} : (Vec){off, 0});
            g->shots[slot] = (Shot){true, true, g->pack->spr_hail, 0, sub(at, times(way, late)), way, (roundf(wave * share / 2) + wave - 1) * (1 + g->endless),
                                    late + ((r->dir.y != 0 ? g->zone_h : g->zone_w) + 200) / speed, 0, atan2f(r->dir.y, r->dir.x), 0, 17, true, r->sway, r->sway_speed, 0};
        }
    }
}

/* Which way an enemy wants to walk. The result has a length of 0 or 1. */
static Vec wanted_step(Game *g, Enemy *e, const Behavior *b) {
    Vec to = sub(e->aim, e->at);
    float far = length(to);
    switch (b->move) {
        case STILL: return (Vec){0, 0};
        case CHASE: return far > 4 ? times(to, 1 / far) : (Vec){0, 0};
        case DISTANCE:
            if (fabsf(far - e->range) < 30 || far < 1) return (Vec){0, 0};
            return times(to, (far > e->range ? 1 : -1) / far);
        case EAT: {
            float best = 1e9f;
            for (int i = 0; i < MAX_DROPS; i++) {
                const Drop *d = &g->drops[i];
                float room = length(sub(d->at, e->at));
                if (d->on && !d->pulled && d->type == MATERIAL && room < best) { best = room; e->goal = d->at; }
            }
            if (best >= 1e9f && (e->goal.x <= 0 || within(e->at, e->goal, 24))) e->goal = (Vec){luck(g) * g->zone_w, luck(g) * g->zone_h};
            to = sub(e->goal, e->at);
            break;
        }
        case WANDER:
        case CIRCLE:
            e->goal_wait = cool(e->goal_wait);
            if (e->goal_wait <= 0 || within(e->at, e->goal, 24)) {
                float near = b->range + between(g, -b->range_spread, b->range_spread);
                e->goal = b->move == WANDER ? (Vec){luck(g) * g->zone_w, luck(g) * g->zone_h}
                                            : add(e->aim, (Vec){between(g, -near, near), between(g, -near, near)});
                e->goal = keep_inside(g, e->goal, 60);
                e->goal_wait = 5;           /* only counts when something is in its way */
            }
            to = sub(e->goal, e->at);
            break;
        case TRAIL:
            if (b->stays_within && far <= e->range) return (Vec){0, 0};
            if (e->goal_wait <= 0) { e->goal = times(along(luck(g) * 2 * PI), e->range); e->goal_wait = 1; }
            to = sub(keep_inside(g, add(e->aim, e->goal), 60), e->at);
            break;
    }
    far = length(to);
    return far > 8 ? times(to, 1 / far) : (Vec){0, 0};
}

static void release(Game *g, Enemy *e, const Behavior *b, const Attack *a) {
    if (a->type == CHARGE) {            /* on top of its own speed */
        e->charge = times(e->charge, a->charge_speed + e->speed);
        e->charge_left = a->charge_time;
        for (int i = 0; i < b->attack_count; i++) if (b->attacks[i].mid_charge > 0) e->waits[i] = 0;
    } else if (a->type == SHOOT) enemy_shoot(g, e, a);
    else {
        bool hatches = g->pack->kinds[e->kind].hatches > 0;
        float count = hatches ? a->count : a->count * fmaxf(0, 1 + team(g, CROWD) / 100);
        count = floorf(count) + (luck(g) < count - floorf(count));
        for (int n = 0; n < (int)count; n++) {
            make_room(g);
            float near = a->area > 0 ? a->area / 2 : 7;
            spawn(g, (int)a->spawns, add(e->at, (Vec){between(g, -near, near), between(g, -near, near)}), a->area > 0 ? g->pack->warning_seconds : 0);
        }
        for (int i = 0; i < b->attack_count; i++) if (b->attacks[i].with_spawn > 0) enemy_shoot(g, e, &b->attacks[i]);
        if (hatches) e->on = false;
    }
}

/* How long the enemy's own attack animation takes before it lets go. */
static float windup_time(const Attack *a) { return (a->windup > 0 ? a->windup : WINDUP) / a->hurry; }

/* Counts down, winds up and starts attacks. */
static void run_attacks(Game *g, Enemy *e, const Behavior *b) {
    float far = length(sub(e->aim, e->at));
    bool charging = e->charge_left > 0;
    if (e->winding >= 0) {
        const Attack *a = &b->attacks[e->winding];
        e->windup -= STEP;
        if (e->windup > 0) return;
        e->waits[e->winding] = next_wait(g, a) + a->rest / a->hurry;       /* its pose ends a bit later */
        e->winding = -1;
        release(g, e, b, a);
        return;
    }
    for (int i = 0; i < b->attack_count; i++) {
        const Attack *a = &b->attacks[i];
        if (g->pack->kinds[e->kind].shoot_when_hit > 0 || a->with_spawn > 0) continue;      /* some only shoot when hit */
        if (charging != (a->mid_charge > 0)) continue;      /* the wait for the next charge starts when this one ends */
        e->waits[i] = cool(e->waits[i]);
        if (e->waits[i] > 0 || far < a->near || far > a->far) continue;
        if (charging) {                 /* no wind-up: it goes along with the charge */
            enemy_shoot(g, e, a);
            e->waits[i] = fmaxf(0.25f, next_wait(g, a));
            continue;
        }
        e->winding = i;
        e->windup = windup_time(a);
        Vec to = sub(e->aim, e->at);
        if (a->type == CHARGE) e->charge = times(to, 1 / fmaxf(1, length(to)));     /* the way is set before it goes */
        return;
    }
}

/* Bosses and elites change how they fight as they lose health or time passes.
   That's looked at once a second, and never goes back (game wiki). */
static void change_state(Game *g, Enemy *e, const EnemyKind *kind) {
    if (floorf(e->age) <= floorf(e->age - STEP)) return;
    int next = e->state;
    for (int i = e->state + 1; i < kind->behavior_count; i++)
        if (e->health <= e->max_health * kind->behaviors[i].below_health || e->age >= kind->behaviors[i].after_seconds) next = i;
    if (next == e->state) return;
    const Behavior *b = &kind->behaviors[next];
    e->state = next;
    e->winding = -1;
    e->charge_left = 0;
    e->goal_wait = 0;
    e->speed = e->usual_speed * (1 + b->faster / 100);
    e->range = b->range + between(g, -1, 1) * b->range_spread;
    first_waits(g, e);
}

static void run_specials(Game *g, Enemy *e, const EnemyKind *kind) {
    const Pack *p = g->pack;
    if (kind->heal > 0) {               /* heals others once, each time they come into its circle */
        uint32_t bit = 1u << ((e - g->enemies) % 32);
        for (int i = 0; i < MAX_ENEMIES; i++) {
            Enemy *o = &g->enemies[i];
            if (!targetable(o) || o == e || p->kinds[o->kind].is_tree > 0) continue;
            bool in = within(o->at, e->at, kind->aura);
            if (in && !(o->near_healers & bit)) o->health = fminf(o->max_health, o->health + grown(g, kind->heal, kind->heal_per_wave));
            o->near_healers = in ? o->near_healers | bit : o->near_healers & ~bit;
        }
    }
    if (kind->buff_every > 0) {
        e->pulse += STEP;
        if (e->pulse < kind->buff_every) return;
        e->pulse = 0;
        for (int n = 0; n < (int)kind->buff_count; n++) {
            Enemy *pick = NULL;
            float best = kind->aura;
            for (int i = 0; i < MAX_ENEMIES; i++) {
                Enemy *o = &g->enemies[i];
                const EnemyKind *other = &p->kinds[o->kind];
                if (!targetable(o) || o->buffed || other->buff_every > 0 || other->never_buffed > 0 || other->is_tree > 0 || other->is_boss > 0) continue;
                float far = length(sub(o->at, e->at));
                if (far <= best) { best = far; pick = o; }
            }
            if (!pick) return;
            pick->buffed = true;
            pick->power = 1 + kind->buff_damage / 100;
            pick->max_health *= 1 + kind->buff_health / 100;
            pick->health *= 1 + kind->buff_health / 100;
            pick->speed *= 1 + kind->buff_speed / 100;
        }
    }
    if (kind->eats > 0) {
        for (int i = 0; i < MAX_DROPS; i++) {
            Drop *d = &g->drops[i];
            if (!d->on || d->type != MATERIAL || !within(d->at, e->at, 34)) continue;
            d->on = false;
            e->eaten += d->value;
        }
        if (e->meals < 2 && e->eaten >= (int)kind->eats * (e->meals + 1)) {
            float more = grown(g, kind->health, kind->health_per_wave) * (1 + danger(g)->health / 100) * (1 + EXTRA_HEALTH * others(g)) * kind->eats_health;
            e->meals++;
            e->max_health += more;
            e->health += more;
            e->speed = fmaxf(50, e->speed - kind->eats_slower);
        }
    }
    if (kind->hurry_every > 0) {
        e->hurry_wait += STEP;
        if (e->hurry_wait >= kind->hurry_every) {
            e->hurry_wait = 0;
            if (e->hurried < (int)kind->hurry_most) e->hurried++;
        }
    }
}

/* One line of shots that turns around a boss, and grows out at first. */
Vec game_orbit_spot(const Game *g, const Enemy *e, int index) {
    const EnemyKind *kind = &g->pack->kinds[e->kind];
    return add(add(e->at, kind->hit.at), times(along(e->spin), fminf(kind->orbit[index], e->age * 100)));
}

/* How far a body at this spot reaches into the others near it. */
static float squeeze(const Vec *at, const float *room, int count, Vec spot) {
    float worst = 0;
    for (int i = 0; i < count; i++) {
        Vec d = sub(spot, at[i]);
        float square = dot(d, d);
        if (square < room[i] * room[i]) worst = fmaxf(worst, room[i] - sqrtf(square));
    }
    return worst;
}

/* The enemies that block others, side by side in memory so that looking through
   them is quick. */
static struct { int count, id[MAX_ENEMIES]; float x[MAX_ENEMIES], y[MAX_ENEMIES], body[MAX_ENEMIES]; } solid_ones;

static void list_solid(const Game *g) {
    solid_ones.count = 0;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &g->enemies[i];
        const EnemyKind *kind = &g->pack->kinds[e->kind];
        if (!targetable(e) || kind->is_flying > 0 || kind->is_tree > 0) continue;
        int n = solid_ones.count++;
        solid_ones.id[n] = i;
        solid_ones.x[n] = e->at.x;
        solid_ones.y[n] = e->at.y;
        solid_ones.body[n] = kind->body;
    }
}

/* Enemies are solid to each other: they slide along the ones in their way, or
   wait behind them. Flying ones and bosses aren't held up. */
static void walk(Game *g, int index, Vec step) {
    const Pack *p = g->pack;
    Enemy *e = &g->enemies[index];
    const EnemyKind *kind = &p->kinds[e->kind];
    const float edge = fmaxf(16, kind->body);
    Vec goal = keep_inside(g, add(e->at, step), edge), at[24];
    float room[24], reach = length(step);
    int near = 0;
    if (kind->is_flying > 0 || kind->is_boss > 0) { e->at = goal; return; }
    int self = -1;
    for (int n = 0; n < solid_ones.count; n++) {
        float x = solid_ones.x[n] - e->at.x, y = solid_ones.y[n] - e->at.y, space = kind->body + solid_ones.body[n];
        if (x * x + y * y > (space + reach) * (space + reach)) continue;
        if (solid_ones.id[n] == index) { self = n; continue; }
        if (near == (int)(sizeof at / sizeof *at)) continue;
        at[near] = (Vec){solid_ones.x[n], solid_ones.y[n]};
        room[near++] = space;
    }
    for (int pass = 0; near && pass < 4; pass++) {
        bool clear = true;
        for (int n = 0; n < near; n++) {
            Vec d = sub(goal, at[n]);
            float square = dot(d, d);
            if (square >= room[n] * room[n]) continue;
            float gap = sqrtf(square);
            if (gap < 0.01f) { d = along(e->walk); gap = 1; }
            /* Ones that start inside each other come apart over a few steps. */
            goal = add(goal, times(d, fminf(room[n] - gap, reach + 4) / gap));
            clear = false;
        }
        goal = keep_inside(g, goal, edge);
        if (clear) break;
    }
    if (near && squeeze(at, room, near, goal) > squeeze(at, room, near, e->at) + 0.5f) return;
    e->at = goal;
    if (self >= 0) { solid_ones.x[self] = goal.x; solid_ones.y[self] = goal.y; }
}

static void run_enemies(Game *g) {
    const Pack *p = g->pack;
    list_solid(g);
    for (int i = 0; i < MAX_ENEMIES; i++) {
        Enemy *e = &g->enemies[i];
        if (!e->on) continue;
        if (e->warning > 0) { e->warning -= STEP; continue; }
        const EnemyKind *kind = &p->kinds[e->kind];
        e->age += STEP;
        e->flash = cool(e->flash);
        e->walk += STEP * 9;
        if (kind->is_tree > 0) continue;
        if (kind->behavior_count > 1) change_state(g, e, kind);
        const Behavior *b = &kind->behaviors[e->state];
        run_specials(g, e, kind);
        e->aim = g->pet_count ? pets_bait(g, e->at) : closest(g, e->at)->at;

        Vec step = {0, 0};
        run_attacks(g, e, b);
        if (!e->on) continue;
        if (e->charge_left > 0) { e->charge_left -= STEP; step = e->charge; }
        else {
            bool bracing = e->winding >= 0 && b->attacks[e->winding].type == CHARGE;
            float speed = e->speed + (float)e->hurried * kind->hurry_speed;
            speed = fmaxf(speed * 0.1f, speed * (1 - e->chill / 100) - e->slowed);
            if (!bracing) step = times(wanted_step(g, e, b), speed);
            if (fabsf(step.x) > 20) e->faces_left = step.x < 0;
            if (e->winding >= 0) e->faces_left = e->aim.x < e->at.x;
        }
        walk(g, i, times(add(step, e->push), STEP));
        bool shoved = dot(e->push, e->push) > dot(step, step);      /* can't hurt you by touch while it's pushed back */
        e->push = times(e->push, 0.9f);
        if (dot(e->push, e->push) < 1) e->push = (Vec){0, 0};

        float damage = grown(g, kind->damage, kind->damage_per_wave) * strength(g, e);
        if (!shoved || e->push.x == 0) {
            bool touched = false;
            EACH_PLAYER(g) {
                if (!touches_player(g, add(e->at, kind->hit.at), kind->hit.radius)) continue;
                touched = true;
                if (hurt_player(g, roundf(damage), e->id)) slow(e, fmaxf(200, e->speed * 0.8f));
            }
            if (!touched && g->pet_count) pets_take_hit(g, add(e->at, kind->hit.at), kind->hit.radius);
        }
        if (kind->orbit_count) e->spin += (e->spin < 0 ? -1.0f : 1.0f) * kind->orbit_speed * (e->state ? 1.25f : 1) * STEP;
        for (int n = 0; n < kind->orbit_count; n++)
            EACH_PLAYER(g) if (touches_player(g, game_orbit_spot(g, e, n), kind->orbit_radius))
                hurt_player(g, roundf(grown(g, kind->orbit_damage, kind->orbit_growth) * strength(g, e)), e->id);
    }
}

static void run_popups(Game *g) {
    for (int i = 0; i < MAX_POPUPS; i++) {
        Popup *n = &g->popups[i];
        if (!n->on) continue;
        n->age += STEP;
        n->at.y -= 70 * STEP;
        if (n->age > 0.6f) n->on = false;
    }
}

/* ---- the wave -------------------------------------------------------------------------- */

static void clear_wave(Game *g) {
    int left = 0, left_over[RED_CRATE + 1] = {0}, trees = 0, standing = 0, levels[MAX_PLAYERS];
    for (int i = 0; i < MAX_ENEMIES; i++) trees += g->enemies[i].on && g->enemies[i].warning <= 0 && g->pack->kinds[g->enemies[i].kind].is_tree > 0;
    for (int i = 0; i < MAX_DROPS; i++) {
        if (!g->drops[i].on) continue;
        if (g->drops[i].type == MATERIAL) left += g->drops[i].value;
        else left_over[g->drops[i].type]++;
    }
    memset(g->drops, 0, sizeof g->drops);
    memset(g->enemies, 0, sizeof g->enemies);
    memset(g->bullets, 0, sizeof g->bullets);
    memset(g->shots, 0, sizeof g->shots);
    memset(g->blasts, 0, sizeof g->blasts);
    memset(g->beams, 0, sizeof g->beams);
    memset(g->built, 0, sizeof g->built);
    memset(g->pets, 0, sizeof g->pets);
    g->pet_count = 0;
    for (int i = 0; i < g->player_count; i++) {
        Player *who = &g->players[i];
        Feats *feats = &who->run->feats;
        feats->left_behind = left;
        feats->trees_left = trees;
        feats->end_health = (int)roundf(who->health);
        who->moths = 0;
        if (g->last_wave) who->run->beaten = true;
        for (int n = 0; n < MAX_HELD; n++) who->held[n].swing = -1;
        who->run->live.enemies += g->sent_away;         /* Pacifist is paid for these too */
        levels[i] = who->run->level;
        run_finish_wave(who->run, i ? 0 : left, &who->harvested);       /* the first player keeps the bag */
        who->walk = 0;
        standing += !who->down;
    }
    for (int type = FRUIT; type <= RED_CRATE; type++)       /* what's left of these flies to who is still standing */
        for (int n = 0; n < left_over[type]; n++) {
            int skip = standing > 1 ? (int)(luck(g) * (float)standing) : 0;
            EACH_PLAYER(g) {
                if (skip-- != 0) continue;
                open_later(g, (DropType)type);
                g->me->run->feats.eaten++;
                if (g->me->health >= (float)run_max_hp(g->me->run)) run_eat_when_full(g->me->run);
                else if (g->me->run->stats[NO_HEAL] <= 0) g->me->health += eaten(g, (DropType)type);
            }
        }
    bool leveled = false;
    for (int i = 0; i < g->player_count; i++) leveled |= g->players[i].run->level > levels[i];
    if (leveled) effect(g, FX_LEVEL);
    g->phase = CLEARED;
    g->phase_time = 0;
}

/* Loot aliens from items, spread over the wave. */
static void run_extras(Game *g) {
    int count = (int)team(g, EXTRA_LOOTERS);
    if (g->pack->looter < 0 || g->looters_sent >= count) return;
    if (g->time < g->length * (float)(g->looters_sent + 1) / (float)(count + 1)) return;
    g->looters_sent++;
    spawn(g, g->pack->looter, (Vec){between(g, 80, g->zone_w - 80), between(g, 80, g->zone_h - 80)}, g->pack->warning_seconds);
}

/* Explorer's first trees are there from the start instead of 10 seconds in. */
static void hurry_trees(Game *g) {
    for (int i = 0; i < g->timer_count; i++) {
        Timer *t = &g->timers[i];
        if (!t->group->unit_count || g->pack->kinds[t->group->units[0].kind].is_tree <= 0) continue;
        spawn_group(g, t->group);
        t->next += t->interval;
        t->left--;
    }
}

static void add_boss(Game *g, int place, int kind) {
    const Pack *p = g->pack;
    static const float spots[MAX_BOSSES] = {0.5f, 0.75f, 0.25f, 0.375f, 0.625f, 0.875f, 0.125f, 0.45f};
    if (place >= MAX_BOSSES) return;
    Vec at = {g->zone_w * spots[place], g->zone_h * 0.15f};
    Enemy *boss = spawn(g, kind, at, p->warning_seconds * 2);
    if (boss) g->bosses[place] = (int)(boss - g->enemies);
}

/* Who is where, with how much health, at the start of a wave. */
static void enter(Game *g, int index) {
    const Pack *p = g->pack;
    Player *who = g->me = &g->players[index];
    Run *run = who->run;
    const float *stats = run->stats;
    who->at = (Vec){g->zone_w / 2 + (g->player_count > 1 ? 120 * ((float)index - 0.5f) : 0), g->zone_h / 2};
    who->health = stats[NEXT_START_HP] < 0 ? 1 : ceilf((float)run_max_hp(run) * clamp(1 + stats[START_HP] / 100, 0.01f, 1));
    who->shields = (int)stats[SHIELDS];
    who->pet_quick = 1 + fmaxf(0, stats[SPEED]) / 100;
    for (int i = 0; i < MAX_HELD; i++) who->held[i].swing = -1;
    for (int i = 0; i < run->weapon_count; i++)
        who->held[i].wait = fminf(3, luck(g) * run_weapon_cooldown(run, &p->weapons[run->weapons[i]]));
    for (int i = 0; i < run->weapon_count; i++) who->held[i].sweeping = p->weapons[run->weapons[i]].alternates > 0;     /* so the first one is a thrust */
}

void game_start(Game *g, Run *run, Run *partner, Noises *noises) {
    const Pack *p = run->pack;
    memset(g, 0, sizeof *g);
    g->me = g->players;
    g->players[0].run = run;
    g->players[1].run = partner;
    g->player_count = partner ? 2 : 1;
    g->pack = p;
    g->noises = noises;
    g->ground_seed = run->seed;
    for (int i = 0; i < g->player_count; i++) run_begin_wave(g->players[i].run);
    float size = fmaxf(0.4f, 1 + team(g, MAP_SIZE) / 100);
    g->zone_w = p->zone_w * size;
    g->zone_h = p->zone_h * size;
    g->length = run_wave_seconds(run, run->wave);
    g->endless = run_endless(run, run->wave);
    for (int i = 0; i < MAX_BOSSES; i++) g->bosses[i] = -1;
    g->last_wave = run->wave == p->wave_count;
    if (partner) g->turn = (int)(luck(g) * 2);
    for (int i = 0; i < g->player_count; i++) enter(g, i);
    g->me = g->players;
    add_timers(g, run_wave_data(run, run->wave));
    add_timers(g, &p->every_wave);
    int special = run_special(run, run->wave), after = run->wave - p->wave_count, kinds[MAX_BOSSES], place = 0;
    if (special >= 0 && run->horde[special] && after <= 0) add_timers(g, &p->horde_wave);
    if ((g->last_wave || (after > 0 && after % 10 == 0)) && p->boss_count) {
        int first = (int)(luck(g) * (float)p->boss_count);
        add_boss(g, place++, p->bosses[first]);
        if ((danger(g)->two_bosses || after > 0) && p->boss_count > 1) add_boss(g, place++, p->bosses[(first + 1) % p->boss_count]);
    }
    g->real_bosses = place;
    int elites = run_elites(run, run->wave, kinds, MAX_BOSSES - place - 1);
    for (int i = 0; i < elites; i++) add_boss(g, place++, kinds[i]);
    if (p->elite_count && luck(g) * 100 < team(g, EXTRA_ELITE)) add_boss(g, place++, p->elites[(int)(luck(g) * (float)p->elite_count)]);
    g->elites = place - g->real_bosses;
    if (after > 0) add_endless_groups(g);
    int usual = run_usual_wave(run, run->wave);
    if (run->fog >> usual & 1) g->light = p->fog_light * (1 - (1 - p->fog_light_last) * fminf(1, (float)(run->wave - 1) / 19));
    if ((run->hail >> usual & 1) && p->hail_count) {
        g->hail = &p->hails[(int)(luck(g) * (float)p->hail_count)];
        for (int i = 0; i < g->hail->row_count; i++) g->hail_wait[i] = 1 + g->hail->rows[i].start * g->hail->every * g->hail->rows[i].slower;
    }
    EACH_PLAYER(g) add_bait_groups(g);
    for (int i = 0; i < (int)team(g, BAIT); i++) add_timers(g, &p->bait_wave);
    if (team(g, EARLY_TREES) > 0) hurry_trees(g);
    EACH_PLAYER(g) powers_start(g);
    for (int i = 0; i < g->player_count; i++) g->players[i].most_health = run_max_hp(g->players[i].run);
}

static void step(Game *g, const Vec *sticks) {
    g->phase_time += STEP;
    run_popups(g);
    if (g->phase != FIGHTING) return;
    g->time += STEP;
    if (!g->half_done && g->time >= g->length / 2) {
        g->half_done = true;
        for (int i = 0; i < g->player_count; i++) run_half_wave(g->players[i].run);
    }
    EACH_PLAYER(g) run_player(g, sticks[g->me - g->players]);
    run_timers(g);
    EACH_PLAYER(g) run_weapons(g);
    run_bullets(g);
    g->me = g->players;
    if (g->pet_count) pets_run(g);
    run_enemies(g);
    run_hail(g);
    run_shots(g);
    run_drops(g);
    g->me = g->players;
    run_extras(g);
    if (g->phase == FIGHTING) powers_run(g);
    EACH_PLAYER(g) {
        g->me->unhurt += STEP;
        int most = run_max_hp(g->me->run);
        if (most > g->me->most_health && g->me->health > 0) g->me->health += (float)(most - g->me->most_health);     /* more Max HP heals as much (codex) */
        g->me->most_health = most;
    }
    if (g->phase != FIGHTING) return;
    bool gone = g->last_wave && g->real_bosses > 0, endless = g->players[0].run->endless;
    for (int i = 0; i < g->real_bosses + g->elites; i++) gone &= g->bosses[i] < 0;
    if (gone && !g->boss_gone) {
        g->boss_gone = true;
        for (int i = 0; i < g->player_count; i++) g->players[i].run->beaten = true;
        for (int i = 0; endless && i < 6; i++) {        /* endless runs play the last wave to its end */
            int kind = endless_kind(g);
            if (kind >= 0) add_made(g, kind, 2, 4, g->time + 1 + (float)i, 0);
        }
    }
    if (g->time >= g->length || (gone && !endless)) clear_wave(g);
}

void game_step(Game *g, const Vec *sticks) {
    g->me = g->players;         /* whose screen it is must never change what happens */
    step(g, sticks);
    g->me = &g->players[g->seat];
}
