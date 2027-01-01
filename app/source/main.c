/* The 3DS side: files, buttons, screens. No game rules live here. */
#include <3ds.h>
#include <citro2d.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "gfx_3ds.h"
#include "music_3ds.h"
#include "sound_3ds.h"
#include "view.h"

#define DATA_FILE "sdmc:/3ds/spud/data.pak"
#define RUN_FILE "sdmc:/3ds/spud/run.sav"
#define ART_FILE "sdmc:/3ds/spud/sharp.pak"
#define OPTIONS_FILE "sdmc:/3ds/spud/options.sav"
#define BEST_FILE "sdmc:/3ds/spud/best.sav"
#define PROGRESS_FILE "sdmc:/3ds/spud/unlocked.sav"
#define NEW_PROGRESS_FILE "sdmc:/3ds/spud/unlocked.new"

static Pack pack;       /* big, so kept off the small 3DS stack */
static App app;

static uint8_t *load_file(const char *path, size_t *size) {
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    uint8_t *data = NULL;
    long length = 0;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) > 0 && !fseek(file, 0, SEEK_SET) &&
        (data = malloc((size_t)length)) && fread(data, 1, (size_t)length, file) != (size_t)length) {
        free(data);
        data = NULL;
    }
    fclose(file);
    *size = (size_t)length;
    return data;
}

/* ---- saving ---------------------------------------------------------------- */

static void read_save(const char *path, void *to, size_t size) {
    FILE *file = fopen(path, "rb");
    if (!file) return;
    if (fread(to, 1, size, file) != size) memset(to, 0, size);
    fclose(file);
}

static bool write_save(const char *path, const void *from, size_t size) {
    FILE *file = fopen(path, "wb");
    if (!file) return false;
    bool ok = fwrite(from, 1, size, file) == size;
    return !fclose(file) && ok;
}

/* Unlocking takes many hours, so the old file only goes once the new one is
   safely written. If the power went out in between, the new one is still there. */
static void read_progress(void) {
    read_save(PROGRESS_FILE, &app.progress, sizeof app.progress);
    if (!goals_fits(&app.progress)) read_save(NEW_PROGRESS_FILE, &app.progress, sizeof app.progress);
}

static void write_progress(void) {
    goals_seal(&app.progress);
    if (!write_save(NEW_PROGRESS_FILE, &app.progress, sizeof app.progress)) return;
    remove(PROGRESS_FILE);
    rename(NEW_PROGRESS_FILE, PROGRESS_FILE);
}

static void do_saving(void) {
    if (app.erase_run) remove(RUN_FILE);
    if (app.write_run) write_save(RUN_FILE, &app.saved, sizeof app.saved);
    if (app.write_records) write_save(BEST_FILE, &app.records, sizeof app.records);
    if (app.write_options) write_save(OPTIONS_FILE, &app.options, sizeof app.options);
    if (app.write_progress) write_progress();
    app.write_progress = app.write_options = app.erase_run = app.write_run = app.write_records = false;
}

static void show_problem(const char *problem) {
    consoleInit(GFX_TOP, NULL);
    printf("\n  Can't start yet.\n\n  %s\n\n  Press START to quit.\n", problem);
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        gfxFlushBuffers();
        gfxSwapBuffers();
        gspWaitForVBlank();
    }
}

static Input read_input(void) {
    Input in = {0};
    circlePosition pad;
    touchPosition touch;
    u32 down = hidKeysDown(), held = hidKeysHeld();
    hidCircleRead(&pad);
    if (pad.dx * pad.dx + pad.dy * pad.dy > 25 * 25) in.stick = (Vec){pad.dx / 150.0f, -pad.dy / 150.0f};
    if (held & KEY_DLEFT) in.stick.x = -1;
    if (held & KEY_DRIGHT) in.stick.x = 1;
    if (held & KEY_DUP) in.stick.y = -1;
    if (held & KEY_DDOWN) in.stick.y = 1;
    in.a = down & KEY_A; in.b = down & KEY_B; in.x = down & KEY_X; in.y = down & KEY_Y;
    in.start = down & KEY_START; in.select = down & KEY_SELECT;
    /* KEY_LEFT and friends cover both the D-pad and the Circle Pad. */
    in.left = down & KEY_LEFT; in.right = down & KEY_RIGHT; in.up = down & KEY_UP; in.down = down & KEY_DOWN;
    if (down & KEY_TOUCH) {
        hidTouchRead(&touch);
        in.touched = true;
        in.touch_x = touch.px;
        in.touch_y = touch.py;
    }
    return in;
}

/* A press counts once, even when several steps run in one frame. */
static void forget_presses(Input *in) {
    Vec stick = in->stick;
    *in = (Input){0};
    in->stick = stick;
}

static uint32_t microseconds(void) { return (uint32_t)(svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000.0)); }

static bool fighting(void) { return app.screen == FIGHT && !app.paused && app.game.phase == FIGHTING && app.game.time > 1; }

/* How long something took, for the two-player test. */
static void measure(u64 before, float *usual, float *worst) {
    float took = (float)((double)(svcGetSystemTick() - before) / CPU_TICKS_PER_MSEC);
    if (!fighting()) return;
    *usual += (took - *usual) * 0.02f;
    if (took > *worst) *worst = took;
}

static void play(void) {
    float fps = 60, owed = 0;
    u64 last = osGetTime();
    Input in = {0};
    app_start(&app, &pack, (uint32_t)svcGetSystemTick());
    read_save(RUN_FILE, &app.saved, sizeof app.saved);
    read_save(BEST_FILE, &app.records, sizeof app.records);
    read_save(OPTIONS_FILE, &app.options, sizeof app.options);
    read_progress();
    bool strong = false;
    APT_CheckNew3DS(&strong);
    app_loaded(&app, strong);
    int music = -1;
    bool linked = false;
    while (aptMainLoop() && !app.quit) {
        hidScanInput();
        Input now_in = read_input();
        u64 now = osGetTime();
        float passed = (float)(now - last) / 1000.0f;
        last = now;
        if (fighting()) { app.work.frames++; app.work.slow += passed > 0.021f; }
        if (passed > 0) fps += (1 / passed - fps) * 0.05f;
        /* Keep game speed steady even if drawing is slow, within reason. */
        owed = fminf(owed + passed, STEP * 4);
        in = now_in;
        bool stepped = false;
        if (app.coop.on != linked) {    /* closing the lid or the HOME Menu would cut the connection */
            linked = app.coop.on;
            aptSetHomeAllowed(!linked);
            aptSetSleepAllowed(!linked);
        }
        app_receive(&app, microseconds());
        for (; owed >= STEP * 0.9f || !stepped; owed -= STEP) {
            u64 before = svcGetSystemTick();
            app_step(&app, &in);
            forget_presses(&in);
            measure(before, &app.work.game, &app.work.worst_game);
            stepped = true;
        }
        app_send(&app, microseconds());
        if (app_high(&app) != gfxIsWide() && !gfx_set_high(&pack, ART_FILE, app_high(&app))) {
            app.options.high = false;
            app.no_high = true;
        }
        if (app.options.music != music) music_volume((float)(music = app.options.music) / 10);
        sound_play(&pack, &app.noises, (float)app.options.sounds / 10);
        do_saving();

        gfx_frame_begin();
        u64 before = svcGetSystemTick();
        gfx_target_top();
        view_top(&app);
        gfx_target_bottom();
        view_bottom(&app, fps);
        measure(before, &app.work.drawing, &app.work.worst_drawing);
        gfx_frame_end();
    }
    coop_close(&app.coop);
    aptSetHomeAllowed(true);
    aptSetSleepAllowed(true);
    app_keep(&app);
    do_saving();
}

int main(int count, char **words) {
    char problem[160] = "Copy data.pak to /3ds/spud/ on the SD card.";
    size_t size = 0;
    /* Started from the HOME Menu shortcut: go back there when closing, not to the Homebrew Launcher. */
    if (count > 1 && !strcmp(words[1], "home")) aptClearChainloader();
    gfxInitDefault();
    osSetSpeedupEnable(true);       /* only does something on a New 3DS */
    uint8_t *file = load_file(DATA_FILE, &size);
    if (!file || !pack_read(&pack, file, size, problem, sizeof problem)) show_problem(problem);
    else if (!gfx_start(&pack)) {
        gfx_stop();
        show_problem("The 3DS ran out of memory for art.");
    } else {
        sound_start(&pack);
        music_start((unsigned int)svcGetSystemTick());
        play();
        music_stop();
        sound_stop();
        gfx_stop();
    }
    free(file);
    gfxExit();
    return 0;
}
