/* Moves between screens and turns buttons and touches into actions. */
#ifndef APP_H
#define APP_H

#include "coop.h"
#include "game.h"
#include "goals.h"

#define ITEMS_PER_PAGE 15       /* on the bottom screen during a fight */

typedef enum { MENU, OPTIONS, TITLE, WEAPON_SCREEN, DANGER_SCREEN, FIGHT, CRATE_SCREEN, LEVEL_SCREEN, SHOP, WON_RUN, LOST_RUN,
               COLLECTION, UNLOCK_SCREEN, COOP_MENU, COOP_LOOK, COOP_WAIT, COOP_LOST } Screen;     /* saved runs remember these numbers, so new ones go last */

enum { ON_MUSIC, ON_SOUNDS, ON_RESOLUTION, ON_ZOOM, ON_BACK, OPTION_PLACES };

enum { ON_START, ON_COOP, ON_COLLECTION, ON_OPTIONS, ON_EXIT, ON_UNLOCK, MENU_PLACES };
/* On the unlock screen. When it asks if you're sure, "no" is where the reset button was. */
enum { ON_EVERYTHING, ON_RESET, ON_UNLOCK_BACK, UNLOCK_PLACES, ON_NO = ON_RESET, ON_YES = ON_UNLOCK_BACK };
enum { ON_HOST, ON_JOIN, ON_COOP_BACK, COOP_PLACES };     /* the same boxes as on the unlock screen */
#define SHELF_PLACES 54         /* things on one page of the collection */
#define NEWS 24
#define NEWS_SECONDS 3.5f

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

/* The hidden two-player test: SELECT on the Danger screen. A computer plays along,
   nothing is saved, and the screen shows how much work a fight is. */
enum { NO_TEST, TEST_FROM_START, TEST_LATE, TESTS };
#define TEST_WAVE 17            /* where TEST_LATE starts */
typedef struct { float game, worst_game, drawing, worst_drawing; int frames, slow; } Work;     /* times in milliseconds */

typedef struct {
    const Pack *pack;
    Screen screen;
    bool paused, quit;
    int cursor;
    int looking;                    /* in a paused fight: a held weapon, or MAX_HELD + an item. -1 for nothing */
    int item_page;
    int character, danger;          /* chosen for the next run */
    bool asking, was_reset;         /* on the unlock screen: about erasing your progress */
    bool endless;                   /* wanted, but only where app_endless_open says so */
    int best_before;                /* hardest level won before the run that just ended */
    int picked[MAX_HELD], picked_count;     /* weapons, or one item, to start with */
    SavedRun saved;
    Records records;
    Progress progress;
    int news[NEWS], news_count;     /* goals just reached, shown one after the other */
    float news_time;
    int look_wait;
    bool weapon_shelf;              /* the collection shows weapons, not items */
    int shelf[MAX_WEAPONS], shelf_count, shelf_page;
    bool has_saved;
    bool write_run, erase_run, write_records, write_options, write_progress;       /* asks main.c to do it */
    bool counted;                   /* this run's win is in the records */
    Screen came_from;               /* where the options go back to */
    Options options;
    bool no_high;                   /* high resolution was tried but can't be used */
    float time;                     /* on this screen */
    uint32_t seed;
    Coop coop;
    bool strong;                    /* a New 3DS */
    bool unsaved;                   /* this run was played together, so it can't be continued later */
    bool playing;                   /* a co-op run has started and isn't over */
    const char *lost;               /* why the connection ended */
    Screen lost_from;
    Run run, partner;
    int test;
    Work work;                      /* main.c measures this */
    Game game;
    Noises noises;
} App;

void app_start(App *app, const Pack *pack, uint32_t seed);
void app_step(App *app, const Input *input);
/* For playing together: before and after the steps of every frame. clock is in microseconds. */
void app_receive(App *app, uint32_t clock);
void app_send(App *app, uint32_t clock);
bool app_high(const App *app);      /* whether to use high resolution now. Too slow for co-op on an old 3DS */
void app_loaded(App *app, bool strong);     /* after main.c filled in what it read. strong: a New 3DS */
void app_keep(App *app);            /* before quitting: keeps the shop as you left it */

/* Where things are on the bottom screen, shared with the drawing code */
Box app_menu_box(const App *app, int index);        /* start, options, exit */
Box app_option_box(const App *app, int place);
Box app_option_control(int place);                  /* the part of it you change */
Box app_unlock_box(const App *app, int index);      /* unlocks everything or not, reset, back */
Box app_shelf_tab(int index);                       /* items, weapons, next page */
Box app_face_box(const App *app, int index);
Box app_starter_box(const App *app, int index);
Box app_danger_box(const App *app, int index);      /* the one after the last danger turns endless on */
Box app_card_box(const App *app, int index);
Box app_shop_box(const App *app, int place);
Box app_crate_box(const App *app, int index);       /* 0 keeps the item, 1 recycles it */
Box app_top_button(void);                           /* rerolls */
int app_weapon_places(const App *app);              /* boxes for weapons in the shop */

bool app_open(const App *app, int goal_number);     /* false if it still has to be unlocked */
bool app_choice_open(const App *app, int choice);   /* the same for something to start with */
bool app_danger_open(const App *app, int danger);   /* each level opens after a win on the one before */
bool app_endless_open(const App *app, int danger);  /* after a win on that level */
int app_shelf_pages(const App *app);
int app_shelf_at(const App *app, int place);        /* an item or weapon, or -1 */
void app_goals_met(const App *app, int *done, int *all);

Box app_held_box(const App *app, int slot);         /* these three are for the fight */
Box app_item_box(int place);
Box app_page_box(void);
int app_item_pages(const App *app);
int app_item_at(const App *app, int place);     /* the item shown there on this page, or -1 */

#endif
