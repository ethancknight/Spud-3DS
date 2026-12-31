#include "goals.h"

#include <math.h>
#include <stddef.h>
#include <string.h>

#define PROGRESS_MAGIC 0x31475053u

static uint32_t add_up(const Progress *p) {
    uint32_t sum = 2166136261u;
    for (size_t i = 0; i < offsetof(Progress, sum); i++) sum = (sum ^ ((const uint8_t *)p)[i]) * 16777619u;
    return sum;
}

void goals_seal(Progress *p) { p->sum = add_up(p); }

bool goals_fits(const Progress *p) { return p->magic == PROGRESS_MAGIC && p->sum == add_up(p) && p->done_count >= 0 && p->done_count <= MAX_GOALS * 2; }

void goals_check(Progress *p) {
    if (goals_fits(p)) return;
    memset(p, 0, sizeof *p);
    p->magic = PROGRESS_MAGIC;
}

bool goals_done(const Progress *p, const Pack *pack, int goal) {
    for (int i = 0; i < p->done_count; i++) if (p->done[i] == pack->goals[goal].key) return true;
    return false;
}

bool goals_open(const Progress *p, const Pack *pack, int number) { return p->everything || number <= 0 || goals_done(p, pack, number - 1); }

void goals_prepare(const Progress *p, Run *r) {
    for (int i = 0; i < r->pack->item_count; i++) r->no_item[i] = !goals_open(p, r->pack, r->pack->items[i].goal);
    for (int i = 0; i < r->pack->weapon_count; i++) r->no_weapon[i] = !goals_open(p, r->pack, r->pack->weapons[i].goal);
}

/* ---- what counts ------------------------------------------------------------- */

static bool reaches(float value, int wanted) { return wanted < 0 ? truncf(value) <= (float)wanted : truncf(value) >= (float)wanted; }
static float stat_of(const Run *r, int stat) { return stat == MAX_HP ? (float)run_max_hp(r) : r->stats[stat]; }

static int turrets(const Run *r) {
    const Perks *k;
    int count = 0, copies;
    for (int i = 0; (k = run_perks(r, i, &copies)); i++)
        for (int n = 0; n < k->power_count; n++) if (k->powers[n].action == DO_TURRET || k->powers[n].action == DO_MEDIC) count += copies;
    return count;
}

static int weapons_that(const Run *r, const Goal *goal) {
    int count = 0;
    for (int i = 0; i < r->weapon_count; i++) {
        const Weapon *w = &r->pack->weapons[r->weapons[i]];
        bool fits = false, repeat = false;
        for (int n = 0; n < i; n++) repeat |= r->pack->weapons[r->weapons[n]].family == w->family;
        for (int n = 0; n < w->scaling_count; n++) fits |= w->scaling[n].stat == goal->stat && w->scaling[n].amount > 0;
        count += goal->kind == TOP_WEAPONS ? w->tier == goal->second : goal->kind == DIFFERENT_WEAPONS ? !repeat : fits;
    }
    return count;
}

/* Different items of one rarity. Your character counts as a common one (game wiki). */
static int items_of_tier(const Run *r, int tier) {
    int count = tier == 0;
    for (int i = 0; i < r->pack->item_count; i++) count += r->owned[i] > 0 && r->pack->items[i].tier == tier;
    return count;
}

static bool reached_in_run(const Goal *goal, const Run *r) {
    const Feats *f = &r->feats;
    switch (goal->kind) {
        case REACH_STAT: return reaches(stat_of(r, goal->stat), goal->first);
        case STAT_AND_BUILT: return reaches(stat_of(r, goal->stat), goal->first) && r->live.structures >= goal->second;
        case TWO_STATS: return f->best_regen >= (float)goal->first && f->best_steal >= (float)goal->second;
        case HOLD_MATERIALS: return r->materials >= goal->first;
        case HAVE_TURRETS: return turrets(r) >= goal->first;
        case HEAL_IN_WAVE: return f->healed >= goal->first;
        case KILL_IN_BLAST: return f->best_blast >= goal->first;
        case RECYCLE_WEAPONS: return f->recycled >= goal->first;
        case EAT_THINGS: return f->eaten >= goal->first;
        case KILL_BOSS_FAST: return f->fastest_boss < (float)goal->first;
        case HAVE_ITEM: return r->owned[goal->target] >= goal->first;
        case KEEP_TREES: return f->end_health >= 0 && f->trees_left >= goal->first;
        case TOP_WEAPONS: case DIFFERENT_WEAPONS: case WEAPONS_GROW_WITH: return weapons_that(r, goal) >= goal->first;
        case REACH_LEVEL: return r->level >= goal->first;
        case END_WITH_HEALTH: return f->end_health == goal->first;
        case TIER_ITEMS: return items_of_tier(r, goal->second) >= goal->first;
        case LEVEL_BEFORE: return r->level >= goal->first && r->wave < goal->second;
        case WIN_WITHOUT_LOCKS: return f->won && !f->locked;
        case BURN_IN_WAVE: return f->burned >= goal->first;
        case LEAVE_BEHIND: return f->end_health >= 0 && f->left_behind >= goal->first;
        case TRY_AGAIN: return f->came_back;
        case SHOT_IN_WAVE: return f->shot >= goal->first;
        default: return false;
    }
}

static bool reached(const Progress *p, const Pack *pack, const Goal *goal, const Run *r, const Records *records) {
    if (goal->kind < TOTALS) return p->totals[goal->kind] >= goal->first;
    if (goal->kind == DIED_ONCE) return p->lost_once;
    if (goal->kind == UNLOCK_THESE) {
        for (int i = 0; i < goal->need_count; i++) {
            int number = pack->items[goal->needs[i]].goal;
            if (number && !goals_done(p, pack, number - 1)) return false;
        }
        return true;
    }
    if (goal->kind == WIN_AS) {
        const Record *best = save_record(records, pack->characters[goal->target].name);
        return best && best->wins > 0;
    }
    if (goal->kind == WIN_DANGER) {         /* a win on a harder level counts for the easier ones */
        for (int i = 0; i < records->count; i++) if (records->list[i].danger >= goal->first) return true;
        return false;
    }
    return r && reached_in_run(goal, r);
}

int goals_look(Progress *p, const Pack *pack, Run *r, const Records *records, int *fresh, int room) {
    int found = 0;
    if (r) {
        for (int i = 0; i < TOTALS; i++) {
            if (p->totals[i] < 2000000000 - r->feats.fresh[i]) p->totals[i] += r->feats.fresh[i];
            r->feats.fresh[i] = 0;
        }
        r->feats.best_regen = fmaxf(r->feats.best_regen, r->stats[REGEN]);
        r->feats.best_steal = fmaxf(r->feats.best_steal, r->stats[LIFESTEAL]);
        p->lost_once |= r->feats.died;
    }
    for (int i = 0; i < pack->goal_count; i++) {
        if (goals_done(p, pack, i) || !reached(p, pack, &pack->goals[i], r, records)) continue;
        if (p->done_count == MAX_GOALS * 2) break;
        p->done[p->done_count++] = pack->goals[i].key;
        if (found < room) fresh[found] = i;
        found++;
    }
    return found;
}

bool goals_count(const Progress *p, const Pack *pack, int goal, int *have, int *need) {
    const Goal *g = &pack->goals[goal];
    if (g->kind >= TOTALS) return false;
    *need = g->first;
    *have = p->totals[g->kind] < g->first ? p->totals[g->kind] : g->first;
    return true;
}
