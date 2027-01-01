/* Menus: the shop, level-ups, crates, and the panels around the fight. */
#include "view.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"

static const Color WHITE = {255, 255, 255, 255}, INK = {18, 16, 22, 255}, SOFT = {190, 184, 200, 255};
static const Color GREEN = {118, 255, 118, 255}, RED = {255, 100, 100, 255}, GOLD = {255, 214, 84, 255};
static const Color PANEL = {38, 34, 46, 255}, SHADOWED = {92, 88, 106, 255}, GO = {44, 110, 60, 255}, DIM = {110, 104, 122, 255};
/* common, blue, purple, red */
static const Color TIERS[4] = {{200, 200, 206, 255}, {104, 172, 255, 255}, {190, 122, 255, 255}, {255, 92, 92, 255}};
static const Color CARDS[4] = {{52, 48, 60, 255}, {34, 52, 82, 255}, {56, 38, 84, 255}, {82, 34, 40, 255}};
static const char *const TIER_NAMES[4] = {"Tier 1", "Tier 2", "Tier 3", "Tier 4"};

static void frame(Box b, Color fill, bool chosen) {
    if (chosen) gfx_rect(b.x - 2, b.y - 2, b.w + 4, b.h + 4, GOLD);
    gfx_rect(b.x, b.y, b.w, b.h, fill);
}

static void picture(const Pack *p, int sprite, float x, float y, float size) {
    gfx_sprite(&p->sprites[sprite], x, y, size, size, 0, WHITE);
}

/* Locked things only show their shape. */
static void shape(const Pack *p, int sprite, float x, float y, float size) {
    gfx_sprite(&p->sprites[sprite], x, y, size, size, 0, (Color){0, 0, 0, 255});
}

static void money(const Pack *p, float x, float y, int amount, bool enough) {
    char text[16];
    Color tint = {p->material_color[0], p->material_color[1], p->material_color[2], 255};
    gfx_sprite(&p->sprites[p->spr_material_icon], x, y + 7, 0.75f, 0.75f, 0, tint);
    snprintf(text, sizeof text, "%d", amount);
    gfx_text(x + 10, y, 0.45f, LEFT, enough ? WHITE : RED, text);
}

/* What some characters pay with: Max HP instead of materials. */
static void cost(const Run *run, float x, float y, int amount) {
    char text[16];
    if (run->stats[HP_SHOP] <= 0) { money(run->pack, x, y, amount, run_affords(run, amount)); return; }
    snprintf(text, sizeof text, "%d HP", amount);
    gfx_text(x - 6, y, 0.45f, LEFT, run_affords(run, amount) ? GREEN : RED, text);
}

static int choice_icon(const Pack *p, const Character *c, int choice) { return c->picks_items ? p->items[choice].icon : p->weapons[choice].icon; }

/* Makes a menu picture fit its box. */
static float fit(Box b) { return fminf(1.1f, fminf(b.w, b.h) / 36); }

/* ---- words ----------------------------------------------------------------- */

static void bonus_line(const Pack *p, const Bonus *b, float x, float y, float size) {
    char text[64];
    const char *name = p->stat_names[b->stat];
    bool percent = name[0] == '%';          /* "% Speed" reads better as "+3% Speed" */
    snprintf(text, sizeof text, percent ? "%+d%s" : "%+d %s", (int)b->amount, name);
    gfx_text(x, y, size, LEFT, b->amount >= 0 ? GREEN : RED, text);
}

/* Plain stat changes, then everything else in the game's own words. */
static float perk_lines(const Pack *p, const Perks *k, const char *reload, float x, float y, float size) {
    float step = size * 31;
    for (int i = 0; i < k->bonus_count; i++)
        if (k->bonuses[i].when == ALWAYS && k->bonuses[i].stat < LEVELS) { bonus_line(p, &k->bonuses[i], x, y, size); y += step; }
    for (int i = 0; i < k->note_count; i++, y += step) {
        const Note *n = &p->notes[k->first_note + i];
        /* The reload time depends on your stats, so its place in the text is still open. */
        const char *text = n->text, *open = strstr(text, "{0}");
        char filled[NOTE_LENGTH + 16];
        if (open) { snprintf(filled, sizeof filled, "%.*s%s%s", (int)(open - text), text, reload, open + 3); text = filled; }
        gfx_text(x, y, size - 0.03f, LEFT, n->mood > 0 ? GREEN : n->mood < 0 ? RED : WHITE, text);
    }
    return y;
}

static float item_details(const Pack *p, const Item *item, float x, float y) { return perk_lines(p, &item->perks, "", x, y, 0.45f); }

static float line_step = 14;
static float fact(float x, float y, const char *name, const char *value, Color color) {
    gfx_text(x, y, 0.44f, LEFT, SOFT, name);
    gfx_text(x + 76, y, 0.44f, LEFT, color, value);
    return y + line_step;
}

static float weapon_details(const Run *run, const Weapon *w, float x, float y) {
    const Pack *p = run->pack;
    /* Weapons with a lot to say get their lines closer together, to stay above the one at the bottom. */
    int notes = w->perks.note_count, facts = 4 + w->scaling_count + (w->knockback > 0) + (w->piercing > 0) + (w->bounce > 0) + (w->lifesteal > 0) + (w->set_count > 0);
    for (int i = 0; i < w->perks.bonus_count; i++) notes += w->perks.bonuses[i].when == ALWAYS && w->perks.bonuses[i].stat < LEVELS;
    line_step = fminf(14, (163 - 13 * (float)notes) / (float)facts);
    char text[96];
    int damage = run_weapon_damage(run, w), shots = run_weapon_shots(run, w);
    snprintf(text, sizeof text, !w->melee && shots > 1 ? "%d x%d" : "%d", damage, shots);
    y = fact(x, y, "Damage", text, damage > (int)w->damage ? GREEN : damage < (int)w->damage ? RED : WHITE);
    for (int i = 0; i < w->scaling_count; i++) {
        const char *stat = p->stat_names[w->scaling[i].stat];
        snprintf(text, sizeof text, "%d%% %s", (int)roundf(w->scaling[i].amount * 100), stat + strspn(stat, "% "));
        y = fact(x, y, i ? "" : "Grows with", text, SOFT);
    }
    snprintf(text, sizeof text, "x%.4g (%d%% chance)", (double)w->crit_damage, (int)roundf(run_weapon_crit(run, w) * 100));
    y = fact(x, y, "Critical", text, WHITE);
    snprintf(text, sizeof text, "%.2fs", (double)run_weapon_seconds(run, w));
    y = fact(x, y, "Cooldown", text, WHITE);
    snprintf(text, sizeof text, "%d (%s)", (int)run_weapon_range(run, w), w->melee ? "melee" : "ranged");
    y = fact(x, y, "Range", text, WHITE);
    if (w->knockback > 0) { snprintf(text, sizeof text, "%d", (int)w->knockback); y = fact(x, y, "Knockback", text, WHITE); }
    if (w->piercing > 0) { snprintf(text, sizeof text, "%d", (int)w->piercing); y = fact(x, y, "Piercing", text, WHITE); }
    if (w->bounce > 0) { snprintf(text, sizeof text, "%d", (int)w->bounce); y = fact(x, y, "Bounces", text, WHITE); }
    if (w->lifesteal > 0) { snprintf(text, sizeof text, "%d%%", (int)roundf(w->lifesteal * 100)); y = fact(x, y, "Life steal", text, WHITE); }
    text[0] = 0;
    for (int i = 0; i < w->set_count; i++) {
        size_t used = strlen(text);
        snprintf(text + used, sizeof text - used, "%s%s", i ? ", " : "", p->sets[w->sets[i]].name);
    }
    if (w->set_count) y = fact(x, y, "Class", text, GOLD);
    snprintf(text, sizeof text, "%.2fs", (double)run_reload_seconds(run, w));
    y = perk_lines(p, &w->perks, text, x, y + 2, 0.42f);
    return y;
}

static void heading(const Pack *p, int icon, const char *name, int tier, float x, float y) {
    picture(p, icon, x + 18, y + 18, 1);
    gfx_text(x + 40, y + 2, 0.58f, LEFT, tier < 0 ? WHITE : TIERS[tier], name);
    if (tier >= 0) gfx_text(x + 40, y + 20, 0.42f, LEFT, SOFT, TIER_NAMES[tier]);
}

static void stats_panel(const Run *run, float x, float y, float step) {
    char text[16];
    snprintf(text, sizeof text, "%d", run->level);
    gfx_text(x, y, 0.44f, LEFT, GOLD, "Level");
    gfx_text(x + 134, y, 0.44f, RIGHT, GOLD, text);
    for (int i = 0; i < LEVELS; i++) {
        int value = i == MAX_HP ? run_max_hp(run) : (int)run->stats[i];
        y += step;
        snprintf(text, sizeof text, "%d", value);
        gfx_text(x, y, 0.42f, LEFT, SOFT, run->pack->stat_names[i]);
        gfx_text(x + 134, y, 0.42f, RIGHT, value > 0 ? GREEN : value < 0 ? RED : WHITE, text);
    }
}

/* ---- top screen --------------------------------------------------------------- */

static void banner(const char *title, Color color, const char *line, const char *hint) {
    gfx_rect(0, 78, TOP_W, 92, (Color){18, 16, 22, 215});
    gfx_text(TOP_W / 2, 84, 1.0f, CENTER, color, title);
    gfx_text(TOP_W / 2, 118, 0.55f, CENTER, WHITE, line);
    gfx_text(TOP_W / 2, 144, 0.5f, CENTER, SOFT, hint);
}

static void menu_top(const App *app) {
    gfx_rect(0, 0, TOP_W, SCREEN_H, INK);
    gfx_rect(4, 4, 146, 232, PANEL);
    gfx_rect(154, 4, 242, 232, PANEL);
    stats_panel(&app->run, 10, 6, 13.4f);
}

static void hint(const char *text) { gfx_text(162, 220, 0.42f, LEFT, GOLD, text); }

static void next_wave_top(const Run *run, float x) {
    const Pack *p = run->pack;
    int wave = run_next_wave(run), after = wave - p->wave_count, usual = run_usual_wave(run, wave), special = run_special(run, wave);
    int kinds[4], elites = run_elites(run, wave, kinds, 4);
    char text[96];
    float y = 54;
    snprintf(text, sizeof text, "On to wave %d", wave);
    gfx_text(x, 12, 0.6f, LEFT, WHITE, text);
    snprintf(text, sizeof text, "%d seconds", (int)run_wave_seconds(run, wave));
    gfx_text(x, 36, 0.46f, LEFT, SOFT, text);
    if (after == 0 || (after > 0 && after % 10 == 0)) {
        gfx_text(x, y, 0.5f, LEFT, RED, after > 0 || p->dangers[run->danger].two_bosses ? "Two bosses are waiting!" : "The boss is waiting!");
        y += 18;
    }
    if (special >= 0 && run->horde[special] && after < 0) { gfx_text(x, y, 0.5f, LEFT, RED, "A horde is coming!"); y += 18; }
    for (int i = 0; i < elites; i++, y += 18) {
        snprintf(text, sizeof text, "Elite: %s", p->kinds[kinds[i]].name);
        gfx_text(x, y, 0.5f, LEFT, RED, text);
    }
    if (run->fog >> usual & 1) { gfx_text(x, y, 0.48f, LEFT, GOLD, "Fog hides most of the map"); y += 18; }
    if (run->hail >> usual & 1) { gfx_text(x, y, 0.48f, LEFT, GOLD, "Shots fly across the map"); y += 18; }
    if (after > 0) {
        float e = run_endless(run, wave);
        snprintf(text, sizeof text, "Enemies: +%d%% health, +%d%% damage", (int)(225 * e), (int)(100 * e));
        gfx_text(x, y, 0.44f, LEFT, SOFT, text);
    }
}

static void shop_top(const App *app) {
    const Run *run = &app->run;
    const Pack *p = app->pack;
    const float x = 162;
    char text[96];
    menu_top(app);
    int at = app->cursor;
    if (at < ON_WEAPON) {
        const Offer *o = &run->offers[at];
        if (o->index < 0 || o->sold) { gfx_text(x, 12, 0.5f, LEFT, DIM, o->sold ? "Sold" : "Nothing here"); return; }
        if (o->weapon) {
            const Weapon *w = &p->weapons[o->index];
            heading(p, w->icon, w->name, w->tier, x, 8);
            weapon_details(run, w, x, 50);
        } else {
            const Item *item = &p->items[o->index];
            heading(p, item->icon, item->name, item->tier, x, 8);
            float y = item_details(p, item, x, 50);
            if (item->most > 0) { snprintf(text, sizeof text, "You have %d (max %d)", run->owned[o->index], item->most); gfx_text(x, y + 6, 0.42f, LEFT, SOFT, text); }
        }
        const char *deal = run_can_buy(run, at) ? "A: buy" : !run_affords(run, o->price) ? run->stats[HP_SHOP] > 0 ? "Not enough HP" : "Too expensive" : "Hands are full";
        int used = snprintf(text, sizeof text, "%s   Y: %s", deal, o->locked ? "unlock" : "lock");
        if (run_can_ban(run, at)) snprintf(text + used, sizeof text - (size_t)used, "   X: ban (%d left)", run->bans);
        hint(text);
    } else if (at < ON_REROLL) {
        int slot = at - ON_WEAPON;
        const Weapon *w = &p->weapons[run->weapons[slot]];
        heading(p, w->icon, w->name, w->tier, x, 8);
        weapon_details(run, w, x, 50);
        bool combine = run_combine_partner(run, slot) >= 0;
        if (run->weapon_count > 1) snprintf(text, sizeof text, "%sX: recycle for %d", combine ? "A: combine    " : "", run_recycle_value(run, slot));
        else snprintf(text, sizeof text, "Your only weapon");
        hint(text);
    } else if (at == ON_REROLL) {
        gfx_text(x, 12, 0.6f, LEFT, WHITE, "Reroll");
        gfx_text(x, 36, 0.46f, LEFT, SOFT, "Swap the offers for new ones.");
        gfx_text(x, 52, 0.46f, LEFT, SOFT, "Locked offers stay.");
        hint("A: reroll");
    } else {
        next_wave_top(run, x);
        if (app->coop.on && !app->coop.host) hint("A: go");
        else if (run_next_wave(run) <= p->wave_count) hint(run->endless ? "A: go    X: endless is on" : app_endless_open(app, run->danger) ? "A: go    X: endless is off" : "A: go");
        else hint("A: go");
    }
}

/* ---- playing together ------------------------------------------------------ */

static void coop_menu_bottom(const App *app) {
    static const char *const names[] = {"Host a game", "Join a game", "Back"};
    gfx_text(BOTTOM_W / 2, 6, 0.65f, CENTER, WHITE, "Play together");
    gfx_text(BOTTOM_W / 2, 32, 0.45f, CENTER, SOFT, "With one other 3DS close by. One of you hosts, the");
    gfx_text(BOTTOM_W / 2, 47, 0.45f, CENTER, SOFT, "other joins. Both need the same Spud and data.pak.");
    if (app->lost) gfx_text(BOTTOM_W / 2, 74, 0.46f, CENTER, RED, app->lost);
    else gfx_text(BOTTOM_W / 2, 74, 0.46f, CENTER, SOFT, "These runs can't be saved and continued later.");
    for (int i = 0; i < COOP_PLACES; i++) {
        Box b = app_unlock_box(app, i);
        frame(b, i == ON_HOST ? GO : i == ON_JOIN ? CARDS[1] : PANEL, app->cursor == i);
        gfx_text(BOTTOM_W / 2, b.y + 9, 0.6f, CENTER, WHITE, names[i]);
    }
}

/* What you're waiting for, or what went wrong. */
static void coop_message(const App *app) {
    const Coop *c = &app->coop;
    const char *title = "Waiting for other player", *line = "", *help = "SELECT: leave";
    if (app->screen == COOP_LOOK) {
        title = c->host ? "Waiting for the other 3DS..." : "Looking for the other 3DS...";
        line = c->host ? "Choose \"Join a game\" on it" : "Choose \"Host a game\" on it";
        help = "Hold B: stop";
    } else if (app->screen == COOP_LOST) {
        title = "Co-op ended";
        line = app->lost ? app->lost : "";
        help = app->playing ? "A: finish this run alone    B: menu" : "A: menu";
    } else if (!app->playing) line = c->host || c->place == READY ? "to choose a character" : "to choose a character and the Danger level";
    else line = c->place == CHOSEN ? "to finish leveling up" : "to finish shopping";
    gfx_rect(8, 60, 304, 116, PANEL);
    gfx_text(BOTTOM_W / 2, 74, 0.62f, CENTER, app->screen == COOP_LOST ? RED : WHITE, title);
    gfx_text(BOTTOM_W / 2, 104, 0.5f, CENTER, SOFT, line);
    gfx_text(BOTTOM_W / 2, 148, 0.48f, CENTER, GOLD, help);
}

/* What you touched during a fight, over the paused game. */
static void looking_top(const App *app) {
    const Run *run = &app->run;
    const Pack *p = app->pack;
    char text[48];
    gfx_rect(0, 0, TOP_W, SCREEN_H, (Color){18, 16, 22, 150});
    gfx_rect(77, 4, 246, 232, INK);
    gfx_rect(79, 6, 242, 228, PANEL);
    if (app->looking < MAX_HELD) {
        const Weapon *w = &p->weapons[run->weapons[app->looking]];
        heading(p, w->icon, w->name, w->tier, 87, 10);
        weapon_details(run, w, 87, 52);
    } else {
        const Item *item = &p->items[app->looking - MAX_HELD];
        heading(p, item->icon, item->name, item->tier, 87, 10);
        float y = item_details(p, item, 87, 52);
        snprintf(text, sizeof text, item->most > 0 ? "You have %d (max %d)" : "You have %d", run->owned[app->looking - MAX_HELD], item->most);
        gfx_text(87, y + 6, 0.42f, LEFT, SOFT, text);
    }
    gfx_text(87, 218, 0.42f, LEFT, GOLD, "Paused. Touch it again or press A to play");
}

/* ---- things to unlock --------------------------------------------------------- */

static float how_to_unlock(const App *app, int goal, float x, float y) {
    const Goal *g = &app->pack->goals[goal];
    int have, need;
    char text[48];
    gfx_text(x, y, 0.5f, LEFT, GOLD, g->name);
    y += 20;
    for (int i = 0; i < g->line_count; i++, y += 15) gfx_text(x, y, 0.45f, LEFT, WHITE, g->text[i]);
    if (goals_done(&app->progress, app->pack, goal) || !goals_count(&app->progress, app->pack, goal, &have, &need)) return y;
    gfx_rect(x, y + 6, 222, 8, DIM);
    gfx_rect(x, y + 6, 222 * (float)have / (float)(need > 0 ? need : 1), 8, GREEN);
    snprintf(text, sizeof text, "%d of %d", have, need);
    gfx_text(x, y + 17, 0.42f, LEFT, SOFT, text);
    return y + 34;
}

/* The right half of the top screen, for something you don't have yet. */
static void locked_details(const App *app, int icon, const char *name, int goal) {
    gfx_rect(162, 10, 48, 48, SHADOWED);
    shape(app->pack, icon, 186, 34, 1.3f);
    gfx_text(218, 14, 0.58f, LEFT, WHITE, name);
    gfx_text(218, 36, 0.45f, LEFT, RED, "Locked");
    gfx_text(162, 68, 0.45f, LEFT, SOFT, "To unlock:");
    how_to_unlock(app, goal, 162, 86);
}

static void collection_top(const App *app) {
    const Pack *p = app->pack;
    int at = app_shelf_at(app, app->cursor), done, all;
    char text[64];
    gfx_rect(0, 0, TOP_W, SCREEN_H, INK);
    gfx_rect(4, 4, 146, 232, PANEL);
    gfx_rect(154, 4, 242, 232, PANEL);
    app_goals_met(app, &done, &all);
    gfx_text(77, 12, 0.6f, CENTER, WHITE, "Collection");
    snprintf(text, sizeof text, "%d of %d", done, all);
    gfx_text(77, 44, 0.7f, CENTER, GOLD, text);
    gfx_text(77, 66, 0.42f, CENTER, SOFT, "challenges done");
    gfx_text(12, 172, 0.42f, LEFT, SOFT, app->weapon_shelf ? "X: items" : "X: weapons");
    if (app_shelf_pages(app) > 1) gfx_text(12, 188, 0.42f, LEFT, SOFT, "Y: next page");
    gfx_text(12, 204, 0.42f, LEFT, SOFT, "B: back");
    if (app->progress.everything) gfx_text(77, 100, 0.42f, CENTER, GREEN, "Everything is unlocked");
    if (at < 0) return;
    int goal = app->weapon_shelf ? p->weapons[at].goal : p->items[at].goal;
    int icon = app->weapon_shelf ? p->weapons[at].icon : p->items[at].icon;
    if (!app_open(app, goal)) { locked_details(app, icon, app->weapon_shelf ? p->weapons[at].name : p->items[at].name, goal - 1); return; }
    float y;
    if (app->weapon_shelf) {
        Run look;                       /* numbers as the first character would have them */
        run_start(&look, p, 0, NULL, 0, 0, 1);
        heading(p, icon, p->weapons[at].name, p->weapons[at].tier, 162, 8);
        y = weapon_details(&look, &p->weapons[at], 162, 50);
    } else {
        heading(p, icon, p->items[at].name, p->items[at].tier, 162, 8);
        y = item_details(p, &p->items[at], 162, 50);
    }
    if (goal && y < 214 && goals_done(&app->progress, p, goal - 1)) {
        snprintf(text, sizeof text, "Unlocked by: %s", p->goals[goal - 1].name);
        gfx_text(162, 218, 0.42f, LEFT, GOLD, text);
    }
}

/* Comes up over whatever else is on the top screen, clear of the timer and your health. */
static void news(const App *app) {
    if (!app->news_count) return;
    const Pack *p = app->pack;
    const Goal *g = &p->goals[app->news[0]];
    int icon = g->reward == A_CHARACTER ? p->characters[g->index].icon : p->items[g->reward == AN_ITEM ? g->index : 0].icon;
    const char *name = g->reward == A_CHARACTER ? p->characters[g->index].name : p->items[g->reward == AN_ITEM ? g->index : 0].name;
    for (int i = p->weapon_count - 1; g->reward == A_WEAPON && i >= 0; i--)
        if (p->weapons[i].family == g->index) { icon = p->weapons[i].icon; name = p->weapons[i].name; }
    char text[64];
    float slide = fminf(1, fminf(app->news_time, NEWS_SECONDS - app->news_time) * 5), y = 242 - 52 * slide;
    gfx_rect(88, y - 2, 224, 48, GOLD);
    gfx_rect(90, y, 220, 44, INK);
    picture(p, icon, 114, y + 22, 1);
    snprintf(text, sizeof text, "Unlocked: %s", name);
    gfx_text(140, y + 4, 0.52f, LEFT, GREEN, text);
    gfx_text(140, y + 23, 0.44f, LEFT, SOFT, g->name);
}

static bool adds_enemies(const Pack *p, int danger) {
    for (int i = 0; i < p->group_count; i++) if (p->groups[i].least_danger == danger) return true;
    return false;
}

static void danger_name(char *text, size_t size, int level) {
    if (level > 5) snprintf(text, size, "Nightmare");
    else snprintf(text, size, "Danger %d", level);
}

static void danger_top(const App *app) {
    const Pack *p = app->pack;
    bool on_endless = app->cursor >= p->danger_count;
    int level = on_endless ? app->danger : app->cursor;
    const Danger *d = &p->dangers[level];
    char text[96];
    float y = 74;
    gfx_rect(0, 0, TOP_W, SCREEN_H, INK);
    gfx_rect(4, 4, 392, 232, PANEL);
    danger_name(text, sizeof text, level);
    gfx_text(16, 12, 0.9f, LEFT, level < 3 ? GREEN : level < 5 ? GOLD : RED, text);
    gfx_text(16, 44, 0.48f, LEFT, SOFT, level ? "On top of everything from the levels below:" : "The normal game. Best for a first run.");
    if (level && adds_enemies(p, level)) { gfx_text(16, y, 0.5f, LEFT, WHITE, "New enemies show up"); y += 20; }
    if (d->special_waves) {
        snprintf(text, sizeof text, d->special_waves > 1 ? "%d waves with an elite or a horde" : "%d wave with an elite or a horde", d->special_waves);
        gfx_text(16, y, 0.5f, LEFT, WHITE, text); y += 20;
    }
    if (d->health > 0 || d->damage > 0) {
        snprintf(text, sizeof text, "Enemies have +%d%% health and +%d%% damage", (int)d->health, (int)d->damage);
        gfx_text(16, y, 0.5f, LEFT, WHITE, text); y += 20;
    }
    if (d->two_bosses) { gfx_text(16, y, 0.5f, LEFT, RED, "Two bosses at the end"); y += 20; }
    if (d->speed > 0 || d->inflation > 0) {
        snprintf(text, sizeof text, "Enemies are %d%% faster, and prices rise faster", (int)d->speed);
        gfx_text(16, y, 0.5f, LEFT, WHITE, text); y += 20;
    }
    if (d->fog || d->hail) gfx_text(16, y, 0.5f, LEFT, RED, "Some waves have fog, others flying shots");
    if (app->test) gfx_text(16, 170, 0.5f, LEFT, (Color){90, 170, 255, 255}, app->test == TEST_LATE ? "Two-player test, from wave 17. Nothing is saved" : "Two-player test, from wave 1. Nothing is saved");
    bool open = app_danger_open(app, level), endless = app_endless_open(app, level);
    char name[24];
    if (!open || !endless) {
        danger_name(name, sizeof name, open ? level : level - 1);
        snprintf(text, sizeof text, open ? "Win on %s to play it endless" : "Locked. Win on %s first", name);
        gfx_text(16, 192, 0.5f, LEFT, open ? SOFT : RED, text);
    } else if (app->endless) gfx_text(16, 192, 0.5f, LEFT, GOLD, "Endless: keep going after the last wave");
    picture(p, p->characters[app->character].icon, 350, 45, 1.4f);
    for (int i = 0; i < app->picked_count; i++) picture(p, choice_icon(p, &p->characters[app->character], app->picked[i]), 350, 90 + (float)i * 36, 1);
    gfx_text(16, 214, 0.45f, LEFT, GOLD, !open || (on_endless && !endless) ? "B: back" : on_endless ? "A: turn endless on or off    B: back" : endless ? "A: start    X: endless on or off    B: back" : "A: start    B: back");
}

static void best_result(const App *app, const char *name) {
    const Record *best = save_record(&app->records, name);
    char text[64];
    if (!best || (best->danger < 0 && best->endless <= 0)) return;
    int used = best->danger > 5 ? snprintf(text, sizeof text, "Won on Nightmare") : best->danger >= 0 ? snprintf(text, sizeof text, "Won on Danger %d", best->danger) : 0;
    if (best->endless > 0) snprintf(text + used, sizeof text - (size_t)used, "%sEndless wave %d", used ? ", " : "", best->endless);
    gfx_text(162, 204, 0.42f, LEFT, GREEN, text);
}

void view_top(const App *app) {
    const Run *run = &app->run;
    const Game *g = &app->game;
    const Pack *p = app->pack;
    char line[96];
    switch (app->screen) {
        case UNLOCK_SCREEN: case COOP_MENU: case COOP_LOOK:
        case MENU: view_menu(p, app->character, app->time); break;
        case COOP_WAIT:
        case COOP_LOST:
            if (app->playing) menu_top(app);
            else view_menu(p, app->character, app->time);
            break;
        case COLLECTION: collection_top(app); break;
        case OPTIONS:
            if (app->came_from == FIGHT) view_world(g, app->options.far ? p->far_zoom : 1);
            else view_menu(p, app->character, app->time);
            break;
        case TITLE:
        case WEAPON_SCREEN: {
            Run look;                       /* shows stats as this character would have them */
            int who = app->screen == TITLE ? app->cursor : app->character, gun = 0;
            const Character *c = &p->characters[who];
            if (app->screen == WEAPON_SCREEN) gun = c->choices[app->cursor];
            run_start(&look, p, who, &gun, app->screen == WEAPON_SCREEN, 0, 1);
            gfx_rect(0, 0, TOP_W, SCREEN_H, INK);
            gfx_rect(4, 4, 146, 232, PANEL);
            gfx_rect(154, 4, 242, 232, PANEL);
            stats_panel(&look, 10, 6, 13.4f);
            if (app->screen == TITLE && !app_open(app, c->goal)) {
                locked_details(app, c->icon, c->name, c->goal - 1);
                hint("B: back");
            } else if (app->screen == WEAPON_SCREEN && !app_choice_open(app, app->cursor)) {
                if (c->picks_items) locked_details(app, p->items[gun].icon, p->items[gun].name, p->items[gun].goal - 1);
                else locked_details(app, p->weapons[gun].icon, p->weapons[gun].name, p->weapons[gun].goal - 1);
                hint("B: back");
            } else if (app->screen == TITLE) {
                heading(p, c->icon, c->name, -1, 162, 8);       /* characters have no tier */
                perk_lines(p, &c->perks, "", 162, 46, 0.42f);
                best_result(app, c->name);
                hint(app->coop.on ? "A: choose    B: leave co-op" : app->has_saved ? "A: new run    B: back" : "A: choose    B: back");
            } else if (c->picks_items) {
                const Item *item = &p->items[gun];
                heading(p, item->icon, item->name, item->tier, 162, 8);
                item_details(p, item, 162, 50);
                hint("A: choose    B: back");
            } else {
                const Weapon *w = &p->weapons[look.weapons[look.weapon_count - 1]];
                heading(p, w->icon, w->name, w->tier, 162, 8);
                weapon_details(&look, w, 162, 50);
                hint("A: choose    B: back");
            }
            break;
        }
        case DANGER_SCREEN: danger_top(app); break;
        case FIGHT:
            view_world(g, app->options.far ? p->far_zoom : 1);
            if (app->looking >= 0) looking_top(app);
            else if (app->paused) banner("Paused", WHITE, "START or A: keep playing    X: options", app->coop.on ? "SELECT: leave this co-op run" :
                                         app->unsaved ? "SELECT: give up" : "B: menu, continue this wave later    SELECT: give up");
            else if (g->phase == CLEARED) {
                snprintf(line, sizeof line, "%d kills, %+d from harvesting", g->wave_kills, g->players[g->seat].harvested);
                banner("Wave complete!", GREEN, line, app->test ? "Take a photo of the bottom screen, then press A" : "");
            } else if (app->coop.on && app->coop.wait > 0.5f) gfx_text(TOP_W / 2, 120, 0.6f, CENTER, WHITE, "Waiting for other player...");
            else if (app->coop.on && app->coop.lock.differs) gfx_text(TOP_W / 2, 218, 0.42f, CENTER, GOLD, "The two games differ a bit. Fixed after this wave.");
            break;
        case CRATE_SCREEN:
            menu_top(app);
            if (run->crate_item >= 0) {
                const Item *item = &p->items[run->crate_item];
                heading(p, item->icon, item->name, item->tier, 162, 8);
                item_details(p, item, 162, 50);
            }
            hint("A: choose    X: recycle");
            break;
        case LEVEL_SCREEN: {
            const Item *item = &p->upgrades[run->choices[app->cursor]];
            menu_top(app);
            heading(p, item->icon, item->name, item->tier, 162, 8);
            item_details(p, item, 162, 50);
            hint("A: choose    Y: reroll");
            break;
        }
        case SHOP: shop_top(app); break;
        case WON_RUN:
        case LOST_RUN: {
            bool won = app->screen == WON_RUN;
            gfx_rect(0, 0, TOP_W, SCREEN_H, INK);
            int used = run->danger > 5 ? snprintf(line, sizeof line, "Nightmare") : snprintf(line, sizeof line, "Danger %d", run->danger);
            snprintf(line + used, sizeof line - (size_t)used, ", wave %d, level %d, %d kills", run->wave, run->level, run->kills);
            int best = save_best_danger(&app->records);
            if (won && best > app->best_before && !app->progress.everything) {
                char name[24], next[24], text[80];
                danger_name(name, sizeof name, best);
                danger_name(next, sizeof next, best + 1);
                if (best + 1 < p->danger_count) snprintf(text, sizeof text, "New: %s, and endless on %s", next, name);
                else snprintf(text, sizeof text, "New: endless on %s", name);
                gfx_text(TOP_W / 2, 52, 0.55f, CENTER, GOLD, text);
            }
            banner(won ? "You made it!" : "You died", won ? GREEN : RED, line, "Press A to play again");
        }
    }
    news(app);
}

/* ---- bottom screen ----------------------------------------------------------------- */

static void item_strip(const Run *run, float y) {
    const Pack *p = run->pack;
    char text[16];
    int shown = 0;
    for (int i = 0; i < p->item_count && shown < 24; i++) {
        if (!run->owned[i]) continue;
        float x = 16 + (float)(shown % 12) * 26, at = y + 12 + (float)(shown / 12) * 25;
        picture(p, p->items[i].icon, x, at, 0.68f);
        if (run->owned[i] > 1) { snprintf(text, sizeof text, "%d", run->owned[i]); gfx_text(x + 11, at, 0.38f, RIGHT, WHITE, text); }
        shown++;
    }
    if (!shown) gfx_text(BOTTOM_W / 2, y + 14, 0.44f, CENTER, DIM, "Items you buy show up here");
}

static void weapon_slot(const App *app, int slot, bool chosen) {
    const Run *run = &app->run;
    Box b = app_shop_box(app, ON_WEAPON + slot);
    if (slot >= run->weapon_count) { frame(b, PANEL, false); return; }
    const Weapon *w = &app->pack->weapons[run->weapons[slot]];
    frame(b, CARDS[w->tier], chosen);
    picture(app->pack, w->icon, b.x + b.w / 2, b.y + b.h / 2, fit(b));
    if (run_combine_partner(run, slot) >= 0) gfx_text(b.x + b.w - 2, b.y - 1, b.h < 30 ? 0.4f : 0.5f, RIGHT, GOLD, "+");
}

static void shop_bottom(const App *app) {
    const Run *run = &app->run;
    const Pack *p = app->pack;
    char text[48];
    money(p, 14, 6, run->materials, true);
    snprintf(text, sizeof text, "Shop after wave %d", run->wave);
    gfx_text(64, 6, 0.46f, LEFT, SOFT, text);
    Box b = app_shop_box(app, ON_REROLL);
    frame(b, CARDS[1], app->cursor == ON_REROLL);
    gfx_text(b.x + 8, b.y + 4, 0.46f, LEFT, WHITE, "Reroll");
    money(p, b.x + 72, b.y + 4, run_reroll_price(run), run->materials >= run_reroll_price(run));

    for (int i = 0; i < OFFERS; i++) {
        const Offer *o = &run->offers[i];
        b = app_shop_box(app, i);
        if (o->index < 0 || o->sold) { frame(b, PANEL, app->cursor == i); if (o->sold) gfx_text(b.x + b.w / 2, b.y + 20, 0.5f, CENTER, DIM, "Sold"); continue; }
        int tier = o->weapon ? p->weapons[o->index].tier : p->items[o->index].tier;
        frame(b, CARDS[tier], app->cursor == i);
        picture(p, o->weapon ? p->weapons[o->index].icon : p->items[o->index].icon, b.x + 22, b.y + 22, 1);
        gfx_text(b.x + 44, b.y + 4, 0.42f, LEFT, TIERS[tier], o->weapon ? p->weapons[o->index].name : p->items[o->index].name);
        gfx_text(b.x + 44, b.y + 20, 0.4f, LEFT, SOFT, o->weapon ? "Weapon" : "Item");
        cost(run, b.x + 52, b.y + 38, o->price);
        if (o->locked) gfx_text(b.x + b.w - 5, b.y + 38, 0.42f, RIGHT, GOLD, "Locked");
    }
    for (int i = 0; i < app_weapon_places(app) && (i < run_slots(run) || i < 6); i++) weapon_slot(app, i, app->cursor == ON_WEAPON + i);
    b = app_shop_box(app, ON_GO);
    frame(b, (Color){44, 110, 60, 255}, app->cursor == ON_GO);
    snprintf(text, sizeof text, "Wave %d", run_next_wave(run));
    gfx_text(b.x + b.w / 2, b.y + 8, 0.6f, CENTER, WHITE, text);
    item_strip(run, 189);
}

static void fight_bottom(const App *app, float fps) {
    const Run *run = &app->run;
    char text[24];
    gfx_rect(4, 4, 146, 232, PANEL);
    gfx_rect(154, 4, 162, 232, PANEL);
    stats_panel(run, 10, 6, 13.4f);
    gfx_text(162, 8, 0.46f, LEFT, GOLD, "Weapons");
    for (int i = 0; i < run->weapon_count; i++) {
        const Weapon *w = &app->pack->weapons[run->weapons[i]];
        Box b = app_held_box(app, i);
        frame(b, CARDS[w->tier], app->looking == i);
        picture(app->pack, w->icon, b.x + b.w / 2, b.y + b.h / 2, fit(b));
    }
    gfx_text(162, 124, 0.46f, LEFT, GOLD, "Items");
    if (app_item_pages(app) > 1) {
        snprintf(text, sizeof text, "More  %d/%d", app->item_page + 1, app_item_pages(app));
        gfx_text(310, 124, 0.46f, RIGHT, WHITE, text);
    }
    for (int i = 0; i < ITEMS_PER_PAGE; i++) {
        int item = app_item_at(app, i);
        if (item < 0) break;
        Box b = app_item_box(i);
        if (app->looking == MAX_HELD + item) frame((Box){b.x + 3, b.y + 1, b.w - 6, b.h - 2}, PANEL, true);
        picture(app->pack, app->pack->items[item].icon, b.x + b.w / 2, b.y + b.h / 2, 0.68f);
        if (run->owned[item] < 2) continue;
        snprintf(text, sizeof text, "%d", run->owned[item]);
        gfx_text(b.x + b.w - 3, b.y + 11, 0.38f, RIGHT, WHITE, text);
    }
    if (app->test) {
        const Work *w = &app->work;
        char line[64];
        gfx_rect(154, 140, 162, 78, INK);
        gfx_text(160, 142, 0.42f, LEFT, GOLD, "Two-player test");
        snprintf(line, sizeof line, "Game: %.1f ms, worst %.1f", w->game, w->worst_game);
        gfx_text(160, 157, 0.4f, LEFT, WHITE, line);
        snprintf(line, sizeof line, "Drawing: %.1f ms, worst %.1f", w->drawing, w->worst_drawing);
        gfx_text(160, 172, 0.4f, LEFT, WHITE, line);
        snprintf(line, sizeof line, "Slow frames: %d of %d", w->slow, w->frames);
        gfx_text(160, 187, 0.4f, LEFT, w->slow * 50 > w->frames ? RED : GREEN, line);
        snprintf(line, sizeof line, "Enemies now: %d", game_enemy_count(&app->game));
        gfx_text(160, 202, 0.4f, LEFT, WHITE, line);
    }
    gfx_text(162, 221, 0.4f, LEFT, SOFT, "START: pause");
    snprintf(text, sizeof text, "%d FPS", (int)(fps + 0.5f));
    gfx_text(310, 221, 0.4f, RIGHT, SOFT, text);
}

static void options_bottom(const App *app) {
    static const char *const names[] = {"Music", "Game sounds", "Resolution", "Zoom"};
    static const char *const sides[2][2] = {{"Low", "High"}, {"Close", "Far"}};
    static const char *const help[] = {"How loud the music is", "How loud everything else is", "High is sharper. Made for the New 3DS", "Far shows a bit more of the map", ""};
    const Options *o = &app->options;
    char text[8];
    gfx_text(BOTTOM_W / 2, 4, 0.6f, CENTER, WHITE, "Options");
    for (int i = 0; i < ON_BACK; i++) {
        Box b = app_option_box(app, i), c = app_option_control(i);
        frame(b, PANEL, app->cursor == i);
        gfx_text(b.x + 10, b.y + 8, 0.52f, LEFT, WHITE, names[i]);
        if (i < ON_RESOLUTION) {
            int level = i == ON_MUSIC ? o->music : o->sounds;
            for (int n = 1; n <= 10; n++) gfx_rect(c.x + c.w * (float)n / 11, c.y + 9, c.w / 11 - 3, 15, n <= level ? GREEN : DIM);
            snprintf(text, sizeof text, "%d", level);
            gfx_text(c.x + 4, c.y + 8, 0.46f, CENTER, level ? WHITE : RED, text);
            continue;
        }
        bool right = i == ON_RESOLUTION ? o->high : o->far;
        for (int n = 0; n < 2; n++) {
            Box half = {c.x + (float)n * c.w / 2, c.y + 4, c.w / 2 - 4, c.h - 8};
            frame(half, right == n ? (Color){44, 110, 60, 255} : CARDS[0], false);
            gfx_text(half.x + half.w / 2, half.y + 4, 0.5f, CENTER, right == n ? WHITE : SOFT, sides[i - ON_RESOLUTION][n]);
        }
    }
    bool failed = app->no_high && app->cursor == ON_RESOLUTION;
    gfx_text(BOTTOM_W / 2, 180, 0.44f, CENTER, failed ? RED : SOFT, failed ? "High didn't work here. Is sharp.pak on the SD card?" : help[app->cursor]);
    Box b = app_option_box(app, ON_BACK);
    frame(b, (Color){44, 110, 60, 255}, app->cursor == ON_BACK);
    gfx_text(BOTTOM_W / 2, b.y + 7, 0.55f, CENTER, WHITE, "Back");
}

static void padlock(float x, float y, bool open, Color c) {
    float up = open ? 4 : 0;
    gfx_rect(x + 5, y + 2 - up, 14, 3, c);
    gfx_rect(x + 5, y + 2 - up, 3, 10 + (open ? 0 : up), c);
    gfx_rect(x + 16, y + 2 - up, 3, open ? 6 : 10, c);
    gfx_rect(x + 1, y + 11, 22, 14, c);
    gfx_rect(x + 10, y + 15, 4, 6, INK);
}

static void menu_bottom(const App *app) {
    static const char *const names[] = {"Start", "Co-op", "Collection", "Options", "Exit"};
    for (int i = 0; i < ON_UNLOCK; i++) {
        Box b = app_menu_box(app, i);
        frame(b, i ? PANEL : GO, app->cursor == i);
        gfx_text(BOTTOM_W / 2, b.y + 9, 0.7f, CENTER, WHITE, names[i]);
    }
    Box b = app_menu_box(app, ON_UNLOCK);
    frame(b, PANEL, app->cursor == ON_UNLOCK);
    padlock(b.x + 8, b.y + 8, app->progress.everything, app->progress.everything ? GREEN : GOLD);
}

static void unlock_bottom(const App *app) {
    bool all = app->progress.everything, ask = app->asking;
    int done, count;
    char text[64];
    app_goals_met(app, &done, &count);
    const char *title = ask ? "Are you sure?" : app->was_reset ? "Progress erased" : all ? "Everything is unlocked" : "Unlock everything?";
    const char *lines[2] = {all ? "Your challenges still count, and you can" : "Opens every character, item, weapon and Danger",
                            all ? "go back to unlocking things yourself." : "level now. You can always change this back."};
    if (app->was_reset) { lines[0] = "You're back at the very beginning."; lines[1] = "Your options are still the same."; }
    if (ask) { lines[0] = "This erases your wins, challenges and saved run"; lines[1] = "for good. Your options stay the same."; }
    gfx_text(BOTTOM_W / 2, 6, 0.65f, CENTER, ask ? RED : WHITE, title);
    for (int i = 0; i < 2; i++) gfx_text(BOTTOM_W / 2, 34 + (float)i * 16, 0.45f, CENTER, SOFT, lines[i]);
    snprintf(text, sizeof text, "%d of %d challenges done", done, count);
    gfx_text(BOTTOM_W / 2, 74, 0.5f, CENTER, GOLD, text);
    for (int i = ask ? ON_NO : 0; i < UNLOCK_PLACES; i++) {
        const char *names[] = {all ? "Unlock things by playing" : "Unlock everything", ask ? "No, keep my progress" : "Reset progress", ask ? "Yes, erase it" : "Back"};
        Box b = app_unlock_box(app, i);
        frame(b, i == ON_EVERYTHING || (ask && i == ON_NO) ? GO : ask ? CARDS[3] : PANEL, app->cursor == i);
        gfx_text(BOTTOM_W / 2, b.y + 9, 0.6f, CENTER, i == ON_RESET && !ask ? RED : WHITE, names[i]);
    }
}

static void collection_bottom(const App *app) {
    const Pack *p = app->pack;
    char text[24];
    for (int i = 0; i < 3; i++) {
        Box b = app_shelf_tab(i);
        if (i == 2 && app_shelf_pages(app) < 2) break;
        snprintf(text, sizeof text, "More  %d/%d", app->shelf_page + 1, app_shelf_pages(app));
        frame(b, i < 2 && app->weapon_shelf == (i == 1) ? GO : PANEL, false);
        gfx_text(b.x + b.w / 2, b.y + 3, 0.5f, CENTER, WHITE, i == 0 ? "Items" : i == 1 ? "Weapons" : text);
    }
    for (int i = 0; i < SHELF_PLACES; i++) {
        int at = app_shelf_at(app, i);
        if (at < 0) break;
        Box b = app_face_box(app, i);
        int icon = app->weapon_shelf ? p->weapons[at].icon : p->items[at].icon;
        bool open = app_open(app, app->weapon_shelf ? p->weapons[at].goal : p->items[at].goal);
        frame(b, open ? CARDS[app->weapon_shelf ? p->weapons[at].tier : p->items[at].tier] : SHADOWED, app->cursor == i);
        if (open) picture(p, icon, b.x + b.w / 2, b.y + b.h / 2, fit(b));
        else shape(p, icon, b.x + b.w / 2, b.y + b.h / 2, fit(b));
    }
}

void view_bottom(const App *app, float fps) {
    const Run *run = &app->run;
    const Pack *p = app->pack;
    char text[64];
    gfx_rect(0, 0, BOTTOM_W, SCREEN_H, INK);
    switch (app->screen) {
        case MENU: menu_bottom(app); break;
        case UNLOCK_SCREEN: unlock_bottom(app); break;
        case COOP_MENU: coop_menu_bottom(app); break;
        case COOP_LOOK: case COOP_WAIT: case COOP_LOST: coop_message(app); break;
        case COLLECTION: collection_bottom(app); break;
        case OPTIONS: options_bottom(app); break;
        case TITLE:
            if (app->has_saved && !app->coop.on) {
                gfx_rect(4, 2, 312, 22, (Color){44, 110, 60, 255});
                snprintf(text, sizeof text, "X: continue with %s, wave %d", p->characters[app->saved.run.character].name, app->saved.run.wave + (app->saved.screen != FIGHT));
            } else snprintf(text, sizeof text, app->coop.on ? "Connected! Choose a character" : "Choose a character");
            gfx_text(BOTTOM_W / 2, 5, 0.52f, CENTER, WHITE, text);
            for (int i = 0; i < p->character_count; i++) {
                Box b = app_face_box(app, i);
                bool open = app_open(app, p->characters[i].goal);
                frame(b, open ? PANEL : SHADOWED, app->cursor == i);
                if (open) picture(p, p->characters[i].icon, b.x + b.w / 2, b.y + b.h / 2, 0.88f);
                else shape(p, p->characters[i].icon, b.x + b.w / 2, b.y + b.h / 2, 0.88f);
                const Record *best = save_record(&app->records, p->characters[i].name);
                if (best && best->danger >= 0) gfx_rect(b.x, b.y + b.h - 3, b.w * (float)(best->danger + 1) / 7, 3, best->danger < 5 ? GREEN : best->danger < 6 ? GOLD : RED);
            }
            break;
        case WEAPON_SCREEN: {
            const Character *c = &p->characters[app->character];
            if (c->picks_items) snprintf(text, sizeof text, "%s: choose a pet", c->name);
            else snprintf(text, sizeof text, c->picks > 1 ? "%s: choose weapon %d of %d" : "%s: choose a weapon", c->name, app->picked_count + 1, c->picks);
            gfx_text(BOTTOM_W / 2, 8, 0.58f, CENTER, WHITE, text);
            for (int i = 0; i < c->choice_count; i++) {
                Box b = app_starter_box(app, i);
                bool open = app_choice_open(app, i);
                frame(b, open ? PANEL : SHADOWED, app->cursor == i);
                if (open) picture(p, choice_icon(p, c, c->choices[i]), b.x + b.w / 2, b.y + b.h / 2, fit(b));
                else shape(p, choice_icon(p, c, c->choices[i]), b.x + b.w / 2, b.y + b.h / 2, fit(b));
            }
            break;
        }
        case DANGER_SCREEN:
            gfx_text(BOTTOM_W / 2, 10, 0.6f, CENTER, WHITE, "How dangerous?");
            for (int i = 0; i < p->danger_count; i++) {
                Box b = app_danger_box(app, i);
                bool open = app_danger_open(app, i);
                frame(b, open ? CARDS[i < 3 ? i ? 1 : 0 : i < 5 ? 2 : 3] : PANEL, app->cursor == i);
                danger_name(text, sizeof text, i);
                gfx_text(b.x + b.w / 2, b.y + 13, 0.6f, CENTER, open ? WHITE : DIM, text);
                if (!open) padlock(b.x + 8, b.y + 9, false, DIM);
            }
            {
                Box b = app_danger_box(app, p->danger_count);
                bool open = app_endless_open(app, app->cursor < p->danger_count ? app->cursor : app->danger);
                frame(b, open && app->endless ? GO : PANEL, app->cursor == p->danger_count);
                gfx_text(b.x + b.w / 2, b.y + 13, 0.55f, CENTER, open ? WHITE : DIM, !open ? "Endless" : app->endless ? "Endless: on" : "Endless: off");
                if (!open) padlock(b.x + 8, b.y + 9, false, DIM);
            }
            break;
        case FIGHT: fight_bottom(app, fps); break;
        case CRATE_SCREEN: {
            const Item *item = run->crate_item >= 0 ? &p->items[run->crate_item] : NULL;
            gfx_text(BOTTOM_W / 2, 12, 0.65f, CENTER, WHITE, run->red_crates_waiting ? "The elite dropped a crate!" : "You found a crate!");
            if (item) {
                frame((Box){110, 44, 100, 90}, CARDS[item->tier], false);
                picture(p, item->icon, 160, 89, 2);
                gfx_text(BOTTOM_W / 2, 142, 0.58f, CENTER, TIERS[item->tier], item->name);
            }
            for (int i = 0; i < 2; i++) {
                Box b = app_crate_box(app, i);
                frame(b, i ? CARDS[3] : (Color){44, 110, 60, 255}, app->cursor == i);
                if (i && item) snprintf(text, sizeof text, "Recycle (+%d)", run_item_value(run, run->crate_item));
                gfx_text(b.x + b.w / 2, b.y + 11, 0.5f, CENTER, WHITE, i ? item ? text : "Skip" : "Take it");
            }
            break;
        }
        case LEVEL_SCREEN:
            snprintf(text, sizeof text, run->levels_waiting > 1 ? "Level up! (%d to go)" : "Level up!", run->levels_waiting);
            gfx_text(12, 6, 0.55f, LEFT, GOLD, text);
            {
                Box b = app_top_button();
                int price = run_level_reroll_price(run);
                frame(b, CARDS[1], false);
                gfx_text(b.x + 6, b.y + 4, 0.44f, LEFT, WHITE, "Y: reroll");
                money(p, b.x + 76, b.y + 4, price, run->materials >= price);
            }
            for (int i = 0; i < OFFERS; i++) {
                const Item *item = &p->upgrades[run->choices[i]];
                Box b = app_card_box(app, i);
                frame(b, CARDS[item->tier], app->cursor == i);
                picture(p, item->icon, b.x + 24, b.y + 26, 1.1f);
                gfx_text(b.x + 48, b.y + 16, 0.5f, LEFT, TIERS[item->tier], item->name);
                for (int n = 0; n < item->perks.bonus_count && n < 2; n++) bonus_line(p, &item->perks.bonuses[n], b.x + 10, b.y + 52 + (float)n * 15, 0.48f);
            }
            break;
        case SHOP: shop_bottom(app); break;
        case WON_RUN:
        case LOST_RUN:
            gfx_rect(4, 4, 312, 176, PANEL);
            gfx_text(12, 8, 0.5f, LEFT, GOLD, "Your run");
            for (int i = 0; i < run->weapon_count; i++) picture(p, p->weapons[run->weapons[i]].icon,
                    run->weapon_count > 6 ? 24 + (float)(i % 12) * 25 : 34 + (float)i * 50, run->weapon_count > 6 ? 46 + (float)(i / 12) * 28 : 60, run->weapon_count > 6 ? 0.7f : 1.2f);
            snprintf(text, sizeof text, "%d materials left over", run->materials);
            gfx_text(12, 100, 0.48f, LEFT, SOFT, text);
            item_strip(run, 186);
            break;
    }
}
