#include "app.h"

#include <string.h>

#define FACES_PER_ROW 9
#define STARTERS_PER_ROW 6

Box app_menu_box(const App *app, int i) { (void)app; return (Box){70, 26 + (float)i * 66, 180, 54}; }
Box app_option_box(const App *app, int i) { (void)app; return i == ON_BACK ? (Box){90, 203, 140, 32} : (Box){8, 28 + (float)i * 37, 304, 33}; }
Box app_option_control(int i) { return (Box){136, 28 + (float)i * 37, 172, 33}; }
Box app_face_box(const App *app, int i) { (void)app; return (Box){5 + (float)(i % FACES_PER_ROW) * 35, 27 + (float)(i / FACES_PER_ROW) * 35, 32, 32}; }
Box app_danger_box(const App *app, int i) { (void)app; return (Box){10 + (float)(i % 2) * 153, 36 + (float)(i / 2) * 50, 147, 44}; }
Box app_card_box(const App *app, int i) { (void)app; return (Box){6 + (float)(i % 2) * 156, 30 + (float)(i / 2) * 96, 152, 90}; }
Box app_crate_box(const App *app, int i) { (void)app; return (Box){26 + (float)i * 138, 176, 130, 38}; }
Box app_item_box(int i) { return (Box){161 + (float)(i % 5) * 30, 144 + (float)(i / 5) * 25, 30, 25}; }
Box app_page_box(void) { return (Box){154, 116, 162, 27}; }
Box app_top_button(void) { return (Box){206, 2, 110, 23}; }

static int starters_per_row(const App *app) { return app->pack->characters[app->character].choice_count > 24 ? 8 : STARTERS_PER_ROW; }

Box app_starter_box(const App *app, int i) {
    if (starters_per_row(app) == 8) return (Box){7 + (float)(i % 8) * 39, 32 + (float)(i / 8) * 41, 35, 37};
    return (Box){10 + (float)(i % STARTERS_PER_ROW) * 51, 34 + (float)(i / STARTERS_PER_ROW) * 48, 45, 42};
}

/* Most characters hold up to 6 weapons, but some many more. */
int app_weapon_places(const App *app) {
    int slots = run_slots(&app->run), held = app->run.weapon_count;
    if (held > slots) slots = held;
    return slots <= 6 ? 6 : slots <= 12 ? 12 : 24;
}
static int weapons_per_row(const App *app) { return app_weapon_places(app) == 24 ? 12 : 6; }

Box app_held_box(const App *app, int i) {
    int places = app_weapon_places(app);
    if (places == 6) return (Box){162 + (float)(i % 3) * 50, 28 + (float)(i / 3) * 46, 44, 40};
    if (places == 12) return (Box){162 + (float)(i % 4) * 38, 27 + (float)(i / 4) * 30, 34, 27};
    return (Box){161 + (float)(i % 6) * 25, 27 + (float)(i / 6) * 23, 23, 21};
}

Box app_shop_box(const App *app, int place) {
    if (place < ON_WEAPON) return (Box){4 + (float)(place % 2) * 157, 28 + (float)(place / 2) * 60, 155, 57};
    if (place == ON_REROLL) return app_top_button();
    if (place == ON_GO) return (Box){230, 150, 86, 35};
    int slot = place - ON_WEAPON, places = app_weapon_places(app);
    if (places == 6) return (Box){4 + (float)slot * 37, 150, 35, 35};
    if (places == 12) return (Box){4 + (float)(slot % 6) * 37, 149 + (float)(slot / 6) * 19, 35, 18};
    return (Box){4 + (float)(slot % 12) * 18.5f, 149 + (float)(slot / 12) * 19, 17, 18};
}

int app_item_pages(const App *app) {
    int kinds = 0;
    for (int i = 0; i < app->pack->item_count; i++) kinds += app->run.owned[i] > 0;
    return kinds ? (kinds + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE : 1;
}

int app_item_at(const App *app, int place) {
    place += app->item_page * ITEMS_PER_PAGE;
    for (int i = 0; i < app->pack->item_count; i++) if (app->run.owned[i] > 0 && place-- == 0) return i;
    return -1;
}

static bool inside(Box box, const Input *in) {
    return in->touched && in->touch_x >= box.x && in->touch_x < box.x + box.w &&
           in->touch_y >= box.y && in->touch_y < box.y + box.h;
}

static void show(App *app, Screen screen) {
    app->screen = screen;
    app->time = 0;
    app->cursor = 0;
    app->looking = -1;
    app->item_page = 0;
    app->paused = false;
}

static void ping(App *app) { noise_effect(&app->noises, app->pack, FX_PICKUP, 0); }

static void keep_run(App *app, Screen screen) {
    save_run(&app->saved, &app->run, screen);
    app->has_saved = app->write_run = true;
    app->erase_run = false;
}

static void add_result(App *app, bool won) {
    const Run *run = &app->run;
    int last = app->pack->wave_count, survived = run->wave > last ? run->wave - 1 : 0;
    save_result(&app->records, app->pack->characters[run->character].name, won && !app->counted, run->danger, survived);
    app->counted |= won;
    app->write_records = true;
}

/* Once the last bosses are dead, an endless run counts as won however it ends. */
static void end_run(App *app, bool won) {
    won |= app->run.beaten;
    add_result(app, won);
    app->has_saved = app->write_run = false;
    app->erase_run = true;
    show(app, won ? WON_RUN : LOST_RUN);
}

/* After a fight: crates first, then level-ups, then the shop. */
static void next_screen(App *app) {
    Run *run = &app->run;
    Screen next = SHOP;
    if (run->crates_waiting + run->red_crates_waiting > 0) {
        run_open_crate(run);
        next = CRATE_SCREEN;
    } else if (run->levels_waiting > 0) {
        run_roll_choices(run);
        next = LEVEL_SCREEN;
    } else run_open_shop(run);
    show(app, next);
    keep_run(app, next);
}

static void start_fight(App *app) {
    show(app, FIGHT);
    keep_run(app, FIGHT);           /* coming back later starts this wave again */
    game_start(&app->game, &app->run, &app->noises);
}

void app_start(App *app, const Pack *pack, uint32_t seed) {
    memset(app, 0, sizeof *app);
    app->pack = pack;
    app->seed = seed ? seed : 1;
    show(app, MENU);
}

void app_loaded(App *app, bool strong) {
    save_options_check(&app->options, app->pack, strong);
    app->has_saved = save_run_fits(&app->saved, app->pack);
    save_records_check(&app->records);
}

void app_keep(App *app) { if (app->screen == CRATE_SCREEN || app->screen == LEVEL_SCREEN || app->screen == SHOP) keep_run(app, app->screen); }

static void go_on(App *app) {
    app->run = app->saved.run;
    app->run.pack = app->pack;
    app->character = app->run.character;
    app->danger = app->run.danger;
    app->endless = app->run.endless;
    app->counted = app->run.wave > app->pack->wave_count;
    if (app->saved.screen == FIGHT) start_fight(app);
    else show(app, (Screen)app->saved.screen);
}

/* ---- each screen ----------------------------------------------------------- */

static int wrap(int value, int count) { return value < 0 ? count - 1 : value >= count ? 0 : value; }

static void change(int *value, int to) { *value = to < 0 ? 0 : to > 10 ? 10 : to; }

static void open_options(App *app) {
    Screen from = app->screen;
    show(app, OPTIONS);
    app->came_from = from;
    app->no_high = false;
}

static void options(App *app, const Input *in) {
    Options *o = &app->options;
    int way = in->right - in->left;
    if (in->up) app->cursor = wrap(app->cursor - 1, OPTION_PLACES);
    if (in->down) app->cursor = wrap(app->cursor + 1, OPTION_PLACES);
    bool back = in->b || in->start || (in->a && app->cursor == ON_BACK && app->time > 0.15f);
    for (int i = 0; i < OPTION_PLACES; i++) {
        if (!inside(app_option_box(app, i), in)) continue;
        app->cursor = i;
        if (i == ON_BACK) { back = true; break; }
        Box b = app_option_control(i);
        float share = (in->touch_x - b.x) / b.w;
        if (share < 0) break;
        if (i == ON_MUSIC) change(&o->music, (int)(share * 11));
        if (i == ON_SOUNDS) change(&o->sounds, (int)(share * 11));
        if (i == ON_RESOLUTION) o->high = share >= 0.5f;
        if (i == ON_ZOOM) o->far = share >= 0.5f;
        if (i == ON_SOUNDS) ping(app);
    }
    if (app->cursor == ON_MUSIC) change(&o->music, o->music + way);
    if (app->cursor == ON_SOUNDS && way) { change(&o->sounds, o->sounds + way); ping(app); }
    if (app->cursor == ON_RESOLUTION && (way || in->a)) o->high = !o->high;
    if (app->cursor == ON_ZOOM && (way || in->a)) o->far = !o->far;
    if (!back) return;
    save_options(o);
    app->write_options = true;
    show(app, app->came_from);
    app->cursor = app->screen == MENU ? 1 : 0;
    app->paused = app->screen == FIGHT;
}

/* Moves the cursor around a grid. True when something was chosen. */
static bool browse(App *app, const Input *in, int count, int per_row, Box (*box)(const App *, int)) {
    if (count <= 0) return false;
    if (in->left) app->cursor = wrap(app->cursor - 1, count);
    if (in->right) app->cursor = wrap(app->cursor + 1, count);
    if (in->up && app->cursor >= per_row) app->cursor -= per_row;
    if (in->down && app->cursor + per_row < count) app->cursor += per_row;
    bool go = in->a;
    for (int i = 0; i < count; i++)
        if (inside(box(app, i), in)) { go |= app->cursor == i; app->cursor = i; }
    return go && app->time > 0.15f;
}

static void menu(App *app, const Input *in) {
    if (!browse(app, in, 3, 1, app_menu_box)) return;
    if (app->cursor == 0) { show(app, TITLE); app->cursor = app->character; }
    else if (app->cursor == 1) open_options(app);
    else app->quit = true;
}

static void title(App *app, const Input *in) {
    if (in->b) { show(app, MENU); return; }
    if (app->has_saved && (in->x || inside((Box){0, 0, 320, 25}, in))) { go_on(app); return; }
    if (!browse(app, in, app->pack->character_count, FACES_PER_ROW, app_face_box)) return;
    app->character = app->cursor;
    app->picked_count = 0;
    Run look;                   /* some characters can't hold weapons */
    run_start(&look, app->pack, app->character, NULL, 0, 0, 1);
    const Character *c = &app->pack->characters[app->character];
    bool armed = c->choice_count > 0 && (c->picks_items || run_slots(&look) > look.weapon_count);
    show(app, armed ? WEAPON_SCREEN : DANGER_SCREEN);
    if (!armed) app->cursor = app->danger;
}

static void choose_weapon(App *app, const Input *in) {
    const Character *c = &app->pack->characters[app->character];
    if (in->b) {
        if (app->picked_count) app->picked_count--;
        else { show(app, TITLE); app->cursor = app->character; }
        return;
    }
    if (!browse(app, in, c->choice_count, starters_per_row(app), app_starter_box)) return;
    app->picked[app->picked_count++] = c->choices[app->cursor];
    ping(app);
    if (app->picked_count < c->picks) return;
    show(app, DANGER_SCREEN);
    app->cursor = app->danger;
}

static void danger(App *app, const Input *in) {
    int count = app->pack->danger_count, at = app->cursor;
    if (in->b) { show(app, TITLE); app->cursor = app->character; return; }
    if (in->left || in->right) at ^= 1;
    if (in->up) at -= 2;
    if (in->down) at += 2;
    if (at >= 0 && at <= count) app->cursor = at;
    if (in->x) app->endless = !app->endless;
    bool go = in->a;
    for (int i = 0; i <= count; i++)
        if (inside(app_danger_box(app, i), in)) { go |= app->cursor == i || i == count; app->cursor = i; }
    if (!go || app->time < 0.15f) return;
    if (app->cursor == count) { app->endless = !app->endless; return; }
    app->danger = app->cursor;
    app->seed = app->seed * 1664525u + 1013904223u + (uint32_t)(app->time * 1000);
    run_start(&app->run, app->pack, app->character, app->picked, app->picked_count, app->danger, app->seed);
    app->run.endless = app->endless;
    app->counted = false;
    start_fight(app);
}

/* Touching a weapon or item pauses and shows what it does. Touching it again
   goes back to the fight. */
static void look_at_things(App *app, const Input *in) {
    int found = -1;
    if (app->game.phase != FIGHTING) return;
    if (inside(app_page_box(), in)) app->item_page = (app->item_page + 1) % app_item_pages(app);
    for (int i = 0; i < app->run.weapon_count; i++) if (inside(app_held_box(app, i), in)) found = i;
    for (int i = 0; i < ITEMS_PER_PAGE; i++) {
        if (!inside(app_item_box(i), in)) continue;
        int item = app_item_at(app, i);
        if (item >= 0) found = MAX_HELD + item;
    }
    if (found < 0) return;
    app->paused = found != app->looking;
    app->looking = app->paused ? found : -1;
}

static void fight(App *app, const Input *in) {
    Game *g = &app->game;
    bool looking = app->looking >= 0;
    if (in->start || (app->paused && in->a) || (looking && in->b)) {
        app->paused = !app->paused;
        app->looking = -1;
        if (!app->paused) return;
    } else if (app->paused && !looking && in->select) { end_run(app, false); return; }
    else if (app->paused && !looking && in->x) { open_options(app); return; }
    else if (app->paused && !looking && in->b) { show(app, TITLE); app->cursor = app->character; return; }
    look_at_things(app, in);
    if (app->paused) return;
    game_step(g, in->stick);
    if (g->phase == DIED && g->phase_time > 1.2f) { end_run(app, false); return; }
    if (g->phase == CLEARED && (g->phase_time > 2.5f || (in->a && g->phase_time > 0.4f))) {
        if (app->run.wave >= app->pack->wave_count && !app->run.endless) { end_run(app, true); return; }
        if (app->run.beaten && !app->counted) add_result(app, true);
        next_screen(app);
    }
}

static void crate(App *app, const Input *in) {
    if (in->left || in->right) app->cursor = !app->cursor;
    int pick = in->a ? app->cursor : in->x ? 1 : -1;
    for (int i = 0; i < 2; i++) if (inside(app_crate_box(app, i), in)) pick = i;
    if (pick < 0) return;
    run_close_crate(&app->run, pick == 0);
    ping(app);
    next_screen(app);
}

static void level(App *app, const Input *in) {
    if (in->left || in->right) app->cursor ^= 1;
    if (in->up || in->down) app->cursor ^= 2;
    if ((in->y || inside(app_top_button(), in)) && run_reroll_choices(&app->run)) { ping(app); return; }
    bool go = in->a;
    for (int i = 0; i < OFFERS; i++)
        if (inside(app_card_box(app, i), in)) { go |= app->cursor == i; app->cursor = i; }
    if (!go || app->time < 0.25f) return;
    run_take_choice(&app->run, app->cursor);
    ping(app);
    next_screen(app);
}

static void move_in_shop(App *app, const Input *in) {
    int at = app->cursor, held = app->run.weapon_count;
    if (at < ON_WEAPON) {
        if (in->left || in->right) at ^= 1;
        if (in->down) at = at < 2 ? at + 2 : at == 2 && held ? ON_WEAPON : ON_GO;
        else if (in->up) at = at >= 2 ? at - 2 : ON_REROLL;
    } else if (at < ON_REROLL) {
        int slot = at - ON_WEAPON, row = weapons_per_row(app);
        if (in->left && slot > 0) at--;
        if (in->right) at = slot + 1 < held && (slot + 1) % row ? at + 1 : ON_GO;
        if (in->up) at = slot >= row ? at - row : 2;
        if (in->down && slot + row < held) at += row;
    } else if (at == ON_REROLL) {
        if (in->down) at = 1;
    } else {
        if (in->left) at = held ? ON_WEAPON + (held < weapons_per_row(app) ? held : weapons_per_row(app)) - 1 : 2;
        if (in->up) at = 3;
    }
    app->cursor = at;
}

static void shop(App *app, const Input *in) {
    Run *run = &app->run;
    move_in_shop(app, in);
    bool act = in->a;
    for (int i = 0; i < SHOP_PLACES; i++) {
        if (!inside(app_shop_box(app, i), in) || (i >= ON_WEAPON + run->weapon_count && i < ON_REROLL)) continue;
        act |= app->cursor == i || i == ON_REROLL;      /* touch once to look, again to choose */
        app->cursor = i;
    }
    int at = app->cursor;
    if (at < ON_WEAPON) {
        Offer *offer = &run->offers[at];
        if (act && run_buy(run, at)) ping(app);
        else if (in->x && run_ban(run, at)) ping(app);
        else if (in->y && !offer->sold && offer->index >= 0) offer->locked = !offer->locked;
    } else if (at < ON_REROLL) {
        int slot = at - ON_WEAPON;
        if ((act && run_combine(run, slot)) || (in->x && run_recycle(run, slot))) ping(app);
        if (app->cursor >= ON_WEAPON + run->weapon_count) app->cursor = ON_WEAPON + run->weapon_count - 1;
    } else if (at == ON_REROLL) {
        if (act && run_reroll(run)) ping(app);
    } else if (in->x && run_next_wave(run) <= app->pack->wave_count) {
        run->endless = app->endless = !run->endless;
    } else if (act) {
        run_leave_shop(run);
        start_fight(app);
    }
}

void app_step(App *app, const Input *in) {
    app->time += STEP;
    switch (app->screen) {
        case MENU: menu(app, in); break;
        case OPTIONS: options(app, in); break;
        case TITLE: title(app, in); break;
        case WEAPON_SCREEN: choose_weapon(app, in); break;
        case DANGER_SCREEN: danger(app, in); break;
        case FIGHT: fight(app, in); break;
        case CRATE_SCREEN: crate(app, in); break;
        case LEVEL_SCREEN: level(app, in); break;
        case SHOP: shop(app, in); break;
        case WON_RUN:
        case LOST_RUN: if (app->time > 0.5f && (in->a || in->touched)) { show(app, TITLE); app->cursor = app->character; } break;
    }
}
