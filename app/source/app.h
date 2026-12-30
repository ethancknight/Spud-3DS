/* Moves between screens and turns buttons and touches into actions. */
#ifndef APP_H
#define APP_H

#include "game.h"
#include "save.h"

#define ITEMS_PER_PAGE 15       /* on the bottom screen during a fight */

typedef enum { MENU, OPTIONS, TITLE, WEAPON_SCREEN, DANGER_SCREEN, FIGHT, CRATE_SCREEN, LEVEL_SCREEN, SHOP, WON_RUN, LOST_RUN } Screen;

enum { ON_MUSIC, ON_SOUNDS, ON_RESOLUTION, ON_ZOOM, ON_BACK, OPTION_PLACES };

/* Places in the shop the cursor can be */
enum { ON_OFFER = 0, ON_WEAPON = OFFERS, ON_REROLL = OFFERS + MAX_HELD, ON_GO, SHOP_PLACES };

typedef struct {
    Vec stick;                      /* direction to walk, length 0 to 1 */
    bool a, b, x, y, start, select; /* pressed just now */
    bool left, right, up, down;
    bool touched;                   /* the bottom screen was touched just now */
    float touch_x, touch_y;
} Input;

typedef struct { float x, y, w, h; } Box;

typedef struct {
    const Pack *pack;
    Screen screen;
    bool paused, quit;
    int cursor;
    int looking;                    /* in a paused fight: a held weapon, or MAX_HELD + an item. -1 for nothing */
    int item_page;
    int character, danger;          /* chosen for the next run */
    bool endless;
    int picked[MAX_HELD], picked_count;     /* weapons, or one item, to start with */
    SavedRun saved;
    Records records;
    bool has_saved;
    bool write_run, erase_run, write_records, write_options;       /* asks main.c to do it */
    bool counted;                   /* this run's win is in the records */
    Screen came_from;               /* where the options go back to */
    Options options;
    bool no_high;                   /* high resolution was tried but can't be used */
    float time;                     /* on this screen */
    uint32_t seed;
    Run run;
    Game game;
    Noises noises;
} App;

void app_start(App *app, const Pack *pack, uint32_t seed);
void app_step(App *app, const Input *input);
void app_loaded(App *app, bool strong);     /* after main.c filled in what it read. strong: a New 3DS */
void app_keep(App *app);            /* before quitting: keeps the shop as you left it */

/* Where things are on the bottom screen, shared with the drawing code */
Box app_menu_box(const App *app, int index);        /* start, options, exit */
Box app_option_box(const App *app, int place);
Box app_option_control(int place);                  /* the part of it you change */
Box app_face_box(const App *app, int index);
Box app_starter_box(const App *app, int index);
Box app_danger_box(const App *app, int index);      /* the one after the last danger turns endless on */
Box app_card_box(const App *app, int index);
Box app_shop_box(const App *app, int place);
Box app_crate_box(const App *app, int index);       /* 0 keeps the item, 1 recycles it */
Box app_top_button(void);                           /* rerolls */
int app_weapon_places(const App *app);              /* boxes for weapons in the shop */

Box app_held_box(const App *app, int slot);         /* these three are for the fight */
Box app_item_box(int place);
Box app_page_box(void);
int app_item_pages(const App *app);
int app_item_at(const App *app, int place);     /* the item shown there on this page, or -1 */

#endif
