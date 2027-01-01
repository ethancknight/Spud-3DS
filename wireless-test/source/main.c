/* Finds out if two 3DS systems can play together: how long messages take, how
   many get lost, and if both work out the same thing. */
#include <3ds.h>
#include <stdio.h>
#include <string.h>

#include "link.h"
#include "lockstep.h"
#include "world.h"

#define PART 900                /* steps per delay, about 15 seconds */
#define PARTS 6                 /* delays of 1 to 6 steps */
#define SETTLE 60               /* steps at the start of a part that don't count */
#define SILENCE 5000000u        /* microseconds without a message before giving up */
#define RGB(r, g, b) (u16)((r) >> 3 << 11 | (g) >> 2 << 5 | (b) >> 3)

typedef struct { int waits, longest; } Part;

static Lockstep lock;
static World world;
static Part parts[PARTS];
static bool new_3ds;

static uint32_t microseconds(void) { return (uint32_t)(svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000.0)); }

static void box(u16 *screen, float x, float y, int half, u16 color) {
    int cx = (int)x, cy = (int)y;
    for (int i = cx - half; i <= cx + half; i++)
        for (int j = cy - half; j <= cy + half; j++)
            if (i >= 0 && i < 400 && j >= 0 && j < 240) screen[i * 240 + 239 - j] = color;
}

static void draw(bool playing, int me) {
    u16 *screen = (u16 *)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    for (int i = 0; i < 400 * 240; i++) screen[i] = RGB(40, 36, 48);
    if (playing) {
        for (int i = 0; i < CROWD; i++) box(screen, world.crowd[i].x, world.crowd[i].y, 1, RGB(150, 90, 170));
        for (int i = 0; i < 2; i++) {
            if (i == me) box(screen, world.players[i].x, world.players[i].y, 7, RGB(255, 255, 255));
            box(screen, world.players[i].x, world.players[i].y, 5, i ? RGB(90, 170, 255) : RGB(255, 140, 60));
        }
    }
    gfxFlushBuffers();
    gfxSwapBuffers();
    gspWaitForVBlank();
}

/* The shortest delay that hardly ever made the game wait, or 0. */
static int best_delay(void) {
    for (int i = 0; i < PARTS; i++)
        if (parts[i].waits <= PART / 200 && parts[i].longest <= 3) return i + 1;
    return 0;
}

static void line(int row, const char *text) { printf("\x1b[%d;1H%-39.39s", row, text); }

static void report(int part, uint32_t work, uint32_t worst_work) {
    char text[80];
    bool done = part >= PARTS;
    if (done) line(1, "TEST DONE. Take a photo of this screen");
    else {
        snprintf(text, sizeof text, "Testing: part %d of %d. Move around!", part + 1, PARTS);
        line(1, text);
    }
    line(3, " Delay         Waits     Longest wait");
    for (int i = 0; i < PARTS; i++) {
        if (i > part) snprintf(text, sizeof text, " %d (%3d ms)", i + 1, (i + 1) * 1000 / 60);
        else snprintf(text, sizeof text, " %d (%3d ms)     %-4d      %d%s", i + 1, (i + 1) * 1000 / 60,
                      parts[i].waits, parts[i].longest, i == part ? "   <-- now" : "");
        line(4 + i, text);
    }
    int best = best_delay();
    if (!done) line(11, "");
    else if (best) {
        snprintf(text, sizeof text, "BEST DELAY: %d (%d ms)", best, best * 1000 / 60);
        line(11, text);
    } else line(11, "BEST DELAY: none, too many waits");

    uint32_t lost = lock.newest > lock.arrived ? lock.newest - lock.arrived : 0;
    snprintf(text, sizeof text, "Messages lost: %lu of %lu", (unsigned long)lost, (unsigned long)lock.newest);
    line(13, text);
    unsigned long trip = lock.trips ? (unsigned long)(lock.trip_sum / lock.trips) : 0;
    snprintf(text, sizeof text, "There and back: %lu.%lu ms, worst %lu", trip / 1000, trip / 100 % 10, (unsigned long)lock.worst_trip / 1000);
    line(14, text);
    snprintf(text, sizeof text, "Wireless work: %lu.%02lu ms, worst %lu.%lu", (unsigned long)work / 1000, (unsigned long)work / 10 % 100,
             (unsigned long)worst_work / 1000, (unsigned long)worst_work / 100 % 10);
    line(15, text);
    if (lock.differs) snprintf(text, sizeof text, "BOTH GAMES THE SAME: NO, since %lu", (unsigned long)lock.differs_at);
    else snprintf(text, sizeof text, "Both games the same: yes (%lu checks)", (unsigned long)lock.compared);
    line(17, text);
}

/* Shows a message until A or START. */
static void show(const char *title, const char *text) {
    consoleClear();
    printf("\x1b[2;1H%s\n\n %s\n\n Press A to go back.", title, text);
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & (KEY_A | KEY_START)) return;
        draw(false, 0);
    }
}

static Press read_press(void) {
    circlePosition stick;
    hidCircleRead(&stick);
    u32 held = hidKeysHeld();
    int x = stick.dx * 100 / 150, y = -stick.dy * 100 / 150;
    if (x * x + y * y < 15 * 15) x = y = 0;
    if (held & KEY_DLEFT) x = -100;
    if (held & KEY_DRIGHT) x = 100;
    if (held & KEY_DUP) y = -100;
    if (held & KEY_DDOWN) y = 100;
    if (x < -100) x = -100;
    if (x > 100) x = 100;
    if (y < -100) y = -100;
    if (y > 100) y = 100;
    return (Press){(int8_t)x, (int8_t)y, 0};
}

static void run_test(bool host) {
    static Message out;
    static u8 in[UDS_DATAFRAME_MAXSIZE];
    char text[80];
    int me = host ? 0 : 1, wait = 0, frames = 0;
    uint32_t worst_work = 0, last_heard = microseconds();
    uint64_t work_sum = 0;
    const char *ended = NULL;
    memset(parts, 0, sizeof parts);
    lock_start(&lock);
    world_start(&world);
    consoleClear();
    snprintf(text, sizeof text, "You are %s on %s 3DS", host ? "ORANGE" : "BLUE", new_3ds ? "a New" : "an old");
    line(19, text);
    snprintf(text, sizeof text, "Radio channel %d", link_channel());
    line(20, text);
    line(27, "START stops the test");

    while (aptMainLoop() && !ended) {
        hidScanInput();
        if (hidKeysDown() & KEY_START) break;
        int part = (int)(lock.step / PART), best = best_delay();
        if (part > PARTS) part = PARTS;
        lock_press(&lock, read_press(), (uint32_t)(part < PARTS ? part + 1 : best ? best : PARTS));

        uint32_t before = microseconds();
        if (!link_send(&out, lock_write(&lock, &out, before))) ended = link_problem();
        size_t size;
        for (int i = 0; i < 32 && (size = link_receive(in, sizeof in)); i++) {
            uint32_t now = microseconds();
            if (lock_read(&lock, in, size, now)) last_heard = now;
        }
        uint32_t after = microseconds(), work = after - before;
        work_sum += work;
        frames++;
        if (work > worst_work) worst_work = work;

        Press mine, theirs;
        if (lock_ready(&lock, &mine, &theirs)) {
            Press both[2] = {host ? mine : theirs, host ? theirs : mine};
            world_step(&world, both);
            bool sum = (lock.step + 1) % CHECK_EVERY == 0;
            lock_done(&lock, sum ? world_check(&world) : 0);
            wait = 0;
        } else if (part < PARTS && lock.step % PART >= SETTLE) {
            parts[part].waits++;
            if (++wait > parts[part].longest) parts[part].longest = wait;
        }
        if (after - last_heard > SILENCE && after - last_heard < UINT32_MAX / 2) ended = "The other 3DS stopped answering.";
        if (frames % 15 == 1) report((int)(lock.step / PART) > PARTS ? PARTS : (int)(lock.step / PART), (uint32_t)(work_sum / (unsigned)frames), worst_work);
        draw(true, me);
    }
    link_leave();
    if (!ended) return;
    /* Keep finished results on the screen: they're what this is all about. */
    if (lock.step >= PART * PARTS) {
        line(23, ended);
        line(27, "Press A to go back");
        while (aptMainLoop()) {
            hidScanInput();
            if (hidKeysDown() & (KEY_A | KEY_START)) return;
            draw(true, me);
        }
    } else show("The test stopped.", ended);
}

/* Waits for the other 3DS. False if you stopped it or something went wrong. */
static bool meet(bool host) {
    consoleClear();
    printf("\x1b[2;1H%s\n\n %s\n\n Hold B to stop.", host ? "Waiting for the other 3DS..." : "Looking for the other 3DS...",
           host ? "Press Y on the other one." : "Press X on the other one.");
    draw(false, 0);
    if (!link_open() || (host && !link_host())) {
        show("That didn't work.", link_problem());
        return false;
    }
    while (aptMainLoop()) {
        hidScanInput();
        if ((hidKeysDown() | hidKeysHeld()) & (KEY_B | KEY_START)) break;
        bool found = false;
        if (host) found = link_there();
        else if (!link_join(&found)) {
            show("That didn't work.", link_problem());
            return false;
        }
        if (found) return true;
        draw(false, 0);
    }
    link_leave();
    return false;
}

int main(void) {
    gfxInitDefault();
    gfxSetScreenFormat(GFX_TOP, GSP_RGB565_OES);
    consoleInit(GFX_BOTTOM, NULL);
    APT_CheckNew3DS(&new_3ds);
    osSetSpeedupEnable(true);       /* like in Spud. Only does something on a New 3DS */
    while (aptMainLoop()) {
        consoleClear();
        printf("\x1b[2;1HSpud wireless test\n\n"
               " Start this on both 3DS systems.\n\n"
               " On the first one:  press X\n"
               " On the second one: press Y\n\n"
               " Then move around on both. It takes\n"
               " about a minute and a half.\n\n\n"
               " START: close");
        bool host = false, chosen = false;
        while (!chosen && aptMainLoop()) {
            hidScanInput();
            u32 down = hidKeysDown();
            if (down & KEY_START) goto close;
            host = down & KEY_X;
            chosen = down & (KEY_X | KEY_Y);
            draw(false, 0);
        }
        if (!chosen) break;
        /* Closing the lid or going to the HOME Menu would cut the connection. */
        aptSetSleepAllowed(false);
        aptSetHomeAllowed(false);
        if (meet(host)) run_test(host);
        link_close();
        aptSetHomeAllowed(true);
        aptSetSleepAllowed(true);
    }
close:
    link_close();
    gfxExit();
    return 0;
}
