#include "world.h"

#include <math.h>
#include <string.h>

static float chance(World *w) {
    w->seed = w->seed * 1664525u + 1013904223u;
    return (float)(w->seed >> 8) / 16777216.0f;
}

static float keep(float value, float low, float high) { return value < low ? low : value > high ? high : value; }

static void enter(World *w, Thing *t) {
    bool side = chance(w) < 0.5f;
    t->x = side ? (chance(w) < 0.5f ? 0 : WORLD_W) : chance(w) * WORLD_W;
    t->y = side ? chance(w) * WORLD_H : (chance(w) < 0.5f ? 0 : WORLD_H);
    t->vx = t->vy = 0;
}

void world_start(World *w) {
    memset(w, 0, sizeof *w);
    w->seed = 12345;
    w->players[0] = (Thing){140, 120, 0, 0};
    w->players[1] = (Thing){260, 120, 0, 0};
    for (int i = 0; i < CROWD; i++) enter(w, &w->crowd[i]);
}

void world_step(World *w, const Press presses[2]) {
    for (int i = 0; i < 2; i++) {
        Thing *p = &w->players[i];
        float x = (float)presses[i].x / 100, y = (float)presses[i].y / 100, length = sqrtf(x * x + y * y);
        if (length > 1) { x /= length; y /= length; }
        p->x = keep(p->x + x * 2.5f, 6, WORLD_W - 6);
        p->y = keep(p->y + y * 2.5f, 6, WORLD_H - 6);
    }
    for (int i = 0; i < CROWD; i++) {
        Thing *t = &w->crowd[i];
        const Thing *a = &w->players[0], *b = &w->players[1];
        float to_a = hypotf(a->x - t->x, a->y - t->y), to_b = hypotf(b->x - t->x, b->y - t->y);
        const Thing *p = to_a <= to_b ? a : b;
        float angle = atan2f(p->y - t->y, p->x - t->x) + (chance(w) - 0.5f) * 2;
        t->vx = t->vx * 0.9f + cosf(angle) * 0.1f;
        t->vy = t->vy * 0.9f + sinf(angle) * 0.1f;
        t->x += t->vx;
        t->y += t->vy;
        if (fminf(to_a, to_b) < 8) enter(w, t);
    }
}

uint32_t world_check(const World *w) {
    const unsigned char *bytes = (const unsigned char *)w;
    uint32_t sum = 2166136261u;
    for (size_t i = 0; i < sizeof *w; i++) sum = (sum ^ bytes[i]) * 16777619u;
    return sum;
}
