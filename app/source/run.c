#include "run.h"

#include <math.h>
#include <string.h>

float run_random(Run *r) {
    r->seed ^= r->seed << 13;
    r->seed ^= r->seed >> 17;
    r->seed ^= r->seed << 5;
    return (float)(r->seed >> 8) / 16777216.0f;
}
float run_between(Run *r, float low, float high) { return low + (high - low) * run_random(r); }
static int pick(Run *r, int count) { return (int)(run_random(r) * (float)count); }

/* ---- waves ---------------------------------------------------------------- */

/* The formula is in the in-game codex. */
float run_endless(const Run *r, int wave) {
    int after = wave - r->pack->wave_count;
    if (after <= 0) return 0;
    return (float)(after * (after + 1)) / 200 * (2 + 0.2f * (after > 15 ? (float)(after - 15) : 0));
}

int run_usual_wave(const Run *r, int wave) {
    int last = r->pack->wave_count;
    if (wave <= last) return wave < 1 ? 1 : wave;
    return last < 10 ? last : last - 9 + (wave - last - 1) % 10;
}

const Wave *run_wave_data(const Run *r, int wave) { return &r->pack->waves[run_usual_wave(r, wave) - 1]; }
float run_wave_seconds(const Run *r, int wave) { return wave > r->pack->wave_count ? 60 : run_wave_data(r, wave)->seconds; }

int run_special(const Run *r, int wave) {
    for (int i = 0; i < 3; i++) if (r->special[i] == run_usual_wave(r, wave)) return i;
    return -1;
}

/* Every tenth endless wave has elites next to its bosses. */
int run_elites(const Run *r, int wave, int *kinds, int room) {
    const Pack *p = r->pack;
    int special = run_special(r, wave), after = wave - p->wave_count, count = 0;
    if (!p->elite_count || room < 1) return 0;
    if (after <= 0) {
        if (special < 0 || r->horde[special]) return 0;
        kinds[count++] = r->elites[special];
        return count;
    }
    if (special < 0 && after % 10) return 0;
    count = 1 + (after + 9) / 10;
    if (count > room) count = room;
    for (int i = 0; i < count; i++) kinds[i] = p->elites[(r->plan + (uint32_t)(wave * 7 + i)) % (uint32_t)p->elite_count];
    return count;
}

/* ---- stats -------------------------------------------------------------- */

const Perks *run_perks(const Run *r, int index, int *copies) {
    const Pack *p = r->pack;
    *copies = 1;
    if (index == 0) return &p->characters[r->character].perks;
    if (--index < r->weapon_count) return &p->weapons[r->weapons[index]].perks;
    index -= r->weapon_count;
    if (index >= p->item_count) return NULL;
    *copies = r->owned[index];
    return &p->items[index].perks;
}

/* Runs the code after it once for every bonus you have. */
#define EACH_BONUS(r, b, copies) \
    for (int copies = 0, i_ = 0; i_ < 1 + (r)->weapon_count + (r)->pack->item_count; i_++) \
        for (const Perks *k_ = run_perks(r, i_, &copies); k_ && copies > 0; k_ = NULL) \
            for (const Bonus *b = k_->bonuses; b < k_->bonuses + k_->bonus_count; b++)

typedef struct { int families, top, low; } Hands;

static Hands look_at_hands(const Run *r) {
    Hands h = {0};
    const Pack *p = r->pack;
    for (int i = 0; i < r->weapon_count; i++) {
        const Weapon *w = &p->weapons[r->weapons[i]];
        bool repeat = false;
        for (int n = 0; n < i; n++) repeat |= p->weapons[r->weapons[n]].family == w->family;
        h.families += !repeat;
        h.top += w->tier == 3;
        h.low += w->tier == 0;
    }
    return h;
}

static void add_class_bonuses(Run *r) {
    const Pack *p = r->pack;
    int in_set[MAX_SETS] = {0};
    for (int i = 0; i < r->weapon_count; i++) {
        const Weapon *w = &p->weapons[r->weapons[i]];
        for (int s = 0; s < w->set_count; s++) in_set[w->sets[s]]++;       /* copies of one weapon all count */
    }
    for (int s = 0; s < p->set_count; s++) {
        if (!in_set[s]) continue;
        if (r->stats[SHARED_CLASSES] > 0) in_set[s] = r->weapon_count;
        if (r->stats[CLASS_BOOST] > in_set[s]) in_set[s] = (int)r->stats[CLASS_BOOST];     /* "has 3 set bonus" */
        if (in_set[s] > BASE_SLOTS) in_set[s] = BASE_SLOTS;     /* no class gives more for 7 */
        for (int i = 0; i < p->sets[s].step_count; i++)
            if (p->sets[s].steps[i].need == in_set[s])
                r->stats[p->sets[s].steps[i].bonus.stat] += p->sets[s].steps[i].bonus.amount;
    }
}

static float counted(const Run *r, const float *stats, int of) {
    int total = 0;
    if (of < 100) return truncf(stats[of]);
    switch (of - 100) {
        case MATERIALS: return (float)r->materials;
        case ENEMIES: return (float)r->live.enemies;
        case BURNING: return (float)r->live.burning;
        case MISSING_HEALTH: return r->live.fighting ? roundf((1 - r->live.health) * 100) : 0;
        case STRUCTURES: return (float)r->live.structures;
        case TREES: return (float)r->live.trees;
        case PETS:
            for (int i = 0; i < r->pack->item_count; i++) {
                const Perks *k = &r->pack->items[i].perks;
                for (int n = 0; n < k->power_count; n++) if (k->powers[n].action == DO_PET) total += r->owned[i] * (int)k->powers[n].amount;
            }
            return (float)total;
        default:
            for (int i = 0; i < r->pack->item_count; i++)
                total += r->owned[i] > 0 && r->pack->items[i].tier == (of - 100 == TOP_ITEMS ? 3 : 0);
            return (float)total;
    }
}

void run_refresh(Run *r) {
    const Pack *p = r->pack;
    float *s = r->stats, gains[STAT_COUNT] = {0}, extra[STAT_COUNT], before[STAT_COUNT];
    bool is_set[STAT_COUNT] = {0};
    Hands hands = look_at_hands(r);
    memcpy(s, r->earned, sizeof r->stats);
    memset(r->scales, 0, sizeof r->scales);
    s[MAX_HP] += (float)r->level;
    s[LEVELS] = (float)r->level;
    s[SLOTS] += BASE_SLOTS; s[MAX_MELEE_WEAPONS] += MAX_HELD; s[MAX_RANGED_WEAPONS] += MAX_HELD;
    s[DODGE_CAP] += 60; s[MAX_WEAPON_TIER] += 3; s[SHOOTS_MOVING] += 1;
    EACH_BONUS(r, b, copies) {
        if (b->when != SET) continue;
        s[b->stat] = is_set[b->stat] ? fmaxf(s[b->stat], b->amount) : b->amount;
        is_set[b->stat] = true;
    }
    EACH_BONUS(r, b, copies) {
        float amount = b->amount * (float)copies;
        switch (b->when) {
            case ALWAYS: s[b->stat] += amount; break;
            case PER_FAMILY: s[b->stat] += amount * (float)hands.families; break;
            case PER_WEAPON: s[b->stat] += amount * (float)r->weapon_count; break;
            case PER_TOP_WEAPON: s[b->stat] += amount * (float)hands.top; break;
            case PER_LOW_WEAPON: s[b->stat] += amount * (float)hands.low; break;
            case GAINS: gains[b->stat] += amount; break;
            case PER_ITEM: s[b->stat] += amount * floorf((float)r->owned[b->of] / b->every); break;
            case SCALES: if (b->stat < LEVELS) r->scales[b->stat] += amount; break;
        }
    }
    add_class_bonuses(r);
    for (int i = 0; i < STAT_COUNT; i++) s[i] *= r->gains[i] = fmaxf(0, 1 + gains[i] / 100);
    s[MAX_HP] += p->base_max_hp;
    memcpy(r->basic, s, sizeof r->basic);

    /* Points that last a while, or that count something, are changed by "modifications" too (game wiki). */
    memcpy(extra, r->now, sizeof extra);
    bool low = r->live.fighting && r->live.health < 0.5f;
    EACH_BONUS(r, b, copies)
        if ((b->when == WHILE_STILL && r->live.fighting && r->live.still) || (b->when == LOW_HEALTH && low) ||
            (b->when == WHILE_MOVING && r->live.fighting && !r->live.still)) extra[b->stat] += b->amount * (float)copies;
    for (int i = 0; i < STAT_COUNT; i++) s[i] += extra[i] * r->gains[i];
    memcpy(before, s, sizeof before);       /* so bonuses that count each other don't run away */
    EACH_BONUS(r, b, copies) {
        if (b->when != PER_STAT && b->when != PER_BASIC_STAT) continue;
        if (b->every == 0) continue;
        float times = floorf(counted(r, b->when == PER_STAT ? before : r->basic, b->of) / b->every);
        if (times > 0) s[b->stat] += b->amount * times * (float)copies * r->gains[b->stat];
    }
    for (int i = 0; i < LEVELS; i++) if (r->capped[i] && i != MAX_HP) s[i] = fminf(s[i], r->caps[i]);
    if (s[ONE_HIT] > 0) s[MAX_HP] = 1;
}

/* A cap on Max HP limits your health, but things that grow with Max HP still use the full stat. */
int run_max_hp(const Run *r) {
    float most = r->capped[MAX_HP] ? fminf(r->stats[MAX_HP], r->caps[MAX_HP]) : r->stats[MAX_HP];
    return most < 1 ? 1 : (int)most;
}
int run_slots(const Run *r) { return (int)fminf(MAX_HELD, fmaxf(0, r->stats[SLOTS])); }

/* What the character adds for one class of weapon, like Brawler's quick fists. */
static float class_bonus(const Run *r, const Weapon *w, ClassField field) {
    const Perks *k = &r->pack->characters[r->character].perks;
    float total = 0;
    for (int i = 0; i < k->bonus_count; i++) {
        const Bonus *b = &k->bonuses[i];
        if (b->when != CLASS || (int)b->every != (int)field) continue;
        for (int s = 0; s < w->set_count; s++) if (w->sets[s] == b->of) total += b->amount;
    }
    return total;
}

static float scaled(const Run *r, const Weapon *w) {
    float total = w->damage;
    for (int i = 0; i < w->scaling_count; i++) total += r->stats[w->scaling[i].stat] * w->scaling[i].amount;
    return total;
}

/* Damage loses its fraction before any % is added, and again after (game wiki). */
static float with_percent(float flat, float percent) {
    return fmaxf(1, roundf(fmaxf(1, floorf(flat + 0.001f)) * (1 + percent / 100)));
}

/* With Beast Master, a pet grows with four damage stats instead of one. */
float run_pet_damage(const Run *r, const Weapon *w, PowerKind kind) {
    static const int all[] = {MELEE, RANGED, ELEMENTAL, ENGINEERING};
    float more = scaled(r, w), percent = r->stats[DAMAGE];         /* pets that are structures use both (codex) */
    if (kind == BLAST || kind == STRUCTURE_BLAST) percent += r->stats[BLAST_DAMAGE];
    if (kind == STRUCTURE || kind == STRUCTURE_BLAST) percent += r->stats[STRUCTURE_DAMAGE];
    for (int i = 0; i < 4 && r->stats[PET_SCALING] > 0 && w->scaling_count; i++) {
        bool has = false;
        for (int n = 0; n < w->scaling_count; n++) has |= w->scaling[n].stat == all[i];
        if (!has) more += r->stats[all[i]] * w->scaling[0].amount;
    }
    return with_percent(more, percent);
}

int run_weapon_damage(const Run *r, const Weapon *w) {
    float total = scaled(r, w) + class_bonus(r, w, CLASS_DAMAGE);
    for (int i = 0; i < LEVELS; i++) if (r->scales[i] != 0) total += r->stats[i] * r->scales[i] / 100;
    if (w->stacks > 0)
        for (int i = 0, seen = 0; i < r->weapon_count; i++)
            if (r->pack->weapons[r->weapons[i]].family == w->family && seen++) total += w->stacks;
    return (int)with_percent(total, r->stats[DAMAGE] + class_bonus(r, w, CLASS_PERCENT));
}

/* As the in-game codex says: % Damage counts for explosions, burning and
   explosive structures but not for other structures, and explosion damage is
   added to it rather than multiplied. */
float run_power_damage(const Run *r, const Weapon *w, PowerKind kind) {
    float percent = kind == STRUCTURE ? 0 : r->stats[DAMAGE];
    if (kind == BLAST || kind == STRUCTURE_BLAST) percent += r->stats[BLAST_DAMAGE];
    if (kind == STRUCTURE || kind == STRUCTURE_BLAST) percent += r->stats[STRUCTURE_DAMAGE];
    return with_percent(scaled(r, w), percent);
}

float run_blast_boost(const Run *r, const Weapon *w) {
    float percent = r->stats[DAMAGE] + class_bonus(r, w, CLASS_PERCENT);
    return fmaxf(0.1f, 100 + percent + r->stats[BLAST_DAMAGE]) / fmaxf(1, 100 + percent);
}

int run_weapon_shots(const Run *r, const Weapon *w) {
    float shots = w->shots + (w->melee ? 0 : r->stats[PROJECTILES]);
    return shots < 1 ? 1 : (int)shots;
}

float run_weapon_lifesteal(const Run *r, const Weapon *w) { return w->lifesteal + class_bonus(r, w, CLASS_LIFESTEAL) / 100; }

/* The timing below follows the game wiki, which measured it. */
static float attack_speed(const Run *r, const Weapon *w) { return (r->stats[ATTACK_SPEED] + class_bonus(r, w, CLASS_SPEED)) / 100; }

Swing run_swing(const Run *r, const Weapon *w, float distance) {
    float speed = attack_speed(r, w), quick = fmaxf(0, speed);
    float pace = fminf(120, fmaxf(70, 70 * (1 + speed / 3)));
    return (Swing){w->recoil_time / (1 + quick), (fmaxf(0.01f, 0.2f - speed / 10) + 0.15f * distance / pace) / 2, 0.2f / (1 + 3 * quick)};
}

/* From the start of an attack until the weapon rests again. */
static float busy_seconds(const Run *r, const Weapon *w, float range) {
    Swing s = run_swing(r, w, range);
    return w->melee ? s.windup + s.out + s.back : s.windup * 2;
}

/* The pause is counted in whole 60ths of a second. */
float run_weapon_cooldown(const Run *r, const Weapon *w) {
    float speed = attack_speed(r, w);
    float ticks = fmaxf(r->pack->least_cooldown, floorf(0.001f + (speed >= 0 ? w->cooldown / (1 + speed) : w->cooldown * (1 - speed))));
    if (r->stats[SLOWEST_COOLDOWN] > 0)
        ticks += fmaxf(0, ceilf(r->stats[SLOWEST_COOLDOWN] - ticks - busy_seconds(r, w, w->max_range) * 60 - 0.001f));
    return ticks / 60;
}

float run_weapon_seconds(const Run *r, const Weapon *w) {
    return run_weapon_cooldown(r, w) + busy_seconds(r, w, run_weapon_range(r, w));
}

float run_reload_seconds(const Run *r, const Weapon *w) {
    return run_weapon_cooldown(r, w) * w->reload_factor + busy_seconds(r, w, run_weapon_range(r, w));
}

float run_weapon_range(const Run *r, const Weapon *w) {
    return fmaxf(w->min_range + 25, floorf(w->max_range + class_bonus(r, w, CLASS_RANGE) + r->stats[RANGE] * (w->melee ? 0.5f : 1)));
}

float run_weapon_crit(const Run *r, const Weapon *w) {
    return fminf(1, fmaxf(0, w->crit_chance + r->stats[CRIT] / 100));
}

/* ---- materials and levels -------------------------------------------------- */

float run_xp_needed(const Run *r) {
    float side = (float)r->level + r->pack->xp_offset;
    return fmaxf(1, side * side * (1 + r->stats[XP_NEEDED] / 100));
}

static void earn(Run *r, float *into, When when) {
    float found[STAT_COUNT] = {0};
    EACH_BONUS(r, b, copies) if (b->when == (int)when) found[b->stat] += b->amount * (float)copies;
    for (int i = 0; i < STAT_COUNT; i++) into[i] += found[i];
}

static void gain_xp(Run *r, float amount) {
    int before = r->level;
    r->xp += amount * fmaxf(0, 1 + r->stats[XP_GAIN] / 100);
    while (r->xp >= run_xp_needed(r) && r->level < 999) {
        r->xp -= run_xp_needed(r);
        r->level++;
        if (run_slots(r) < (int)r->stats[SLOT_UPGRADES]) {      /* Baby grows another arm instead */
            r->earned[SLOTS]++;
            run_refresh(r);
        } else r->levels_waiting++;
        earn(r, r->earned, LEVEL_UP);
    }
    if (r->level != before) run_refresh(r);
}

void run_gain(Run *r, int materials) {
    r->materials += materials;
    gain_xp(r, (float)materials);
}

void run_earn_now(Run *r, When when) {
    earn(r, r->now, when);
    run_refresh(r);
}

/* Fruit eaten at full health: some characters and items turn it into stats. */
void run_eat_when_full(Run *r) {
    EACH_BONUS(r, b, copies)
        if (b->when == FULL_FRUIT && (float)r->fruit_gains * b->amount < b->every)      /* so much for each copy */ r->earned[b->stat] += b->amount * (float)copies;
    r->fruit_gains++;
    run_refresh(r);
}

/* "+1 for every 30 burning enemies you kill during a wave (max 4)" */
void run_count_burn_kill(Run *r) {
    bool gained = false;
    r->burn_kills++;
    EACH_BONUS(r, b, copies)
        if (b->when == BURN_KILLS && r->burn_kills % (int)b->every == 0 && r->burn_kills / (int)b->every <= b->of) {
            r->earned[b->stat] += b->amount * (float)copies;
            gained = true;
        }
    if (gained) run_refresh(r);
}

/* Cyborg turns Ranged Damage into Engineering for the rest of the wave. */
void run_half_wave(Run *r) {
    float moved[STAT_COUNT] = {0};
    EACH_BONUS(r, b, copies) {
        if (b->when != HALF_WAVE) continue;
        float have = truncf(r->basic[b->stat]);
        if (have <= 0) continue;
        moved[b->stat] -= have / fmaxf(0.01f, r->gains[b->stat]);
        moved[b->of] += truncf(have * b->amount * (float)copies);
    }
    for (int i = 0; i < STAT_COUNT; i++) r->now[i] += moved[i];
    run_refresh(r);
}

/* Streamer earns part of what you have for standing still. It gives no XP. */
void run_stand_still(Run *r) {
    if (r->stats[STILL_INCOME] <= 0) return;
    float paid = floorf((float)r->materials * r->stats[STILL_INCOME] / 100);
    r->materials += (int)fmaxf(1, fminf(paid, r->stats[STILL_INCOME_MOST]));
}

/* The Hourglass sends you back a wave. */
int run_next_wave(const Run *r) {
    int wave = r->wave + 1 - (int)r->next[REWIND];
    return wave < 1 ? 1 : wave;
}

void run_leave_shop(Run *r) {
    r->wave = run_next_wave(r);
    r->next[REWIND] = 0;
    for (int n = 0; n < (int)r->stats[CANDY]; n++) r->earned[pick(r, LEVELS)] += 1;
    run_refresh(r);
}

void run_begin_wave(Run *r) {
    memcpy(r->now, r->next, sizeof r->now);
    memset(r->next, 0, sizeof r->next);
    r->fruit_gains = r->burn_kills = 0;
    r->feats.healed = r->feats.burned = r->feats.shot = 0;
    r->live.fighting = true;
    r->live.still = false;
    r->live.health = 1;
    r->live.enemies = r->live.burning = r->live.trees = r->live.structures = 0;
    run_refresh(r);
    float interest = r->stats[INTEREST];
    if (r->wave > r->pack->wave_count && interest != 0) interest = interest > 0 ? 0 : -100;     /* codex: endless waves */
    r->materials += (int)((float)r->materials * fmaxf(-1, interest / 100));
    run_refresh(r);
}

/* The order matters here, and follows the game wiki. */
void run_finish_wave(Run *r, int left_on_ground, int *harvested) {
    r->bag += left_on_ground;
    earn(r, r->earned, WAVE_END);
    run_refresh(r);
    float health = 0;
    EACH_BONUS(r, b, copies) {              /* Demon: some of your materials become Max HP */
        if (b->when != SWAP_MATERIALS) continue;
        int bundles = (int)((float)r->materials * (float)b->of / 100) / (int)b->every;
        r->materials -= bundles * (int)b->every;
        if (b->stat == MAX_HP) health += b->amount * (float)bundles;
        else r->earned[b->stat] += b->amount * (float)bundles;
    }
    r->earned[MAX_HP] += health;
    run_refresh(r);
    *harvested = (int)r->stats[HARVESTING];
    int income = *harvested + (int)((float)r->live.enemies * r->stats[PACIFIST] / 100) + (int)((float)r->live.trees * r->stats[CRYPTID]);
    if (income > 0) run_gain(r, income);
    else r->materials = r->materials + income < 0 ? 0 : r->materials + income;
    memset(r->now, 0, sizeof r->now);
    memset(&r->live, 0, sizeof r->live);
    run_refresh(r);
    /* Harvesting grows last, without what only counted for this wave. */
    float harvest = truncf(r->stats[HARVESTING]);
    if (harvest <= 0) return;
    if (r->wave <= r->pack->wave_count) r->earned[HARVESTING] += ceilf(harvest * (0.05f + r->stats[HARVESTING_GROWTH] / 100) - 0.001f);
    else r->earned[HARVESTING] -= ceilf(harvest * r->pack->endless_harvesting / 100 - 0.001f);
    run_refresh(r);
}

/* ---- rarity ------------------------------------------------------------------ */

/* One roll decides: the rarest it is good enough for wins (game wiki). */
static int roll_tier(Run *r, int progress) {
    const Pack *p = r->pack;
    float bonus = r->stats[LUCK] / 100, luck = bonus >= 0 ? 1 + bonus : 1 / (1 - bonus), roll = run_random(r);
    for (int t = 2; t >= 0; t--) {
        float chance = ((float)progress - p->tier_first[t]) * p->tier_gain[t] * luck;
        if (roll < fminf(chance, p->tier_most[t])) return t + 1;
    }
    return 0;
}

static bool item_allowed(const Run *r, int index) {
    const Item *item = &r->pack->items[index];
    int most = item->most;
    if (r->banned[index] || r->no_item[index]) return false;
    if (r->wave > r->pack->wave_count) {    /* endless: no more things that pay for waiting, but characters can find everything */
        for (int i = 0; i < item->perks.bonus_count; i++) {
            const Bonus *b = &item->perks.bonuses[i];
            if (b->when == ALWAYS && b->amount > 0 && (b->stat == INTEREST || b->stat == HARVESTING_GROWTH)) return false;
        }
    } else if (r->pack->characters[r->character].ban[index]) return false;
    return most < 0 || r->owned[index] < most;
}

/* The shop never shows the same thing twice at once, or right after a reroll. */
static bool shown(const Run *r, bool weapon, int index) {
    for (int i = 0; i < OFFERS; i++) {
        const Offer *now = &r->offers[i], *old = &r->before[i];
        if ((now->index == index && now->weapon == weapon) || (old->index == index && old->weapon == weapon)) return true;
    }
    return false;
}

static void forget_shown(Run *r) { for (int i = 0; i < OFFERS; i++) r->before[i].index = -1; }

/* A random item of a rarity, trying lower ones if that rarity has none left.
   Now and then it's one of the kinds that suit your character. */
static int roll_item(Run *r, int tier) {
    const Pack *p = r->pack;
    const bool *want = p->characters[r->character].want;
    float often = p->characters[r->character].tag_chance;
    bool suits = run_random(r) < (often > 0 ? often : p->tag_chance);
    for (int t = tier; t >= 0; t--) {
        int found = -1, seen = 0;
        for (int i = 0; i < p->item_count; i++)
            if (p->items[i].tier == t && (!suits || want[i]) && item_allowed(r, i) && !shown(r, false, i) && pick(r, ++seen) == 0) found = i;
        if (found >= 0) return found;
        if (suits) { suits = false; t++; }      /* none of this rarity suits, so any will do */
    }
    return -1;
}

static bool weapon_allowed(const Run *r, int index) {
    const Pack *p = r->pack;
    const Weapon *w = &p->weapons[index];
    int alike = 0;
    if (w->tier < 0 || w->tier < (int)r->stats[MIN_WEAPON_TIER] || w->tier > (int)r->stats[MAX_WEAPON_TIER]) return false;
    if (r->stats[w->melee ? NO_MELEE_WEAPONS : NO_RANGED_WEAPONS] > 0 || !run_slots(r)) return false;
    for (int i = 0; i < r->weapon_count; i++) {
        const Weapon *held = &p->weapons[r->weapons[i]];
        if (r->stats[NO_DUPLICATE_WEAPONS] > 0 && held->family == w->family) return false;
        alike += held->melee == w->melee;
    }
    return alike < (int)r->stats[w->melee ? MAX_MELEE_WEAPONS : MAX_RANGED_WEAPONS] || r->weapon_count >= run_slots(r);
}

/* Whether the shop may show a weapon. With "can't have duplicate weapons", copies still
   show up if they could combine now or later, so nothing lower or already at the top. */
static bool weapon_offered(const Run *r, int index) {
    const Pack *p = r->pack;
    const Weapon *w = &p->weapons[index];
    if (r->no_weapon[index]) return false;
    if (r->stats[NO_DUPLICATE_WEAPONS] > 0)
        for (int i = 0; i < r->weapon_count; i++) {
            const Weapon *held = &p->weapons[r->weapons[i]];
            if (held->family == w->family) return w->tier >= held->tier && held->tier < 3 && w->tier <= (int)r->stats[MAX_WEAPON_TIER];
        }
    return weapon_allowed(r, index);
}

static int different_weapons(const Run *r) { return look_at_hands(r).families; }

static bool has_class(const Weapon *w, int class) {
    for (int i = 0; i < w->set_count; i++) if (w->sets[i] == class) return true;
    return false;
}

/* One of the classes you hold, each just as likely. */
static int held_class(Run *r) {
    int found = -1, seen = 0;
    for (int s = 0; s < r->pack->set_count; s++) {
        bool held = false;
        for (int i = 0; i < r->weapon_count; i++) held |= has_class(&r->pack->weapons[r->weapons[i]], s);
        if (held && pick(r, ++seen) == 0) found = s;
    }
    return found;
}

typedef enum { ANY_WEAPON, SAME_WEAPON, SAME_CLASS } Pool;

static bool in_pool(const Run *r, Pool pool, int class, const Weapon *w) {
    if (pool == ANY_WEAPON) return true;
    if (pool == SAME_CLASS) return has_class(w, class);
    for (int i = 0; i < r->weapon_count; i++) if (r->pack->weapons[r->weapons[i]].family == w->family) return true;
    return false;
}

/* Some offers match what you hold: the same weapon, or one of the same class.
   Both are more likely in early shops and with more different weapons. */
static int roll_weapon(Run *r, int tier) {
    const Pack *p = r->pack;
    float different = fminf((float)different_weapons(r), p->each_most), last = p->one_weapon_until + 1;
    float early = fmaxf(0, last - (float)r->wave) / fmaxf(1, last - 1);
    float same = p->same_weapon + p->same_weapon_each * different + p->same_weapon_early * early;
    float alike = p->same_class + p->same_class_each * different + p->same_class_early * early;
    float roll = run_random(r);
    Pool pool = roll < same ? SAME_WEAPON : roll < alike ? SAME_CLASS : ANY_WEAPON;
    int lowest = (int)r->stats[MIN_WEAPON_TIER], class = pool == SAME_CLASS ? held_class(r) : -1;
    if (!r->weapon_count) pool = ANY_WEAPON;
    if (tier < lowest) tier = lowest;
    for (;; pool = ANY_WEAPON) {
        for (int t = tier; t >= 0; t--) {
            int found = -1, seen = 0;
            for (int i = 0; i < p->weapon_count; i++)
                if (p->weapons[i].tier == t && in_pool(r, pool, class, &p->weapons[i]) && weapon_offered(r, i) && !shown(r, true, i) &&
                    pick(r, ++seen) == 0) found = i;
            if (found >= 0) return found;
        }
        if (pool == ANY_WEAPON) return -1;
    }
}

/* ---- level-up choices and crates ------------------------------------------------ */

/* Some levels always give a set rarity (game wiki). -1 means it's random. */
static int promised_tier(int level) {
    if (level == 1) return 0;
    if (level == 5) return 1;
    if (level < 10 || level % 5) return -1;
    return level < 25 ? 2 : 3;
}

static void roll_choices(Run *r) {
    const Pack *p = r->pack;
    int promised = promised_tier(r->level - r->levels_waiting + 1);
    for (int n = 0; n < OFFERS; n++) {
        r->choices[n] = -1;
        for (int tier = promised >= 0 ? promised : roll_tier(r, r->level); r->choices[n] < 0; tier = tier > 0 ? tier - 1 : 3) {
            int seen = 0;
            for (int i = 0; i < p->upgrade_count; i++) {
                bool same = p->upgrades[i].tier != tier || p->characters[r->character].no_upgrade[i];
                for (int k = 0; k < n; k++) same |= !strcmp(p->upgrades[r->choices[k]].name, p->upgrades[i].name);
                if (!same && pick(r, ++seen) == 0) r->choices[n] = i;
            }
            if (tier == 0 && r->choices[n] < 0) {   /* nothing new left, so allow a repeat */
                do r->choices[n] = pick(r, p->upgrade_count);
                while (p->characters[r->character].no_upgrade[r->choices[n]] && run_random(r) < 0.99f);
            }
        }
    }
}

void run_roll_choices(Run *r) {
    r->level_rerolls = 0;
    roll_choices(r);
}

static int later_reroll(const Run *r, int done) {
    int step = (int)(0.4f * (float)r->wave * sqrtf(1 + run_endless(r, r->wave)) + 0.001f);
    if (step < 1) step = 1;
    return r->wave * 75 / 100 + step * (1 + done);
}

int run_level_reroll_price(const Run *r) { return later_reroll(r, r->level_rerolls); }

bool run_reroll_choices(Run *r) {
    int cost = run_level_reroll_price(r);
    if (r->materials < cost || r->levels_waiting <= 0) return false;
    r->materials -= cost;
    r->level_rerolls++;
    run_refresh(r);
    roll_choices(r);
    return true;
}

void run_take_choice(Run *r, int choice) {
    if (r->levels_waiting <= 0 || choice < 0 || choice >= OFFERS) return;
    const Perks *k = &r->pack->upgrades[r->choices[choice]].perks;
    r->levels_waiting--;
    for (int i = 0; i < k->bonus_count; i++) r->earned[k->bonuses[i].stat] += k->bonuses[i].amount;
    run_refresh(r);
}

static void take_item(Run *r, int index) {
    const Perks *k = &r->pack->items[index].perks;
    EACH_BONUS(r, rule, copies) {           /* "every time you get an item that increases ..." */
        if (rule->when != NEW_ITEM) continue;
        for (int i = 0; i < k->bonus_count; i++)
            if (k->bonuses[i].when == ALWAYS && k->bonuses[i].stat == rule->of && k->bonuses[i].amount > 0) {
                r->earned[rule->stat] += rule->amount * (float)copies;
                break;
            }
    }
    for (int i = 0; i < k->bonus_count; i++) {
        const Bonus *b = &k->bonuses[i];
        if (b->when == NEXT_WAVE) r->next[b->stat] += b->amount;
        if (b->when == CAP && b->stat < LEVELS) { if (!r->capped[b->stat]) r->caps[b->stat] = 1e9f; r->capped[b->stat] = true; r->caps[b->stat] = fminf(r->caps[b->stat], r->stats[b->stat]); }
    }
    r->owned[index]++;
    run_refresh(r);
}

void run_open_crate(Run *r) {
    /* What the last shop showed doesn't matter here, except for offers you locked. */
    for (int i = 0; i < OFFERS; i++) if (!r->offers[i].locked) r->offers[i].index = -1;
    forget_shown(r);
    r->crate_item = roll_item(r, r->red_crates_waiting > 0 ? 3 : roll_tier(r, r->wave));
}

void run_close_crate(Run *r, bool keep) {
    if (r->red_crates_waiting > 0) r->red_crates_waiting--;
    else if (r->crates_waiting > 0) r->crates_waiting--;
    else return;
    if (r->crate_item < 0) return;
    if (keep) take_item(r, r->crate_item);
    else r->materials += run_item_value(r, r->crate_item);
}

/* ---- the shop ---------------------------------------------------------------------- */

/* In materials, without what endless waves add. */
static int worth(const Run *r, bool weapon, int index) {
    const Character *c = &r->pack->characters[r->character];
    int base = weapon ? r->pack->weapons[index].price : r->pack->items[index].price;
    float cost = (float)base + (float)r->wave + (float)(base * r->wave) * (0.1f + r->pack->dangers[r->danger].inflation / 1000);
    cost *= fmaxf(0, 1 + r->stats[weapon ? WEAPONS_PRICE : ITEMS_PRICE] / 100);
    if (!weapon && index == c->priced) cost *= fmaxf(0, 1 + c->price_change / 100);
    return cost < 1 ? 1 : (int)cost;
}

#define MATERIALS_PER_HP 20

static int price(const Run *r, bool weapon, int index) {
    int cost = (int)((float)worth(r, weapon, index) * (1 + run_endless(r, r->wave) / 5));
    return r->stats[HP_SHOP] > 0 ? (cost + MATERIALS_PER_HP - 1) / MATERIALS_PER_HP : cost;
}

bool run_affords(const Run *r, int cost) { return r->stats[HP_SHOP] > 0 ? run_max_hp(r) > cost : r->materials >= cost; }

static int recycled(const Run *r, int cost) {
    int value = (int)((float)cost * (0.25f + r->stats[RECYCLING_GAINS] / 100));
    return value < 1 ? 1 : value > cost ? cost : value;
}

int run_item_value(const Run *r, int item) { return recycled(r, worth(r, false, item)); }

static bool bought_all(const Run *r) {
    for (int i = 0; i < OFFERS; i++) if (!r->offers[i].sold) return false;
    return true;
}

int run_reroll_price(const Run *r) {
    if (bought_all(r)) return 0;            /* an empty shop refills for free */
    if (r->free_rerolls_used < (int)r->stats[FREE_REROLLS]) return 0;
    return later_reroll(r, r->rerolls);
}

static void offer(Run *r, int place, bool weapon, int index) { r->offers[place] = (Offer){weapon, false, false, index, price(r, weapon, index)}; }

/* Fisherman's shops always have a Bait. The first two shops need their weapons more. */
static void offer_favorite(Run *r) {
    int favorite = r->pack->characters[r->character].always, free = 0, last = -1, weapons = 0;
    if (favorite < 0 || r->banned[favorite] || r->no_item[favorite]) return;
    for (int i = 0; i < OFFERS; i++) {
        if (r->offers[i].index < 0) { free++; last = i; }
        else if (r->offers[i].weapon) weapons++;
        else if (r->offers[i].index == favorite) return;
    }
    if (last < 0 || (r->wave <= (int)r->pack->two_weapons_until && free <= 2 - weapons)) return;
    offer(r, last, false, favorite);
}

static void fill_shop(Run *r) {
    int weapons = 0, last = -1;
    for (int i = 0; i < OFFERS; i++) {
        if (r->offers[i].locked && !r->offers[i].sold && r->offers[i].index >= 0) weapons += r->offers[i].weapon;
        else r->offers[i] = (Offer){false, false, false, -1, 0};
    }
    offer_favorite(r);
    for (int i = 0; i < OFFERS; i++) if (r->offers[i].index < 0) last = i;
    for (int i = 0; i < OFFERS; i++) {
        Offer *o = &r->offers[i];
        if (o->index >= 0) continue;
        /* Two weapons in the first two shops, and at least one in the next three. */
        bool weapon = r->wave <= (int)r->pack->two_weapons_until ? weapons < 2 : run_random(r) < r->pack->weapon_share;
        if (i == last && !weapons && (r->wave <= (int)r->pack->one_weapon_until || r->stats[SHOP_WEAPONS] > 0)) weapon = true;
        int tier = roll_tier(r, r->wave);
        int index = weapon ? roll_weapon(r, tier) : roll_item(r, tier);
        if (index < 0 && weapon) { weapon = false; index = roll_item(r, tier); }
        if (index < 0) continue;
        o->weapon = weapon;
        o->index = index;
        o->price = price(r, weapon, index);
        weapons += weapon;
    }
}

/* "A random weapon is upgraded when entering a shop", or a stat if none can be. */
static void free_upgrades(Run *r) {
    for (int n = 0; n < (int)r->stats[FREE_UPGRADES]; n++) {
        int found = -1, seen = 0;
        for (int i = 0; i < r->weapon_count; i++) {
            int better = r->pack->weapons[r->weapons[i]].better;
            if (better >= 0 && r->pack->weapons[better].tier <= (int)r->stats[MAX_WEAPON_TIER] && pick(r, ++seen) == 0) found = i;
        }
        if (found >= 0) { r->weapons[found] = r->pack->weapons[r->weapons[found]].better; continue; }
        for (int i = 0; i < r->pack->item_count; i++) {
            const Bonus *b = &r->pack->items[i].perks.if_none;
            if (r->owned[i] && b->amount != 0) { r->earned[b->stat] += b->amount; break; }
        }
    }
    run_refresh(r);
}

void run_open_shop(Run *r) {
    r->rerolls = r->free_rerolls_used = 0;
    if (r->stats[DESTROY_WEAPONS] > 0) r->weapon_count = 0;
    free_upgrades(r);
    forget_shown(r);
    fill_shop(r);                           /* locked offers keep their old price */
}

bool run_reroll(Run *r) {
    int cost = run_reroll_price(r);
    if (r->materials < cost) return false;
    r->materials -= cost;
    memcpy(r->before, r->offers, sizeof r->before);
    if (bought_all(r)) {}                   /* doesn't use up a free one or make the next one dearer */
    else if (r->free_rerolls_used < (int)r->stats[FREE_REROLLS]) r->free_rerolls_used++;
    else r->rerolls++;
    run_refresh(r);
    fill_shop(r);
    return true;
}

static bool can_improve(const Run *r, int weapon) {
    int better = r->pack->weapons[weapon].better;
    return better >= 0 && r->pack->weapons[better].tier <= (int)r->stats[MAX_WEAPON_TIER];
}

/* With full hands, a weapon can still be bought if it combines right away. */
static int instant_partner(const Run *r, int weapon) {
    if (!can_improve(r, weapon)) return -1;
    for (int i = 0; i < r->weapon_count; i++) if (r->weapons[i] == weapon) return i;
    return -1;
}

bool run_can_buy(const Run *r, int offer) {
    const Offer *o = &r->offers[offer];
    if (o->index < 0 || o->sold || !run_affords(r, o->price)) return false;
    if (!o->weapon) return true;
    return (r->weapon_count < run_slots(r) && weapon_allowed(r, o->index)) || instant_partner(r, o->index) >= 0;
}

bool run_buy(Run *r, int offer) {
    if (offer < 0 || offer >= OFFERS || !run_can_buy(r, offer)) return false;
    Offer *o = &r->offers[offer];
    if (r->stats[HP_SHOP] > 0) r->earned[MAX_HP] -= (float)o->price / fmaxf(0.01f, r->gains[MAX_HP]);
    else r->materials -= o->price;
    o->sold = true;
    o->locked = false;
    if (!o->weapon) {
        take_item(r, o->index);
    } else if (r->weapon_count < run_slots(r) && weapon_allowed(r, o->index)) r->weapons[r->weapon_count++] = o->index;
    else r->weapons[instant_partner(r, o->index)] = r->pack->weapons[o->index].better;
    run_refresh(r);
    return true;
}

/* A banned item never comes back this run. */
bool run_can_ban(const Run *r, int place) {
    const Offer *o = &r->offers[place];
    return r->bans > 0 && o->index >= 0 && !o->sold && !o->weapon && o->index != r->pack->characters[r->character].always;
}

bool run_ban(Run *r, int place) {
    if (place < 0 || place >= OFFERS || !run_can_ban(r, place)) return false;
    r->banned[r->offers[place].index] = true;
    r->bans--;
    r->offers[place].sold = true;
    r->offers[place].locked = false;
    return true;
}

static void drop_weapon(Run *r, int slot) {
    for (int i = slot; i + 1 < r->weapon_count; i++) r->weapons[i] = r->weapons[i + 1];
    r->weapon_count--;
}

int run_combine_partner(const Run *r, int slot) {
    if (slot < 0 || slot >= r->weapon_count || !can_improve(r, r->weapons[slot])) return -1;
    for (int i = 0; i < r->weapon_count; i++)
        if (i != slot && r->weapons[i] == r->weapons[slot]) return i;
    return -1;
}

bool run_combine(Run *r, int slot) {
    int partner = run_combine_partner(r, slot);
    if (partner < 0) return false;
    r->weapons[slot] = r->pack->weapons[r->weapons[slot]].better;
    drop_weapon(r, partner);
    run_refresh(r);
    return true;
}

int run_recycle_value(const Run *r, int slot) {
    return recycled(r, worth(r, true, r->weapons[slot]));
}

bool run_recycle(Run *r, int slot) {
    if (slot < 0 || slot >= r->weapon_count || r->weapon_count <= 1) return false;
    r->materials += run_recycle_value(r, slot);
    drop_weapon(r, slot);
    r->feats.recycled++;
    run_refresh(r);
    return true;
}

/* Wave 11 or 12, 14 or 15, and 17 or 18, depending on the danger level. */
static void plan_special_waves(Run *r) {
    const Pack *p = r->pack;
    for (int i = 0; i < p->dangers[r->danger].special_waves; i++) {
        r->special[i] = 11 + i * 3 + pick(r, 2);
        r->horde[i] = !p->elite_count || (i < 2 && p->horde_wave.count && run_random(r) < p->horde_share);
        for (bool again = true; again && p->elite_count;) {     /* no elite twice */
            r->elites[i] = p->elites[pick(r, p->elite_count)];
            again = false;
            for (int n = 0; n < i; n++) again |= p->elite_count > 3 && r->elites[n] == r->elites[i];
        }
    }
}

/* Nightmare: fog in one early and two late waves, and flying shots in some of the others. */
static void plan_nightmare(Run *r) {
    static const int early[4][2] = {{1, 2}, {3, 4}, {5, 7}, {8, 10}};
    const Danger *d = &r->pack->dangers[r->danger];
    int foggy = 5 + pick(r, 3);
    if (d->fog) r->fog |= 1u << foggy;
    for (int n = 0, tries = 0; d->fog && n < 2 && tries < 99; tries++) {
        int wave = 11 + pick(r, 9);
        if (!(r->fog >> wave & 1) && run_special(r, wave) < 0) { r->fog |= 1u << wave; n++; }
    }
    for (int i = 0; d->hail && i < 4; i++) {
        int wave;
        do wave = early[i][0] + pick(r, early[i][1] - early[i][0] + 1); while (r->fog >> wave & 1);
        r->hail |= 1u << wave;
    }
    for (int n = 0, tries = 0; d->hail && n < 3 && tries < 199; tries++) {
        int wave = 11 + pick(r, 9);
        if ((r->hail >> wave & 1) || run_special(r, wave) >= 0) continue;
        r->hail |= 1u << wave;
        n++;
    }
}

void run_start(Run *r, const Pack *p, int character, const int *weapons, int count, int danger, uint32_t seed) {
    memset(r, 0, sizeof *r);
    r->pack = p;
    r->seed = seed ? seed : 1;
    r->character = character;
    r->wave = 1;
    r->danger = danger;
    r->bans = (int)p->bans;
    r->feats.end_health = -1;
    r->feats.fastest_boss = 1e9f;
    plan_special_waves(r);
    r->plan = r->seed;
    plan_nightmare(r);
    r->materials = (int)p->start_materials;
    for (int i = 0; i < OFFERS; i++) r->offers[i].index = r->before[i].index = -1;
    run_refresh(r);
    const Character *c = &p->characters[character];
    for (int i = 0; i < c->weapon_count && r->weapon_count < run_slots(r); i++) r->weapons[r->weapon_count++] = c->weapons[i];
    for (int i = 0; c->picks_items && i < count; i++) take_item(r, weapons[i]);
    for (int i = 0; !c->picks_items && i < count && r->weapon_count < run_slots(r); i++) {
        int weapon = weapons[i];
        while (p->weapons[weapon].tier < (int)r->stats[MIN_WEAPON_TIER] && p->weapons[weapon].better >= 0) weapon = p->weapons[weapon].better;
        r->weapons[r->weapon_count++] = weapon;
    }
    for (int i = 0; i < c->item_count; i++) take_item(r, c->items[i]);
    run_refresh(r);
}

void run_join(Run *r, const Run *first) {
    r->wave = first->wave;
    r->danger = first->danger;
    r->endless = first->endless;
    r->plan = first->plan;
    r->fog = first->fog;
    r->hail = first->hail;
    memcpy(r->special, first->special, sizeof r->special);
    memcpy(r->horde, first->horde, sizeof r->horde);
    memcpy(r->elites, first->elites, sizeof r->elites);
}
