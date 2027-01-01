#include "app.h"
#include "helper.h"

#include <string.h>

#define FACES_PER_ROW 9
#define STARTERS_PER_ROW 6

Box app_menu_box(const App *app, int i) { (void)app; return i == ON_UNLOCK ? (Box){8, 8, 40, 40} : (Box){70, 8 + (float)i * 46, 180, 40}; }
Box app_unlock_box(const App *app, int i) { (void)app; return (Box){40, 104 + (float)i * 45, 240, 39}; }
Box app_shelf_tab(int i) { return (Box){4 + (float)i * 105, 2, 102, 22}; }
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

/* ---- unlocking --------------------------------------------------------------- */

bool app_open(const App *app, int goal_number) { return goals_open(&app->progress, app->pack, goal_number); }

/* A win on a harder level counts for the easier ones. */
bool app_danger_open(const App *app, int level) { return app->progress.everything || level <= save_best_danger(&app->records) + 1; }
bool app_endless_open(const App *app, int level) { return app->progress.everything || level <= save_best_danger(&app->records); }

static void open_danger_screen(App *app);

static int choice_goal(const App *app, int choice) {
    const Character *c = &app->pack->characters[app->character];
    return c->picks_items ? app->pack->items[c->choices[choice]].goal : app->pack->weapons[c->choices[choice]].goal;
}

/* Nobody is left without anything to start with. */
bool app_choice_open(const App *app, int choice) {
    bool any = false;
    for (int i = 0; i < app->pack->characters[app->character].choice_count; i++) any |= app_open(app, choice_goal(app, i));
    return !any || app_open(app, choice_goal(app, choice));
}

void app_goals_met(const App *app, int *done, int *all) {
    *all = app->pack->goal_count;
    *done = 0;
    for (int i = 0; i < *all; i++) *done += goals_done(&app->progress, app->pack, i);
}

/* Looks for goals that were just reached. quiet: without telling the player. */
static void look_for_goals(App *app, bool quiet) {
    int fresh[NEWS];
    if (app->test) return;
    bool playing = app->screen >= FIGHT && app->screen <= LOST_RUN;
    int found = goals_look(&app->progress, app->pack, playing ? &app->run : NULL, &app->records, fresh, NEWS);
    if (!found) return;
    app->write_progress = true;
    if (quiet) return;
    if (!app->news_count) app->news_time = 0;
    for (int i = 0; i < found && i < NEWS && app->news_count < NEWS; i++) app->news[app->news_count++] = fresh[i];
    noise_effect(&app->noises, app->pack, FX_LEVEL, 0);
}

static void run_news(App *app) {
    if (++app->look_wait >= 30) { app->look_wait = 0; look_for_goals(app, false); }     /* twice a second */
    if (!app->news_count || (app->news_time += STEP) < NEWS_SECONDS) return;
    app->news_time = 0;
    app->news_count--;
    memmove(app->news, app->news + 1, (size_t)app->news_count * sizeof app->news[0]);
}

/* ---- the collection ---------------------------------------------------------- */

int app_shelf_pages(const App *app) { return app->shelf_count ? (app->shelf_count + SHELF_PLACES - 1) / SHELF_PLACES : 1; }

int app_shelf_at(const App *app, int place) {
    place += app->shelf_page * SHELF_PLACES;
    return place < app->shelf_count ? app->shelf[place] : -1;
}

/* Items by rarity. Weapons once each, as their lowest tier. */
static void fill_shelf(App *app, bool weapons) {
    const Pack *p = app->pack;
    app->weapon_shelf = weapons;
    app->shelf_count = app->shelf_page = app->cursor = 0;
    if (!weapons) {
        for (int tier = 0; tier < 4; tier++)
            for (int i = 0; i < p->item_count; i++) if (p->items[i].tier == tier) app->shelf[app->shelf_count++] = i;
        return;
    }
    for (int i = 0; i < p->weapon_count; i++) {
        bool lowest = p->weapons[i].tier >= 0;
        for (int n = 0; lowest && n < p->weapon_count; n++)
            lowest = p->weapons[n].family != p->weapons[i].family || p->weapons[n].tier < 0 || p->weapons[n].tier >= p->weapons[i].tier;
        if (lowest) app->shelf[app->shelf_count++] = i;
    }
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
    if (app->test || app->unsaved) return;
    save_run(&app->saved, &app->run, screen);
    app->has_saved = app->write_run = true;
    app->erase_run = false;
}

static void add_result(App *app, bool won) {
    const Run *run = &app->run;
    if (app->test) return;
    app->best_before = save_best_danger(&app->records);
    int last = app->pack->wave_count, survived = run->wave > last ? run->wave - 1 : 0;
    save_result(&app->records, app->pack->characters[run->character].name, won && !app->counted, run->danger, survived);
    app->counted |= won;
    app->write_records = app->write_progress = true;
    app->run.feats.won |= won;
    look_for_goals(app, false);
}

/* Once the last bosses are dead, an endless run counts as won however it ends. */
static void end_run(App *app, bool won) {
    won |= app->run.beaten;
    if (app->test) { show(app, won ? WON_RUN : LOST_RUN); return; }
    add_result(app, won);
    app->playing = false;
    if (!app->unsaved) {
        app->has_saved = app->write_run = false;
        app->erase_run = true;
    }
    show(app, won ? WON_RUN : LOST_RUN);
}

static void coop_wait(App *app);

/* After a fight: crates first, then level-ups, then the shop. */
static void next_screen(App *app) {
    Run *run = &app->run;
    Screen next = SHOP;
    if (!app->test) {
        look_for_goals(app, false);
        app->write_progress = true;
    }
    if (run->crates_waiting + run->red_crates_waiting > 0) {
        run_open_crate(run);
        next = CRATE_SCREEN;
    } else if (run->levels_waiting > 0) {
        run_roll_choices(run);
        next = LEVEL_SCREEN;
    } else if (app->coop.on) {      /* the shop opens for both at once */
        app->coop.place = CHOSEN;
        show(app, COOP_WAIT);
        coop_wait(app);
        return;
    } else run_open_shop(run);
    show(app, next);
    keep_run(app, next);
}

/* Both systems do exactly this, with the same two runs: the host's comes first. */
static void start_coop_fight(App *app) {
    Run *first = app->coop.host ? &app->run : &app->partner, *second = app->coop.host ? &app->partner : &app->run;
    if (second->wave < first->wave) first->wave = second->wave;     /* one Hourglass turns back time for both */
    run_join(second, first);
    app->endless = first->endless;
    show(app, FIGHT);
    memset(&app->work, 0, sizeof app->work);
    game_start(&app->game, first, second, &app->noises);
    app->game.seat = !app->coop.host;
    app->game.me = &app->game.players[app->game.seat];
    app->playing = true;
    coop_begin_fight(&app->coop);
}

static void start_fight(App *app) {
    show(app, FIGHT);
    keep_run(app, FIGHT);           /* coming back later starts this wave again */
    if (app->test) {
        if (app->partner.wave < app->run.wave) helper_shop(&app->partner);
        run_join(&app->partner, &app->run);
        memset(&app->work, 0, sizeof app->work);
    }
    game_start(&app->game, &app->run, app->test ? &app->partner : NULL, &app->noises);
}

void app_start(App *app, const Pack *pack, uint32_t seed) {
    memset(app, 0, sizeof *app);
    app->pack = pack;
    app->seed = seed ? seed : 1;
    show(app, MENU);
}

void app_loaded(App *app, bool strong) {
    app->strong = strong;
    save_options_check(&app->options, app->pack, strong);
    app->has_saved = save_run_fits(&app->saved, app->pack);
    save_records_check(&app->records);
    goals_check(&app->progress);
    look_for_goals(app, true);      /* wins from before there was anything to unlock */
}

void app_keep(App *app) { if (app->screen == CRATE_SCREEN || app->screen == LEVEL_SCREEN || app->screen == SHOP) keep_run(app, app->screen); }

/* One goal is about leaving in the last seconds of a wave and playing it again. */
static const Goal *leaving_goal(const App *app) {
    for (int i = 0; i < app->pack->goal_count; i++) if (app->pack->goals[i].kind == TRY_AGAIN) return &app->pack->goals[i];
    return NULL;
}

static void leave_wave(App *app) {
    const Goal *goal = leaving_goal(app);
    const Game *g = &app->game;
    if (app->test) return;
    app->progress.left_late = goal && g->phase == FIGHTING && app->run.wave >= goal->second && g->length - g->time <= (float)goal->first;
    app->write_progress = true;
}

static void try_again(App *app) {
    const Goal *goal = leaving_goal(app);
    app->progress.left_late = false;
    app->run.feats.came_back = goal && app->saved.screen == FIGHT;
    app->write_progress = true;
}

static void go_on(App *app) {
    app->test = NO_TEST;
    app->unsaved = false;
    app->run = app->saved.run;
    app->run.pack = app->pack;
    if (app->progress.left_late) try_again(app);
    goals_prepare(&app->progress, &app->run);
    app->character = app->run.character;
    app->danger = app->run.danger;
    app->endless = app->run.endless;
    app->counted = app->run.wave > app->pack->wave_count;
    if (app->saved.screen == FIGHT) start_fight(app);
    else show(app, (Screen)app->saved.screen);
}

static void leave_coop(App *app) {
    coop_close(&app->coop);
    app->playing = false;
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
    app->cursor = app->screen == MENU ? ON_OPTIONS : 0;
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
    Input rest = *in;
    /* The little lock is up in the corner, left of everything else. */
    if (in->left) app->cursor = ON_UNLOCK;
    else if (app->cursor == ON_UNLOCK && (in->right || in->down || in->up)) app->cursor = ON_START;
    else if (in->down) app->cursor = (app->cursor + 1) % ON_UNLOCK;
    else if (in->up) app->cursor = (app->cursor + ON_UNLOCK - 1) % ON_UNLOCK;
    rest.left = rest.right = rest.up = rest.down = false;
    if (inside(app_menu_box(app, ON_UNLOCK), in)) app->cursor = ON_UNLOCK;      /* one touch is enough */
    if (!browse(app, &rest, MENU_PLACES, 1, app_menu_box)) return;
    if (app->cursor == ON_COOP) { show(app, COOP_MENU); app->lost = NULL; }
    else if (app->cursor == ON_START) { show(app, TITLE); app->cursor = app->character; }
    else if (app->cursor == ON_COLLECTION) { show(app, COLLECTION); fill_shelf(app, false); }
    else if (app->cursor == ON_OPTIONS) open_options(app);
    else if (app->cursor == ON_UNLOCK) { show(app, UNLOCK_SCREEN); app->cursor = ON_UNLOCK_BACK; app->asking = app->was_reset = false; }
    else app->quit = true;
}

/* Like the first time the game was started, but with the same options. */
static void reset_progress(App *app) {
    memset(&app->records, 0, sizeof app->records);
    memset(&app->progress, 0, sizeof app->progress);
    memset(&app->saved, 0, sizeof app->saved);
    save_records_check(&app->records);
    goals_check(&app->progress);
    app->has_saved = app->write_run = app->endless = false;
    app->character = app->danger = app->news_count = 0;
    app->write_records = app->write_progress = app->erase_run = true;
}

static void unlock_menu(App *app, const Input *in) {
    int first = app->asking ? ON_NO : ON_EVERYTHING;
    bool chosen = in->a && app->time > 0.15f;
    if (in->up && app->cursor > first) app->cursor--;
    if (in->down && app->cursor < UNLOCK_PLACES - 1) app->cursor++;
    for (int i = first; i < UNLOCK_PLACES; i++)
        if (inside(app_unlock_box(app, i), in)) { app->cursor = i; chosen = app->time > 0.15f; }      /* one touch is enough */
    if (app->asking) {
        if (!chosen && !in->b) return;
        if (chosen && app->cursor == ON_YES) { reset_progress(app); app->was_reset = true; }
        app->asking = false;
        app->cursor = app->was_reset ? ON_UNLOCK_BACK : ON_RESET;
        app->time = 0;
        ping(app);
    } else if (chosen && app->cursor == ON_EVERYTHING) {
        app->progress.everything = !app->progress.everything;
        app->write_progress = true;
        app->was_reset = false;
        ping(app);
    } else if (chosen && app->cursor == ON_RESET) {
        app->asking = true;
        app->was_reset = false;
        app->cursor = ON_NO;
        app->time = 0;
    } else if (chosen || in->b) { show(app, MENU); app->cursor = ON_UNLOCK; }
}

static void turn_page(App *app, int way) {
    int pages = app_shelf_pages(app);
    app->shelf_page = (app->shelf_page + way + pages) % pages;
    int left = app->shelf_count - app->shelf_page * SHELF_PLACES;
    if (app->cursor >= left) app->cursor = left - 1;
}

static void collection(App *app, const Input *in) {
    if (in->b || in->start) { show(app, MENU); app->cursor = ON_COLLECTION; return; }
    for (int i = 0; i < 2; i++) if (inside(app_shelf_tab(i), in) && app->weapon_shelf != (i == 1)) { fill_shelf(app, i == 1); return; }
    if (in->x) { fill_shelf(app, !app->weapon_shelf); return; }
    if (in->y || inside(app_shelf_tab(2), in)) { turn_page(app, 1); return; }
    int count = 0, column = app->cursor % FACES_PER_ROW;
    while (count < SHELF_PLACES && app_shelf_at(app, count) >= 0) count++;
    /* Walking off the side turns the page. */
    if (app_shelf_pages(app) > 1 && in->left && column == 0) { app->cursor += FACES_PER_ROW - 1; turn_page(app, -1); return; }
    if (app_shelf_pages(app) > 1 && in->right && (column == FACES_PER_ROW - 1 || app->cursor == count - 1)) { app->cursor -= column; turn_page(app, 1); return; }
    browse(app, in, count, FACES_PER_ROW, app_face_box);
}

static void title(App *app, const Input *in) {
    if (in->b) { if (app->coop.on) leave_coop(app); show(app, MENU); return; }
    if (app->has_saved && !app->coop.on && (in->x || inside((Box){0, 0, 320, 25}, in))) { go_on(app); return; }
    if (!browse(app, in, app->pack->character_count, FACES_PER_ROW, app_face_box)) return;
    if (!app_open(app, app->pack->characters[app->cursor].goal)) return;       /* the top screen says how to unlock it */
    app->character = app->cursor;
    app->picked_count = 0;
    Run look;                   /* some characters can't hold weapons */
    run_start(&look, app->pack, app->character, NULL, 0, 0, 1);
    const Character *c = &app->pack->characters[app->character];
    bool armed = c->choice_count > 0 && (c->picks_items || run_slots(&look) > look.weapon_count);
    if (armed) show(app, WEAPON_SCREEN);
    else open_danger_screen(app);
}

static void choose_weapon(App *app, const Input *in) {
    const Character *c = &app->pack->characters[app->character];
    if (in->b) {
        if (app->picked_count) app->picked_count--;
        else { show(app, TITLE); app->cursor = app->character; }
        return;
    }
    if (!browse(app, in, c->choice_count, starters_per_row(app), app_starter_box) || !app_choice_open(app, app->cursor)) return;
    app->picked[app->picked_count++] = c->choices[app->cursor];
    ping(app);
    if (app->picked_count < c->picks) return;
    open_danger_screen(app);
}

static void open_danger_screen(App *app) {
    if (app->coop.on && !app->coop.host) {      /* the host decides */
        app->coop.place = CHOSEN;
        show(app, COOP_WAIT);
        return;
    }
    app->test = NO_TEST;
    show(app, DANGER_SCREEN);
    while (app->danger > 0 && !app_danger_open(app, app->danger)) app->danger--;
    app->cursor = app->danger;
}

static void danger(App *app, const Input *in) {
    int count = app->pack->danger_count, at = app->cursor;
    if (in->b) { app->test = NO_TEST; show(app, TITLE); app->cursor = app->character; return; }
    if (in->select && !app->coop.on) app->test = (app->test + 1) % TESTS;
    if (in->left || in->right) at ^= 1;
    if (in->up) at -= 2;
    if (in->down) at += 2;
    if (at >= 0 && at <= count) app->cursor = at;
    bool go = in->a, turn = in->x;
    for (int i = 0; i <= count; i++)
        if (inside(app_danger_box(app, i), in)) { go |= app->cursor == i || i == count; app->cursor = i; }
    if (app->cursor < count) {
        if (!app_danger_open(app, app->cursor)) return;     /* the top screen says how to open it */
        app->danger = app->cursor;                          /* the endless button is about this one */
    } else turn |= go && app->time > 0.15f;
    if (turn && app_endless_open(app, app->danger)) app->endless = !app->endless;
    if (!go || app->cursor == count || app->time < 0.15f) return;
    app->seed = app->seed * 1664525u + 1013904223u + (uint32_t)(app->time * 1000);
    run_start(&app->run, app->pack, app->character, app->picked, app->picked_count, app->danger, app->seed);
    app->run.endless = app->endless && app_endless_open(app, app->danger);
    app->counted = app->progress.left_late = false;
    goals_prepare(&app->progress, &app->run);
    app->unsaved = app->coop.on;
    if (app->coop.on) {
        coop_ready(&app->coop, &app->run);
        show(app, COOP_WAIT);
        return;
    }
    if (app->test) {
        run_start(&app->partner, app->pack, app->character, app->picked, app->picked_count, app->danger, app->seed + 1);
        if (app->test == TEST_LATE) {
            helper_skip_to(&app->run, TEST_WAVE);
            helper_skip_to(&app->partner, TEST_WAVE);
        }
    }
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

/* What comes after a fight that's over. skip: someone pressed A. True if the screen changed. */
static bool after_fight(App *app, bool skip) {
    const Game *g = &app->game;
    bool won = g->phase == CLEARED;
    if (g->phase == FIGHTING || (g->phase == DIED && g->phase_time <= 1.2f)) return false;
    if (won && !(g->phase_time > 2.5f && !app->test) && !(skip && g->phase_time > 0.4f)) return false;
    if (app->coop.on) coop_next_round(&app->coop);
    if (!won) { end_run(app, false); return true; }
    if (app->run.wave >= app->pack->wave_count && !app->run.endless) { end_run(app, true); return true; }
    if (app->run.beaten && !app->counted) add_result(app, true);
    next_screen(app);
    return true;
}

/* Pausing is a press like any other here, so both systems stop at the same step. */
static void coop_fight(App *app, const Input *in) {
    Press both[MAX_PLAYERS];
    bool fighting = app->game.phase == FIGHTING;
    int buttons = in->a && !fighting ? PRESS_SKIP : 0;
    if (app->paused && app->looking < 0 && in->x) { open_options(app); return; }
    if (app->paused && app->looking < 0 && in->select) { leave_coop(app); show(app, MENU); return; }
    if (in->start || (app->paused && (in->a || (app->looking >= 0 && in->b)))) buttons |= PRESS_PAUSE;
    else {
        bool was = app->paused;
        int before = app->looking;
        look_at_things(app, in);        /* touching something shows it, and touching it again goes on */
        if (app->looking != before && was != app->paused) buttons |= PRESS_PAUSE;
        app->paused = was;
    }
    if (!coop_press(&app->coop, in->stick, buttons, both)) return;
    if ((both[0].buttons | both[1].buttons) & PRESS_PAUSE) {
        app->paused = !app->paused;
        if (!app->paused) app->looking = -1;
    }
    if (!app->paused) {
        Vec sticks[MAX_PLAYERS];
        for (int i = 0; i < MAX_PLAYERS; i++) sticks[i] = (Vec){(float)both[i].x / 100, (float)both[i].y / 100};
        game_step(&app->game, sticks);
    }
    coop_stepped(&app->coop, &app->game);
    if (!app->paused) after_fight(app, (both[0].buttons | both[1].buttons) & PRESS_SKIP);
}

static void fight(App *app, const Input *in) {
    if (app->coop.on) { coop_fight(app, in); return; }
    Game *g = &app->game;
    bool looking = app->looking >= 0;
    if (in->start || (app->paused && in->a) || (looking && in->b)) {
        app->paused = !app->paused;
        app->looking = -1;
        if (!app->paused) return;
    } else if (app->paused && !looking && in->select) { end_run(app, false); return; }
    else if (app->paused && !looking && in->x) { open_options(app); return; }
    else if (app->paused && !looking && in->b && !app->unsaved) { leave_wave(app); app->test = NO_TEST; show(app, TITLE); app->cursor = app->character; return; }
    look_at_things(app, in);
    if (app->paused) return;
    Vec sticks[MAX_PLAYERS] = {{0, 0}};
    sticks[g->seat] = in->stick;
    if (app->test) sticks[1] = helper_walk(g, 1);
    game_step(g, sticks);
    after_fight(app, in->a);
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
        else if (in->y && !offer->sold && offer->index >= 0) { offer->locked = !offer->locked; run->feats.locked |= offer->locked; }
    } else if (at < ON_REROLL) {
        int slot = at - ON_WEAPON;
        if ((act && run_combine(run, slot)) || (in->x && run_recycle(run, slot))) ping(app);
        if (app->cursor >= ON_WEAPON + run->weapon_count) app->cursor = ON_WEAPON + run->weapon_count - 1;
    } else if (at == ON_REROLL) {
        if (act && run_reroll(run)) ping(app);
    } else if (in->x && app->coop.on && !app->coop.host) {      /* endless is up to the host */
    } else if (in->x && run_next_wave(run) <= app->pack->wave_count) {
        if (run->endless || app_endless_open(app, run->danger)) run->endless = app->endless = !run->endless;
    } else if (act) {
        run_leave_shop(run);
        if (app->coop.on) {
            coop_ready(&app->coop, run);
            show(app, COOP_WAIT);
        } else start_fight(app);
    }
}

/* ---- playing together ---------------------------------------------------------- */

static void coop_menu(App *app, const Input *in) {
    if (in->b) { show(app, MENU); app->cursor = ON_COOP; return; }
    if (!browse(app, in, COOP_PLACES, 1, app_unlock_box)) return;
    if (app->cursor == ON_COOP_BACK) { show(app, MENU); app->cursor = ON_COOP; return; }
    coop_open(&app->coop, app->cursor == ON_HOST, app->pack->mark);
    show(app, COOP_LOOK);
}

static void coop_look(App *app, const Input *in) {
    if (in->b) { leave_coop(app); show(app, COOP_MENU); return; }
    if (!app->coop.met) return;
    show(app, TITLE);
    app->cursor = app->character;
}

/* Goes on as soon as the other player is where you are. */
static void coop_wait(App *app) {
    Coop *c = &app->coop;
    if (c->place == CHOSEN && !app->playing) {      /* the host's run says which Danger level */
        if (!coop_take(c, app->pack, &app->partner)) return;
        app->danger = app->partner.danger;
        app->seed = app->seed * 1664525u + 1013904223u + (uint32_t)(app->time * 1000);
        run_start(&app->run, app->pack, app->character, app->picked, app->picked_count, app->danger, app->seed);
        app->counted = app->progress.left_late = false;
        goals_prepare(&app->progress, &app->run);
        app->unsaved = true;
        coop_ready(c, &app->run);
    }
    if (c->place == CHOSEN) {
        if (!coop_reached(c, CHOSEN)) return;
        run_open_shop(&app->run);
        show(app, SHOP);
    } else if (coop_take(c, app->pack, &app->partner)) start_coop_fight(app);
}

/* The connection ended. You can finish the run alone. */
static void coop_lost(App *app, const Input *in) {
    Game *g = &app->game;
    if (app->time < 0.5f) return;
    if (in->b || (in->a && !app->playing)) { app->playing = false; show(app, MENU); return; }
    if (!in->a) return;
    Place place = app->coop.place;
    if (app->lost_from == COOP_WAIT && place == READY) { start_fight(app); return; }
    if (app->lost_from == COOP_WAIT) { run_open_shop(&app->run); show(app, SHOP); return; }
    show(app, app->lost_from == OPTIONS ? FIGHT : app->lost_from);
    if (app->screen != FIGHT) return;
    app->paused = g->phase == FIGHTING;
    Player *other = &g->players[!g->seat];
    if (other->down) return;
    other->down = true;
    other->health = other->walk = 0;
    if (g->phase == FIGHTING && g->players[g->seat].down) { g->phase = DIED; g->phase_time = 0; }
}

void app_receive(App *app, uint32_t clock) {
    Coop *c = &app->coop;
    if (!c->on) return;
    coop_receive(c, clock);
    if (!c->gone) return;
    app->lost = c->problem;
    app->lost_from = app->screen;
    coop_close(c);
    /* A finished run stays on the screen, and so do its results. */
    if (app->screen == COOP_LOOK) show(app, COOP_MENU);
    else if (app->screen != WON_RUN && app->screen != LOST_RUN) show(app, COOP_LOST);
}

void app_send(App *app, uint32_t clock) { coop_send(&app->coop, clock); }

bool app_high(const App *app) {
    bool together = app->coop.on || app->playing || app->screen == COOP_MENU;
    return app->options.high && (app->strong || !together);
}

void app_step(App *app, const Input *in) {
    app->time += STEP;
    run_news(app);
    switch (app->screen) {
        case MENU: menu(app, in); break;
        case OPTIONS: options(app, in); break;
        case COLLECTION: collection(app, in); break;
        case UNLOCK_SCREEN: unlock_menu(app, in); break;
        case TITLE: title(app, in); break;
        case WEAPON_SCREEN: choose_weapon(app, in); break;
        case DANGER_SCREEN: danger(app, in); break;
        case FIGHT: fight(app, in); break;
        case CRATE_SCREEN: crate(app, in); break;
        case LEVEL_SCREEN: level(app, in); break;
        case SHOP: shop(app, in); break;
        case COOP_MENU: coop_menu(app, in); break;
        case COOP_LOOK: coop_look(app, in); break;
        case COOP_WAIT:
            if (in->select) { leave_coop(app); show(app, MENU); }
            else coop_wait(app);
            break;
        case COOP_LOST: coop_lost(app, in); break;
        case WON_RUN:
        case LOST_RUN: if (app->time > 0.5f && (in->a || in->touched)) { app->test = NO_TEST; show(app, TITLE); app->cursor = app->character; } break;
    }
}
