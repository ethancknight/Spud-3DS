#include "pack.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VERSION 9
#define COUNT(array) (sizeof(array) / sizeof((array)[0]))

typedef struct { const char *at, *end; bool bad; } Line;

static bool next_word(Line *line, char *out, size_t size) {
    size_t n = 0;
    while (line->at < line->end && *line->at == ' ') line->at++;
    while (line->at < line->end && *line->at != ' ') {
        if (n + 1 < size) out[n++] = *line->at;
        else line->bad = true;          /* a cut-off name would be ignored without a word */
        line->at++;
    }
    out[n] = 0;
    return n > 0;
}

static float number(Line *line) {
    char word[32], *stop;
    if (!next_word(line, word, sizeof word)) { line->bad = true; return 0; }
    float value = strtof(word, &stop);
    if (*stop || !isfinite(value) || fabsf(value) > 2e9f) { line->bad = true; return 0; }
    return value;
}

static int whole(Line *line) { return (int)number(line); }
static int whole_in(Line *line, int low, int high) {
    int value = whole(line);
    if (value >= low && value <= high) return value;
    line->bad = true;
    return low < 0 ? 0 : low;
}
static bool yes(Line *line) { return whole(line) != 0; }
static Vec vec(Line *line) { Vec v; v.x = number(line); v.y = number(line); return v; }
static Circle circle(Line *line) { Circle c; c.at = vec(line); c.radius = number(line); return c; }
static void color(Line *line, uint8_t out[3]) { for (int i = 0; i < 3; i++) out[i] = (uint8_t)whole_in(line, 0, 255); }
static Bonus bonus(Line *line) {
    Bonus b = {0};
    b.stat = whole_in(line, 0, STAT_COUNT - 1);
    b.amount = number(line);
    return b;
}

static void rest(Line *line, char *out, size_t size) {
    while (line->at < line->end && *line->at == ' ') line->at++;
    size_t n = (size_t)(line->end - line->at);
    if (n >= size) n = size - 1;
    memcpy(out, line->at, n);
    out[n] = 0;
}

/* Sprites are listed last in the file. Until then a sprite is remembered by
   the number in its name ("a12" or "i12"), then swapped for its real place. */
static int sprite_tag(Line *line) {
    char word[16];
    next_word(line, word, sizeof word);
    if (!strcmp(word, "-")) return -1;
    if (word[0] != 'a' && word[0] != 'i') { line->bad = true; return -1; }
    int n = atoi(word + 1);
    if (n < 0 || n > 9999) line->bad = true;
    return word[0] == 'i' ? n + 10000 : n;
}

typedef struct { const char *name; float *to; } Field;

static void set_field(Line *line, const Field *fields, size_t count) {
    char name[48];
    next_word(line, name, sizeof name);
    float value = number(line);
    for (size_t i = 0; i < count; i++)
        if (!strcmp(fields[i].name, name)) *fields[i].to = value;
}

/* Claims the next free place in a list, or marks the line as bad. */
#define ADD(line, list, count) ((count) < (int)COUNT(list) ? &(list)[(count)++] : ((line)->bad = true, (void *)0))

static void read_setting(Pack *p, Line *line) {
    const Field fields[] = {
        {"scale", &p->scale}, {"start_materials", &p->start_materials}, {"base_max_hp", &p->base_max_hp},
        {"safe_longest", &p->safe_longest},
        {"safe_shortest", &p->safe_shortest}, {"safe_full_share", &p->safe_full_share}, {"xp_offset", &p->xp_offset}, {"worst_spread", &p->worst_spread},
        {"turn_speed", &p->turn_speed}, {"bullet_radius", &p->bullet_radius}, {"melee_width", &p->melee_width},
        {"knockback_push", &p->knockback_push}, {"sweep_width", &p->sweep_width},
        {"warning_seconds", &p->warning_seconds}, {"safe_distance", &p->safe_distance},
        {"spawner_count", &p->spawner_count},
        {"horde_share", &p->horde_share}, {"two_boss_health", &p->two_boss_health},
        {"weapon_share", &p->weapon_share}, {"same_weapon", &p->same_weapon}, {"same_class", &p->same_class},
        {"same_weapon_each", &p->same_weapon_each}, {"same_class_each", &p->same_class_each}, {"each_most", &p->each_most},
        {"same_weapon_early", &p->same_weapon_early}, {"same_class_early", &p->same_class_early},
        {"two_weapons_until", &p->two_weapons_until}, {"one_weapon_until", &p->one_weapon_until}, {"tag_chance", &p->tag_chance},
        {"blue_first", &p->tier_first[0]}, {"blue_gain", &p->tier_gain[0]}, {"blue_most", &p->tier_most[0]},
        {"purple_first", &p->tier_first[1]}, {"purple_gain", &p->tier_gain[1]}, {"purple_most", &p->tier_most[1]},
        {"red_first", &p->tier_first[2]}, {"red_gain", &p->tier_gain[2]}, {"red_most", &p->tier_most[2]},
        {"zone_slow", &p->zone_slow}, {"bot_slow", &p->bot_slow}, {"slow_fades", &p->slow_fades},
        {"fog_light", &p->fog_light}, {"fog_light_last", &p->fog_light_last}, {"zone_slow_radius", &p->zone_slow_radius},
        {"burn_seconds", &p->burn_seconds}, {"mine_radius", &p->mine_radius}, {"blast_radius", &p->blast_radius},
        {"ground_detail", &p->ground_detail}, {"far_zoom", &p->far_zoom}, {"least_cooldown", &p->least_cooldown}, {"drops_fall_from", &p->drops_fall_from},
        {"drops_fall", &p->drops_fall}, {"least_drop_chance", &p->least_drop_chance}, {"horde_drops", &p->horde_drops},
        {"most_on_ground", &p->most_on_ground}, {"most_built", &p->most_built}, {"turret_luck", &p->turret_luck},
        {"bans", &p->bans}, {"endless_harvesting", &p->endless_harvesting}, {"volume", &p->volume}, {"music_volume", &p->music_volume}};
    set_field(line, fields, COUNT(fields));
}

static void read_weapon_field(Weapon *w, Line *line) {
    const Field fields[] = {
        {"cooldown", &w->cooldown}, {"damage", &w->damage}, {"accuracy", &w->accuracy},
        {"crit_chance", &w->crit_chance}, {"crit_damage", &w->crit_damage}, {"min_range", &w->min_range},
        {"max_range", &w->max_range}, {"knockback", &w->knockback}, {"lifesteal", &w->lifesteal},
        {"recoil", &w->recoil}, {"recoil_duration", &w->recoil_time}, {"nb_projectiles", &w->shots},
        {"projectile_spread", &w->shot_spread}, {"piercing", &w->piercing},
        {"piercing_dmg_reduction", &w->piercing_loss}, {"bounce", &w->bounce},
        {"bounce_dmg_reduction", &w->bounce_loss}, {"projectile_speed", &w->bullet_speed},
        {"loudness", &w->loudness},
        {"additional_cooldown_every_x_shots", &w->reload_every}, {"additional_cooldown_multiplier", &w->reload_factor},
        {"hit_radius", &w->hit_radius}, {"slow_radius", &w->slow_radius}, {"beam", &w->beam}, {"beam_time", &w->beam_time},
        {"knockback_piercing", &w->knock_through}, {"press_length", &w->press_length},
        {"press_radius", &w->press_radius}, {"hits_trees", &w->hits_trees}, {"alternates", &w->alternates}, {"never_bounces", &w->never_bounces}, {"hits_twice", &w->hits_twice}, {"faster_with_range", &w->faster_with_range}, {"burn_time", &w->burn_time}, {"bounce_on_crit", &w->bounce_on_crit}, {"pierce_on_crit", &w->pierce_on_crit},
        {"stacks", &w->stacks}, {"unhurt_damage", &w->unhurt_damage}, {"unhurt_every", &w->unhurt_every}};
    set_field(line, fields, COUNT(fields));
}

static void read_enemy_field(EnemyKind *e, Line *line) {
    const Field fields[] = {
        {"health", &e->health}, {"health_increase_each_wave", &e->health_per_wave}, {"speed", &e->speed},
        {"speed_randomization", &e->speed_spread}, {"damage", &e->damage},
        {"damage_increase_each_wave", &e->damage_per_wave}, {"value", &e->value},
        {"knockback_resistance", &e->knockback_resistance}, {"armor", &e->armor}, {"body", &e->body},
        {"base_drop_chance", &e->drop_chance}, {"item_drop_chance", &e->crate_chance},
        {"always_drop_consumables", &e->always_drops}, {"is_boss", &e->is_boss}, {"is_tree", &e->is_tree},
        {"is_flying", &e->is_flying}, {"shoot_when_hit", &e->shoot_when_hit}, {"heal", &e->heal},
        {"heal_per_wave", &e->heal_per_wave}, {"aura", &e->aura}, {"buff_every", &e->buff_every},
        {"buff_count", &e->buff_count}, {"buff_hp", &e->buff_health}, {"buff_damage", &e->buff_damage},
        {"buff_speed", &e->buff_speed}, {"hurry_every", &e->hurry_every}, {"hurry_speed", &e->hurry_speed},
        {"hurry_most", &e->hurry_most}, {"leaves_kind", &e->leaves_kind}, {"leaves_count", &e->leaves_count}, {"never_drops", &e->never_drops}, {"never_buffed", &e->never_buffed}, {"leaves_first", &e->leaves_first}, {"shots_vanish", &e->shots_vanish}, {"orbit_speed", &e->orbit_speed}, {"orbit_radius", &e->orbit_radius}, {"orbit_damage", &e->orbit_damage}, {"orbit_growth", &e->orbit_growth},
        {"hatches", &e->hatches}, {"eats", &e->eats},
        {"eats_slower", &e->eats_slower}, {"eats_health", &e->eats_health}};
    set_field(line, fields, COUNT(fields));
}

static void read_attack_field(Attack *a, Line *line) {
    const Field fields[] = {
        {"cooldown", &a->cooldown}, {"max_cd_randomization", &a->cooldown_spread}, {"min_range", &a->near},
        {"max_range", &a->far}, {"attack_anim_speed", &a->hurry}, {"projectile_speed", &a->speed},
        {"damage", &a->damage}, {"damage_increase_each_wave", &a->damage_per_wave},
        {"number_projectiles", &a->count}, {"projectile_spread", &a->spread}, {"constant_spread", &a->even},
        {"random_direction", &a->any_direction}, {"charge_duration", &a->charge_time},
        {"charge_speed", &a->charge_speed}, {"initial_cooldown", &a->first_wait}, {"area", &a->area},
        {"on_target", &a->on_target}, {"in_ring", &a->in_ring}, {"outward", &a->outward},
        {"one_direct", &a->one_direct}, {"turns_art", &a->turns_art}, {"mid_charge", &a->mid_charge}, {"with_spawn", &a->with_spawn}, {"along_move", &a->along_move}, {"from_unit", &a->from_unit}, {"spot_a", &a->spot_a}, {"spot_b", &a->spot_b}, {"from_spots", &a->from_spots},
        {"windup", &a->windup}, {"rest", &a->rest}, {"hit_radius", &a->hit_radius}, {"hurts_after", &a->hurts_after},
        {"hurts_for", &a->hurts_for}, {"long", &a->is_long}, {"ahead", &a->ahead}, {"spawns", &a->spawns}};
    set_field(line, fields, COUNT(fields));
}

/* What "w", "e", "a", "c_", "unit" and "bonus" lines belong to right now. */
typedef struct {
    Goal *goal;
    Weapon *weapon;
    EnemyKind *kind;
    Attack *attack;
    Group *group;
    Set *set;
    Wave *wave;
    Character *character;
    Perks *perks;
} Place;

static bool read_enemy_line(Pack *p, Place *now, const char *word, Line *line) {
    static const char *const moves[] = {"still", "chase", "wander", "circle", "shadow", "distance", "eat"};
    EnemyKind *e = now->kind;
    char name[16];
    if (!strcmp(word, "enemy")) {
        if (!(e = now->kind = ADD(line, p->kinds, p->kind_count))) return true;
        e->leaves_kind = -1;
        e->sprite = sprite_tag(line);
        rest(line, e->name, sizeof e->name);
        now->attack = NULL;
        return true;
    }
    if (word[0] != 'e' && word[0] != 'a') return false;
    if (strcmp(word, "a") && strcmp(word, "e") && strncmp(word, "e_", 2)) return false;
    if (!e) { line->bad = true; return true; }
    if (!strcmp(word, "e")) read_enemy_field(e, line);
    else if (!strcmp(word, "e_hurt")) e->hurt = circle(line);
    else if (!strcmp(word, "e_hit")) e->hit = circle(line);
    else if (!strcmp(word, "e_center")) e->center = vec(line);
    else if (!strcmp(word, "e_move")) {
        Behavior *b = ADD(line, e->behaviors, e->behavior_count);
        if (!b) return true;
        next_word(line, name, sizeof name);
        for (size_t i = 0; i < COUNT(moves); i++) if (!strcmp(name, moves[i])) b->move = (Move)i;
        b->range = number(line); b->range_spread = number(line); b->stays_within = yes(line);
    } else if (!strcmp(word, "e_attack")) {
        Behavior *b = e->behavior_count ? &e->behaviors[e->behavior_count - 1] : NULL;
        if (!b || !(now->attack = ADD(line, b->attacks, b->attack_count))) { line->bad = true; return true; }
        next_word(line, name, sizeof name);
        now->attack->type = !strcmp(name, "charge") ? CHARGE : !strcmp(name, "spawn") ? SPAWN : SHOOT;
        now->attack->sprite = sprite_tag(line);
        now->attack->hurry = 1;
    } else if (!strcmp(word, "e_grown")) {
        int *s = ADD(line, e->grown, e->grown_count);
        if (s) *s = sprite_tag(line);
    } else if (!strcmp(word, "e_state")) {
        if (!e->behavior_count) { line->bad = true; return true; }
        e->behaviors[e->behavior_count - 1].below_health = number(line);
        e->behaviors[e->behavior_count - 1].after_seconds = number(line);
        e->behaviors[e->behavior_count - 1].faster = number(line);
    } else if (!strcmp(word, "e_orbit")) {
        float *far = ADD(line, e->orbit, e->orbit_count);
        if (far) *far = number(line);
    } else if (!strcmp(word, "a")) {
        if (now->attack) read_attack_field(now->attack, line);
        else line->bad = true;
    }
    return true;
}

/* What something does: its bonuses, powers and description. */
static bool read_perk_line(Pack *p, Place *now, const char *word, Line *line) {
    Perks *k = now->perks;
    bool is_bonus = !strcmp(word, "bonus"), is_power = !strcmp(word, "power"), is_note = !strcmp(word, "note");
    if (!is_bonus && !is_power && !is_note && strcmp(word, "bonus_if_none")) return false;
    if (!k) { line->bad = true; return true; }
    if (is_bonus) {
        Bonus *b = ADD(line, k->bonuses, k->bonus_count);
        if (!b) return true;
        *b = bonus(line);
        b->when = whole_in(line, 0, WHEN_COUNT - 1);
        b->of = whole_in(line, 0, MAX_ITEMS - 1);
        if (b->when != PER_ITEM && b->of >= 100 + COUNTED) line->bad = true;
        b->every = number(line);
        if ((b->when == PER_STAT || b->when == PER_BASIC_STAT) && b->of < 100 && b->of >= STAT_COUNT) line->bad = true;
        if (b->when == NEW_ITEM && b->of >= STAT_COUNT) line->bad = true;
        if (b->when == BURN_KILLS && b->every < 1) line->bad = true;
        if ((b->when == PER_ITEM || b->when == SWAP_MATERIALS) && b->every < 1) line->bad = true;
        if (b->when == HALF_WAVE && (b->stat >= LEVELS || b->of >= LEVELS)) line->bad = true;
    } else if (is_power) {
        Power *w = ADD(line, k->powers, k->power_count);
        if (!w) return true;
        w->trigger = whole_in(line, 0, TRIGGER_COUNT - 1);
        w->action = whole_in(line, 0, ACTION_COUNT - 1);
        w->chance = number(line); w->amount = number(line);
        w->of = whole_in(line, 0, STAT_COUNT - 1);
        w->weapon = whole_in(line, -1, MAX_WEAPONS - 1);
    } else if (is_note) {
        Note *n = ADD(line, p->notes, p->note_count);
        if (!n) return true;
        if (!k->note_count++) k->first_note = p->note_count - 1;
        n->mood = whole_in(line, -1, 1);
        rest(line, n->text, sizeof n->text);
    } else k->if_none = bonus(line);
    return true;
}

static bool read_character_line(Pack *p, Place *now, const char *word, Line *line) {
    Character *c = now->character;
    if (!strcmp(word, "character")) {
        if (!(c = now->character = ADD(line, p->characters, p->character_count))) return true;
        c->icon = sprite_tag(line);
        c->picks = whole_in(line, 1, MAX_HELD);
        rest(line, c->name, sizeof c->name);
        now->perks = &c->perks;
        c->always = c->priced = -1;
        return true;
    }
    if (strncmp(word, "c_", 2)) return false;
    if (!c) { line->bad = true; return true; }
    int *to = NULL;
    if (!strcmp(word, "c_tag_chance")) c->tag_chance = number(line);
    else if (!strcmp(word, "c_always")) c->always = whole_in(line, 0, p->item_count - 1);
    else if (!strcmp(word, "c_price")) { c->priced = whole_in(line, 0, p->item_count - 1); c->price_change = number(line); }
    else if (!strcmp(word, "c_choice_item")) {
        int *pick = ADD(line, c->choices, c->choice_count);
        if (pick) *pick = whole_in(line, 0, p->item_count - 1);
        c->picks_items = true;
    } else if (!strcmp(word, "c_choice")) to = ADD(line, c->choices, c->choice_count);
    else if (!strcmp(word, "c_item")) to = ADD(line, c->items, c->item_count);
    else if (!strcmp(word, "c_weapon")) to = ADD(line, c->weapons, c->weapon_count);
    else if (!strcmp(word, "c_part")) to = ADD(line, c->parts, c->part_count);
    else if (!strcmp(word, "c_ban")) { if (p->item_count) c->ban[whole_in(line, 0, p->item_count - 1)] = true; }
    else if (!strcmp(word, "c_want")) { if (p->item_count) c->want[whole_in(line, 0, p->item_count - 1)] = true; }
    else if (!strcmp(word, "c_no_upgrade")) { if (p->upgrade_count) c->no_upgrade[whole_in(line, 0, p->upgrade_count - 1)] = true; }
    if (to) *to = strcmp(word, "c_part") ? whole_in(line, 0, (strcmp(word, "c_item") ? p->weapon_count : p->item_count) - 1) : sprite_tag(line);
    return true;
}

static bool read_weapon_line(Pack *p, Place *now, const char *word, Line *line) {
    Weapon *w = now->weapon;
    if (!strcmp(word, "weapon")) {
        if (!(w = now->weapon = ADD(line, p->weapons, p->weapon_count))) return true;
        w->family = whole(line); w->tier = whole_in(line, -1, 3); w->price = whole(line);
        w->better = whole_in(line, -1, MAX_WEAPONS - 1);
        w->melee = yes(line); w->sweeps = yes(line);
        w->sprite = sprite_tag(line); w->icon = sprite_tag(line); w->bullet = sprite_tag(line);
        w->empty = -1;
        w->accuracy = 1; w->crit_damage = 1; w->shots = 1;
        rest(line, w->name, sizeof w->name);
        now->perks = &w->perks;
        return true;
    }
    if (strcmp(word, "w") && strncmp(word, "w_", 2)) return false;
    if (!w) { line->bad = true; return true; }
    if (!strcmp(word, "w")) read_weapon_field(w, line);
    else if (!strcmp(word, "w_empty")) w->empty = sprite_tag(line);
    else if (!strcmp(word, "w_offset")) w->offset = vec(line);
    else if (!strcmp(word, "w_art")) w->art = vec(line);
    else if (!strcmp(word, "w_muzzle")) w->muzzle = vec(line);
    else if (!strcmp(word, "w_area")) for (int i = 0; i < 4; i++) w->area[i] = number(line);
    else if (!strcmp(word, "w_scaling")) {
        int i = w->scaling_count;
        if (i == (int)COUNT(w->scaling)) { line->bad = true; return true; }
        w->scaling[i].stat = whole_in(line, 0, STAT_COUNT - 1);
        w->scaling[i].amount = number(line);
        w->scaling_count++;
    }
    else if (!strcmp(word, "w_set")) { int *s = ADD(line, w->sets, w->set_count); if (s) *s = whole_in(line, 0, p->set_count - 1); }
    else if (!strcmp(word, "w_sound")) { int *s = ADD(line, w->sounds, w->sound_count); if (s) *s = whole_in(line, 0, MAX_SOUNDS - 1); }
    return true;
}

/* Weapons, items and characters come before the goals in the file. */
static void lock(Pack *p, const Goal *goal, Line *line) {
    int number = p->goal_count;
    if (goal->index < 0) line->bad = true;
    else if (goal->reward == AN_ITEM && goal->index < p->item_count) p->items[goal->index].goal = number;
    else if (goal->reward == A_CHARACTER && goal->index < p->character_count) p->characters[goal->index].goal = number;
    else if (goal->reward == A_WEAPON) {
        for (int i = 0; i < p->weapon_count; i++) if (p->weapons[i].family == goal->index) p->weapons[i].goal = number;
    } else line->bad = true;
}

static bool read_goal_line(Pack *p, Place *now, const char *word, Line *line) {
    if (strncmp(word, "goal", 4)) return false;
    Goal *goal = now->goal;
    if (!strcmp(word, "goal")) {
        char key[64];
        if (!(goal = now->goal = ADD(line, p->goals, p->goal_count))) return true;
        next_word(line, key, sizeof key);
        goal->key = 2166136261u;
        for (const char *k = key; *k; k++) goal->key = (goal->key ^ (uint8_t)*k) * 16777619u;
        goal->kind = whole_in(line, 0, GOAL_KINDS - 1);
        goal->first = whole(line); goal->second = whole(line);
        goal->stat = whole_in(line, 0, STAT_COUNT - 1);
        goal->target = whole_in(line, -1, (goal->kind == HAVE_ITEM ? p->item_count : p->character_count) - 1);
        if (goal->target < 0) goal->target = goal->kind == HAVE_ITEM || goal->kind == WIN_AS ? (line->bad = true, 0) : -1;
        goal->reward = whole_in(line, 0, A_CHARACTER);
        goal->index = whole(line);
        rest(line, goal->name, sizeof goal->name);
        lock(p, goal, line);
    } else if (!goal) line->bad = true;
    else if (!strcmp(word, "goal_text")) {
        if (goal->line_count < GOAL_LINES) rest(line, goal->text[goal->line_count++], NOTE_LENGTH);
        else line->bad = true;
    } else {
        int *need = ADD(line, goal->needs, goal->need_count);
        if (need) *need = whole_in(line, 0, p->item_count - 1);
    }
    return true;
}

static bool read_wave_line(Pack *p, Place *now, const char *word, Line *line) {
    if (!strcmp(word, "every_wave")) now->wave = &p->every_wave;
    else if (!strcmp(word, "horde_wave")) now->wave = &p->horde_wave;
    else if (!strcmp(word, "bait_wave")) now->wave = &p->bait_wave;
    else if (!strcmp(word, "wave")) {
        if (!(now->wave = ADD(line, p->waves, p->wave_count))) return true;
        now->wave->seconds = number(line); now->wave->limit = whole(line);
    } else if (!strcmp(word, "group")) {
        Group *g = now->group = now->wave ? ADD(line, p->groups, p->group_count) : NULL;
        if (!g) { line->bad = true; return true; }
        if (!now->wave->count++) now->wave->first = p->group_count - 1;
        g->chance = number(line); g->start = number(line); g->repeats = whole(line);
        g->interval = number(line); g->interval_step = number(line); g->interval_least = number(line);
        g->area = number(line); g->at_edge = yes(line); g->inset = number(line);
        g->least_danger = whole(line); g->most_danger = whole(line);
        g->first_wave = whole(line); g->last_wave = whole(line); g->calm_only = yes(line);
    } else if (!strcmp(word, "unit")) {
        Unit *u = now->group ? ADD(line, now->group->units, now->group->unit_count) : NULL;
        if (!u) { line->bad = true; return true; }
        u->kind = whole_in(line, 0, p->kind_count - 1);
        u->least = whole_in(line, 0, 99); u->most = whole_in(line, u->least, 99); u->chance = number(line);
    } else if (!strcmp(word, "boss")) {
        int *b = ADD(line, p->bosses, p->boss_count);
        if (b) *b = whole_in(line, 0, p->kind_count - 1);
    } else if (!strcmp(word, "elite")) {
        int *e = ADD(line, p->elites, p->elite_count);
        if (e) *e = whole_in(line, 0, p->kind_count - 1);
    } else if (!strcmp(word, "danger")) {
        Danger *d = ADD(line, p->dangers, p->danger_count);
        if (!d) return true;
        d->health = number(line); d->damage = number(line);
        d->special_waves = whole_in(line, 0, 3); d->two_bosses = yes(line);
        d->speed = number(line); d->inflation = number(line); d->fog = yes(line); d->hail = yes(line);
    } else if (!strcmp(word, "endless") || !strcmp(word, "endless_nightmare")) {
        int which = word[7] == '_';
        int *k = ADD(line, p->endless[which], p->endless_count[which]);
        if (k) *k = whole_in(line, 0, p->kind_count - 1);
    } else if (!strcmp(word, "hail")) {
        Hail *h = ADD(line, p->hails, p->hail_count);
        if (h) { h->speed = number(line); h->every = number(line); }
    } else if (!strcmp(word, "hail_row")) {
        Hail *h = p->hail_count ? &p->hails[p->hail_count - 1] : NULL;
        HailRow *r = h ? ADD(line, h->rows, h->row_count) : NULL;
        if (!r) { line->bad = true; return true; }
        r->corner = whole_in(line, 1, 9); r->at = vec(line);
        r->along = whole_in(line, 0, 2); r->apart = vec(line);
        r->slower = number(line); r->start = number(line);
        r->dir = vec(line); r->sway = vec(line); r->sway_speed = vec(line);
        r->quicker = number(line); r->stray = vec(line); r->later = number(line);
    } else return false;
    return true;
}

static void read_pet_fact(PetKind *k, Line *line) {
    const Field fields[] = {
        {"speed", &k->speed}, {"health", &k->health}, {"hit", &k->hit}, {"sees", &k->sees}, {"zone", &k->zone},
        {"leap_time", &k->leap_time}, {"leap_least", &k->leap_least}, {"hurry", &k->hurry},
        {"tree_damage", &k->tree_damage}, {"doubles", &k->doubles}, {"revive", &k->revive}};
    set_field(line, fields, COUNT(fields));
}

static void read_event(Pack *p, Line *line) {
    static const char *const events[FX_COUNT] = {"hit", "crit", "ouch", "pickup", "level", "eat"};
    char name[16];
    next_word(line, name, sizeof name);
    for (int i = 0; i < FX_COUNT; i++) {
        if (strcmp(name, events[i])) continue;
        p->events[i].loudness = number(line);
        while (line->at < line->end && p->events[i].count < 3)
            p->events[i].sounds[p->events[i].count++] = whole_in(line, 0, MAX_SOUNDS - 1);
    }
}

static void read_line(Pack *p, Place *now, Line *line) {
    char word[NAME_LENGTH];
    if (!next_word(line, word, sizeof word)) return;
    if (read_perk_line(p, now, word, line) || read_character_line(p, now, word, line) ||
        read_weapon_line(p, now, word, line) || read_enemy_line(p, now, word, line) ||
        read_wave_line(p, now, word, line) || read_goal_line(p, now, word, line)) return;

    if (!strcmp(word, "setting")) read_setting(p, line);
    else if (!strcmp(word, "item") || !strcmp(word, "upgrade")) {
        Item *item = word[0] == 'i' ? ADD(line, p->items, p->item_count) : ADD(line, p->upgrades, p->upgrade_count);
        if (!item) return;
        item->tier = whole_in(line, 0, 3); item->price = whole(line); item->most = whole(line);
        item->icon = sprite_tag(line);
        rest(line, item->name, sizeof item->name);
        now->perks = &item->perks;
    } else if (!strcmp(word, "set")) {
        if ((now->set = ADD(line, p->sets, p->set_count))) rest(line, now->set->name, sizeof now->set->name);
    } else if (!strcmp(word, "set_bonus")) {
        if (!now->set || now->set->step_count >= (int)COUNT(now->set->steps)) { line->bad = true; return; }
        now->set->steps[now->set->step_count].need = whole_in(line, 1, MAX_HELD);
        now->set->steps[now->set->step_count++].bonus = bonus(line);
    } else if (!strcmp(word, "sharp")) {
        Sprite *s = p->sprite_count ? &p->sprites[p->sprite_count - 1] : NULL;
        if (!s) { line->bad = true; return; }
        s->sheet = whole_in(line, 0, MAX_SHEETS - 1);
        s->sharp_x = whole_in(line, 0, p->texture_size); s->sharp_y = whole_in(line, 0, p->texture_size);
        s->sharp_w = whole_in(line, 1, p->texture_size); s->sharp_h = whole_in(line, 1, p->texture_size);
    } else if (!strcmp(word, "sprite")) {
        Sprite *s = ADD(line, p->sprites, p->sprite_count);
        if (!s) return;
        next_word(line, s->name, sizeof s->name);
        s->x = whole(line); s->y = whole(line); s->w = whole(line); s->h = whole(line);
        s->off_x = number(line); s->off_y = number(line); s->width = number(line); s->height = number(line);
    } else if (!strcmp(word, "sound")) {
        Sound *s = ADD(line, p->sounds, p->sound_count);
        if (s) { s->at = (uint32_t)whole_in(line, 0, 1 << 24); s->length = (uint32_t)whole_in(line, 1, 1 << 20); }
    } else if (!strcmp(word, "sound_rate")) p->sound_rate = whole_in(line, 4000, 48000);
    else if (!strcmp(word, "event")) read_event(p, line);
    else if (!strcmp(word, "stat_name")) {
        int i = whole_in(line, 0, STAT_COUNT - 1);
        rest(line, p->stat_names[i], NAME_LENGTH);
    } else if (!strcmp(word, "zone")) {
        p->zone_w = number(line); p->zone_h = number(line);
        rest(line, p->zone_name, sizeof p->zone_name);
    } else if (!strcmp(word, "ground")) {
        if (p->ground_count == MAX_GROUNDS) { line->bad = true; return; }
        int n = p->ground_count++;
        p->grounds[n].first = whole_in(line, 0, MAX_SPRITES); p->grounds[n].count = whole_in(line, 1, 64);
        color(line, p->grounds[n].color); color(line, p->grounds[n].edge);
    }
    else if (!strcmp(word, "material_color")) color(line, p->material_color);
    else if (!strcmp(word, "warning_color")) color(line, p->warning_color);
    else if (!strcmp(word, "orbit_art")) p->spr_orbit = sprite_tag(line);
    else if (!strcmp(word, "pet")) { int n = whole_in(line, 0, PET_TYPES - 1); p->pets[n].sprite = sprite_tag(line); }
    else if (!strcmp(word, "pet_fact")) read_pet_fact(&p->pets[whole_in(line, 0, PET_TYPES - 1)], line);
    else if (!strcmp(word, "fruit_heal")) { p->fruit_heal = number(line); p->crate_heal = number(line); p->red_crate_heal = number(line); }
    else if (!strcmp(word, "looter")) p->looter = whole_in(line, 0, p->kind_count - 1);
    else if (!strcmp(word, "player_speed")) p->player_speed = number(line);
    else if (!strcmp(word, "player_body")) p->player_body = number(line);
    else if (!strcmp(word, "player_hurt")) p->player_hurt = circle(line);
    else if (!strcmp(word, "player_pickup")) { p->attract_radius = number(line); p->touch_radius = number(line); }
    else if (!strcmp(word, "player_center")) p->player_center = vec(line);
    else if (!strcmp(word, "hold")) {
        int count = whole_in(line, 1, BASE_SLOTS), slot = whole_in(line, 1, BASE_SLOTS);
        p->holds[count - 1][slot - 1] = vec(line);
    } else if (!strcmp(word, "player_leg")) {
        Leg *leg = ADD(line, p->legs, p->leg_count);
        if (leg) { leg->sprite = sprite_tag(line); leg->joint = vec(line); leg->art = vec(line); }
    }
    /* Unknown words are skipped, so newer packs can add facts. */
}

static int find_sprite(const Pack *p, const char *name) {
    for (int i = 0; i < p->sprite_count; i++)
        if (!strcmp(p->sprites[i].name, name)) return i;
    return -1;
}

/* Swaps a remembered tag for the sprite's real place. False if it's missing. */
static bool settle(const Pack *p, int *tag, bool needed) {
    char name[16];
    if (*tag < 0) return !needed;
    snprintf(name, sizeof name, "%c%d", *tag >= 10000 ? 'i' : 'a', *tag % 10000);
    return (*tag = find_sprite(p, name)) >= 0;
}

static bool settle_sprites(Pack *p) {
    bool ok = true;
    for (int i = 0; i < p->character_count; i++) {
        Character *c = &p->characters[i];
        ok &= settle(p, &c->icon, true);
        for (int n = 0; n < c->part_count; n++) ok &= settle(p, &c->parts[n], true);
    }
    for (int i = 0; i < p->leg_count; i++) ok &= settle(p, &p->legs[i].sprite, true);
    for (int i = 0; i < p->item_count; i++) ok &= settle(p, &p->items[i].icon, true);
    for (int i = 0; i < p->upgrade_count; i++) ok &= settle(p, &p->upgrades[i].icon, true);
    for (int i = 0; i < p->weapon_count; i++) {
        Weapon *w = &p->weapons[i];
        ok &= settle(p, &w->sprite, w->family >= 0) & settle(p, &w->icon, w->family >= 0) & settle(p, &w->bullet, !w->melee) & settle(p, &w->empty, false);
    }
    for (int i = 0; i < p->kind_count; i++) {
        EnemyKind *e = &p->kinds[i];
        ok &= settle(p, &e->sprite, true);
        for (int n = 0; n < e->grown_count; n++) ok &= settle(p, &e->grown[n], true);
        for (int b = 0; b < e->behavior_count; b++)
            for (int a = 0; a < e->behaviors[b].attack_count; a++)
                ok &= settle(p, &e->behaviors[b].attacks[a].sprite, e->behaviors[b].attacks[a].type == SHOOT);
    }
    int first = find_sprite(p, "ground_0");
    ok &= first >= 0;
    for (int i = 0; i < p->ground_count; i++) {
        p->grounds[i].first += first;
        ok &= p->grounds[i].first + p->grounds[i].count <= p->sprite_count;
    }
    ok &= (p->spr_material = find_sprite(p, "material")) >= 0;
    ok &= (p->spr_material_icon = find_sprite(p, "material_icon")) >= 0;
    ok &= (p->spr_warning = find_sprite(p, "warning")) >= 0;
    ok &= (p->spr_fruit = find_sprite(p, "fruit")) >= 0;
    ok &= (p->spr_crate = find_sprite(p, "crate")) >= 0;
    ok &= settle(p, &p->spr_orbit, false);
    for (int i = 0; i < PET_TYPES; i++) ok &= settle(p, &p->pets[i].sprite, false);
    p->spr_hail = find_sprite(p, "hail");
    if (p->spr_hail < 0) p->hail_count = 0;
    for (int i = 0; i < p->hail_count; i++) ok &= p->hails[i].speed > 0 && p->hails[i].every > 0;
    for (int i = 0; i < p->sprite_count; i++) {
        const Sprite *s = &p->sprites[i];
        ok &= s->x >= 0 && s->y >= 0 && s->w > 0 && s->h > 0 && s->w <= p->texture_size && s->h <= p->texture_size &&
              s->x <= p->texture_size - s->w && s->y <= p->texture_size - s->h;
    }
    return ok;
}

static bool perks_make_sense(const Pack *p, const Perks *k) {
    bool ok = true;
    for (int i = 0; i < k->power_count; i++) {
        const Power *w = &k->powers[i];
        bool armed = w->weapon >= 0 && w->weapon < p->weapon_count, on_weapon = w->trigger == ON_STRIKE;
        ok &= w->weapon < p->weapon_count;
        if (w->action == DO_SHOOT || w->action == DO_SLOW_SHOT || w->action == DO_BURN) ok &= armed;
        if (w->action == DO_EXPLODE) ok &= armed || on_weapon;
        if (w->action == DO_PET || w->action == DO_PET_ARMS) {
            ok &= w->of < PET_TYPES && w->trigger == AT_START && (w->action == DO_PET || armed);
            if (ok) ok &= p->pets[w->of].sprite >= 0 && (w->of >= DOC_MOTH || w->action == DO_PET_ARMS || armed);
        }
        if (w->action >= DO_TURRET && w->action <= DO_MEDIC) ok &= armed && p->weapons[w->weapon].sprite >= 0;
        if (w->trigger == EVERY || w->trigger == KILLS) ok &= w->chance > 0;
        ok &= w->amount >= -10000 && w->amount <= 10000;
    }
    for (int i = 0; i < k->bonus_count; i++) ok &= k->bonuses[i].when != TIMED || k->bonuses[i].every > 0;
    return ok;
}

static bool numbers_make_sense(const Pack *p) {
    bool ok = p->scale > 0 && p->zone_w >= 200 && p->zone_h >= 200 && p->ground_count > 0 && p->wave_count > 0 &&
              p->weapon_count > 0 && p->item_count > 0 && p->upgrade_count >= 4 && p->player_speed > 0 &&
              p->turn_speed > 0 && p->danger_count > 0 && p->safe_full_share > 0 &&
              p->character_count > 0 && p->burn_seconds > 0.05f;
    for (int i = 0; i < p->weapon_count; i++) {
        const Weapon *w = &p->weapons[i];
        ok &= w->cooldown > 0 && w->better < p->weapon_count && (w->melee || w->tier < 0 || w->bullet_speed > 0) && w->shots <= 64;
        for (int s = 0; s < w->sound_count; s++) ok &= w->sounds[s] < p->sound_count;
    }
    for (int i = 0; i < p->weapon_count; i++) ok &= perks_make_sense(p, &p->weapons[i].perks);
    for (int i = 0; i < p->item_count; i++) ok &= perks_make_sense(p, &p->items[i].perks);
    for (int i = 0; i < p->character_count; i++) ok &= perks_make_sense(p, &p->characters[i].perks);
    for (int i = 0; i < p->kind_count; i++) {
        const EnemyKind *e = &p->kinds[i];
        ok &= e->behavior_count > 0 && e->leaves_kind < (float)p->kind_count && e->leaves_kind >= -1;
        for (int b = 0; b < e->behavior_count; b++)
            for (int a = 0; a < e->behaviors[b].attack_count; a++) {
                const Attack *attack = &e->behaviors[b].attacks[a];
                ok &= attack->hurry > 0 && attack->count >= 0 && attack->count <= 100;
                ok &= attack->spawns >= 0 && attack->spawns < (float)p->kind_count;
            }
    }
    for (int i = 0; i < p->wave_count; i++) ok &= p->waves[i].seconds > 0 && p->waves[i].count <= MAX_GROUPS;
    for (int i = 0; i < p->sound_count; i++)
        ok &= (size_t)p->sounds[i].at + (size_t)p->sounds[i].length * 2 <= p->sound_bytes && p->sound_rate > 0;
    for (int i = 0; i < FX_COUNT; i++)
        for (int s = 0; s < p->events[i].count; s++) ok &= p->events[i].sounds[s] < p->sound_count;
    bool guns = false, someone = false;
    for (int i = 0; i < p->character_count; i++) someone |= !p->characters[i].goal;
    for (int i = 0; i < p->weapon_count; i++) guns |= p->weapons[i].tier == 0;
    return ok && guns && someone;
}

static bool fail(char *out, size_t size, const char *format, ...) {
    va_list args;
    va_start(args, format);
    vsnprintf(out, size, format, args);
    va_end(args);
    return false;
}

static uint32_t read_u32(const uint8_t *b) {
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

bool pack_read(Pack *p, const uint8_t *file, size_t size, char *problem, size_t room) {
    const size_t header = 24;
    Place now;
    memset(p, 0, sizeof *p);
    memset(&now, 0, sizeof now);
    p->spr_orbit = -1;
    p->looter = -1;
    for (int i = 0; i < PET_TYPES; i++) p->pets[i].sprite = -1;
    if (size < header || memcmp(file, "SPUD", 4)) return fail(problem, room, "data.pak is not a data pack.");
    if (read_u32(file + 4) != VERSION)
        return fail(problem, room, "data.pak and spud.3dsx don't match. Copy both again.");
    uint32_t text = read_u32(file + 8), side = read_u32(file + 12), bytes = read_u32(file + 16), sound = read_u32(file + 20);
    if (side < 8 || side > 1024 || (side & (side - 1)) || bytes != side * side * 4 ||
        text > size || sound > size || (uint64_t)header + text + bytes + sound != size)
        return fail(problem, room, "data.pak is cut short. Copy it again.");
    p->texture_size = (int)side;
    p->texture = file + header + text;
    p->texture_bytes = bytes;
    p->sound_data = p->texture + bytes;
    p->sound_bytes = sound;

    const char *at = (const char *)file + header, *end = at + text;
    p->mark = 2166136261u;
    for (const char *c = at; c < end; c++) p->mark = (p->mark ^ (uint8_t)*c) * 16777619u;
    for (int row = 1; at < end; row++) {
        const char *stop = memchr(at, '\n', (size_t)(end - at));
        if (!stop) stop = end;
        Line line = {at, stop, false};
        read_line(p, &now, &line);
        if (line.bad) return fail(problem, room, "data.pak has a bad line (%d).", row);
        at = stop + 1;
    }
    if (!settle_sprites(p)) return fail(problem, room, "data.pak is missing some art. Run build.sh again.");
    if (!numbers_make_sense(p)) return fail(problem, room, "data.pak is missing some numbers. Run build.sh again.");
    return true;
}
