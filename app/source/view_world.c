#include "view.h"

#include <math.h>
#include <stdio.h>

#include "gfx.h"

static const Color WHITE = {255, 255, 255, 255}, INK = {18, 16, 22, 255}, SHADOW = {0, 0, 0, 90};
static const Color GREEN = {118, 255, 118, 255}, RED = {235, 64, 64, 255}, GOLD = {255, 214, 84, 255};

typedef struct { float x, y, scale, zoom; } Camera;      /* zoom: how big art is, usually 1 */

static float clamp(float v, float low, float high) { return v < low ? low : v > high ? high : v; }
static Color solid(const uint8_t c[3]) { return (Color){c[0], c[1], c[2], 255}; }

static void outlined(float x, float y, float size, Align align, Color color, const char *text) {
    Color dark = {INK.r, INK.g, INK.b, color.a};
    gfx_text(x + 1, y + 1, size, align, dark, text);
    gfx_text(x, y, size, align, color, text);
}

/* The camera follows the player and stops a little past the arena's edge. */
static float follow(float target, float arena, float screen) {
    const float margin = 26;
    if (arena + margin * 2 <= screen) return arena / 2 - screen / 2;
    return clamp(target - screen / 2, -margin, arena + margin - screen);
}

/* g->me is whose screen this is. */
static Camera camera(const Game *g, float zoom) {
    float s = g->pack->scale * zoom;
    const Player *who = g->me;
    for (int i = 0; i < g->player_count; i++) if (who->down && !g->players[i].down) who = &g->players[i];      /* watch the other one */
    return (Camera){roundf(follow(who->at.x * s, g->zone_w * s, TOP_W)),
                    roundf(follow((who->at.y - 24) * s, g->zone_h * s, SCREEN_H)), s, zoom};
}

static bool on_screen(const Camera *c, Vec at, float room) {
    float x = at.x * c->scale - c->x, y = at.y * c->scale - c->y;
    return x > -room && x < TOP_W + room && y > -room && y < SCREEN_H + room;
}

/* Draws art anchored at a game position. flip mirrors it, offset included. */
static void art(const Pack *p, const Camera *c, int id, Vec at, bool flip, float grow_x, float grow_y,
                float angle, Color tint) {
    const Sprite *s = &p->sprites[id];
    float side = flip ? -1 : 1, ox = s->off_x * side * grow_x, oy = s->off_y * grow_y;
    float x = at.x + ox * cosf(angle) - oy * sinf(angle), y = at.y + ox * sinf(angle) + oy * cosf(angle);
    gfx_sprite(s, x * c->scale - c->x, y * c->scale - c->y, grow_x * side * c->zoom, grow_y * c->zoom, angle, tint);
}

static Vec add_down(Vec at, float down) { return (Vec){at.x, at.y + down}; }

static void draw_shadow(const Camera *c, Vec at, float width) {
    float w = width * c->scale, h = w * 0.36f;
    gfx_oval(at.x * c->scale - c->x - w / 2, at.y * c->scale - c->y - h / 2, w, h, SHADOW);
}

/* The same tile always gives the same jumbled number, so rocks stay put. */
static uint32_t scramble(uint32_t n) {
    n += 0x9e3779b9u;
    n = (n ^ (n >> 16)) * 0x85ebca6bu;
    n = (n ^ (n >> 13)) * 0xc2b2ae35u;
    return n ^ (n >> 16);
}

static void draw_ground(const Game *g, const Camera *c) {
    const Pack *p = g->pack;
    int which = (int)(g->me->run->plan % (uint32_t)p->ground_count), first = p->grounds[which].first, count = p->grounds[which].count;
    float tile = p->sprites[first].width * c->scale;
    float w = g->zone_w * c->scale, h = g->zone_h * c->scale;
    Color edge = solid(p->grounds[which].edge), dark = {edge.r / 3, edge.g / 3, edge.b / 3, 255};
    gfx_rect(0, 0, TOP_W, SCREEN_H, dark);
    gfx_rect(-c->x - 3, -c->y - 3, w + 6, h + 6, INK);
    gfx_rect(-c->x, -c->y, w, h, solid(p->grounds[which].color));
    int columns = (int)(w / tile + 0.5f), rows = (int)(h / tile + 0.5f);
    int left = (int)fmaxf(0, floorf(c->x / tile)), top = (int)fmaxf(0, floorf(c->y / tile));
    for (int y = top; y < rows && y * tile < c->y + SCREEN_H; y++)
        for (int x = left; x < columns && x * tile < c->x + TOP_W; x++) {
            uint32_t n = scramble(g->ground_seed + scramble((uint32_t)x + scramble((uint32_t)y)));
            if ((float)(n & 1023) >= p->ground_detail * 1024) continue;
            const Sprite *s = &p->sprites[first + (int)((n >> 10) % (uint32_t)count)];
            gfx_sprite(s, (x + 0.5f) * tile - c->x, (y + 0.5f) * tile - c->y, c->zoom, c->zoom, 0, WHITE);
        }
}

static void draw_enemy(const Game *g, const Camera *c, const Enemy *e) {
    const EnemyKind *kind = &g->pack->kinds[e->kind];
    float bob = kind->is_tree > 0 ? 0 : sinf(e->walk) * 0.05f;
    Color tint = WHITE;
    if (e->slowed > 10 || e->chill > 0 || e->weak_left > 0) tint = (Color){170, 210, 255, 255};
    if (e->burns > 0) tint = (Color){255, 170, 90, 255};
    if (e->buffed) tint = (Color){255, 170, 170, 255};
    if (e->winding >= 0) bob = sinf(e->walk * 4) * 0.08f, tint = (Color){255, 190, 120, 255};
    if (e->flash > 0) tint = (Color){255, 110, 110, 255};
    art(g->pack, c, e->meals && kind->grown_count == 2 ? kind->grown[e->meals - 1] : kind->sprite, (Vec){e->at.x + kind->center.x, e->at.y + kind->center.y},
        e->faces_left, 1 - bob, 1 + bob, 0, tint);
    for (int i = 0; i < kind->orbit_count; i++)
        if (g->pack->spr_orbit >= 0) art(g->pack, c, g->pack->spr_orbit, game_orbit_spot(g, e, i), false, 1, 1, 0, WHITE);
}

static void draw_weapon(const Game *g, const Camera *c, const Player *who, int slot) {
    const Held *h = &who->held[slot];
    const Weapon *w = &g->pack->weapons[who->run->weapons[slot]];
    /* Guns that reload every few shots only look empty during the long wait. */
    bool empty = w->empty >= 0 && h->wait > 0 && (w->reload_every <= 0 || h->reloading);
    const Sprite *s = &g->pack->sprites[empty ? w->empty : w->sprite];
    float kick = w->recoil_time > 0 ? w->recoil * h->kick / w->recoil_time : 0;
    SwingPose pose = game_swing(g, who, slot);
    float angle = h->angle + pose.turn, co = cosf(angle), si = sinf(angle);
    /* Aiming left turns the weapon over, so mirror it top to bottom to match. */
    float flip = cosf(h->angle) < 0 ? -1 : 1;
    float x = s->off_x, y = s->off_y * flip, ahead = w->art.x - kick + pose.at.x, aside = w->art.y * flip + pose.at.y;
    Vec spot = game_weapon_spot(g, who, slot), aim = {cosf(h->angle), sinf(h->angle)};
    spot.x += aim.x * ahead - aim.y * aside;
    spot.y += aim.y * ahead + aim.x * aside;
    gfx_sprite(s, (spot.x + x * co - y * si) * c->scale - c->x, (spot.y + x * si + y * co) * c->scale - c->y,
               c->zoom, flip * c->zoom, angle, WHITE);
}

static void draw_player(const Game *g, const Camera *c, const Player *who) {
    const Pack *p = g->pack;
    Color tint = who->down ? (Color){150, 150, 170, 110} : WHITE;
    if (who->down && g->player_count == 1) return;
    if (who->safe > 0 && !who->down && g->phase == FIGHTING && (int)(who->safe * 20) % 2) return;
    bool moving = who->walk > 0;
    float beat = moving ? who->walk : g->phase_time * 4;
    float bob = sinf(moving ? beat * 2 : beat) * (moving ? 0.06f : 0.025f), side = who->faces_left ? -1 : 1;
    Vec middle = {who->at.x + p->player_center.x * side, who->at.y + p->player_center.y};
    draw_shadow(c, who->at, 62);
    for (int i = 0; i < p->leg_count; i++) {
        const Leg *leg = &p->legs[i];
        float swing = moving ? sinf(beat + (i ? 3.14159265f : 0)) * 0.6f : 0;
        float lx = leg->art.x * side, ly = leg->art.y;
        Vec at = {middle.x + leg->joint.x * side + lx * cosf(swing) - ly * sinf(swing),
                  middle.y + leg->joint.y + lx * sinf(swing) + ly * cosf(swing)};
        art(g->pack, c, leg->sprite, at, who->faces_left, 1, 1, swing, tint);
    }
    middle.y -= bob * 30;
    const Character *looks = &p->characters[who->run->character];
    for (int i = 0; i < looks->part_count; i++)
        art(g->pack, c, looks->parts[i], middle, who->faces_left, 1 - bob, 1 + bob, 0, tint);
    if (who->down) return;
    for (int i = 0; i < who->run->weapon_count; i++) draw_weapon(g, c, who, i);
}

/* Where the other player is, also when that's past the edge of the screen. */
static void draw_partner_mark(const Camera *c, const Player *who) {
    float x = who->at.x * c->scale - c->x, y = (who->at.y - 100) * c->scale - c->y;
    bool away = x < 0 || x > TOP_W || y < -10 || y > SCREEN_H;
    x = clamp(x, 12, TOP_W - 12);
    y = clamp(y, away && x < 130 ? 96 : 12, SCREEN_H - 12);        /* not over your own health */
    Color blue = {90, 170, 255, 255};
    if (away) gfx_oval(x - 9, y - 9, 18, 18, blue);
    outlined(x, y - 9, 0.5f, CENTER, away ? WHITE : blue, who->down ? "x" : "2");
}

static void draw_drop(const Game *g, const Camera *c, int i) {
    const Pack *p = g->pack;
    const Drop *d = &g->drops[i];
    if (d->type == MATERIAL) {
        float size = d->value > 6 ? 1.0f : 0.55f + 0.07f * (float)d->value;
        art(g->pack, c, p->spr_material, d->at, i & 1, size, size, 0, solid(p->material_color));
    } else art(g->pack, c, d->type == FRUIT ? p->spr_fruit : p->spr_crate, d->at, false, 0.8f, 0.8f, 0,
               d->type == RED_CRATE ? (Color){255, 120, 120, 255} : WHITE);
}

static void draw_built(const Game *g, const Camera *c, const Built *t) {
    float grow = t->pressed ? 1.15f : 1 + t->pop * 0.8f;
    if (t->type != DO_MINE) draw_shadow(c, add_down(t->at, 24), 46);
    art(g->pack, c, t->weapon->sprite, t->at, t->faces_left, grow, 2 - grow, 0, WHITE);
}

/* Beams stretch their picture along the way and fade out. */
static void draw_beam(const Game *g, const Camera *c, const Beam *b) {
    const Sprite *s = &g->pack->sprites[b->sprite];
    float dx = b->to.x - b->from.x, dy = b->to.y - b->from.y, share = b->age / b->time;
    float x = (b->from.x + b->to.x) / 2 * c->scale - c->x, y = (b->from.y + b->to.y) / 2 * c->scale - c->y;
    float wide = 1 - fabsf(share * 2 - 1);
    gfx_sprite(s, x, y, sqrtf(dx * dx + dy * dy) * c->scale / s->w, fmaxf(0.1f, b->width * c->scale / s->h * wide), atan2f(dy, dx), WHITE);
}

static void draw_blast(const Camera *c, const Blast *b) {
    float share = clamp(b->age / 0.25f, 0, 1), size = b->radius * 2 * c->scale * (0.5f + 0.5f * share);
    uint8_t fade = (uint8_t)(190 * (1 - share));
    gfx_oval(b->at.x * c->scale - c->x - size / 2, b->at.y * c->scale - c->y - size / 2, size, size, (Color){255, 170, 60, fade});
    size *= 0.6f;
    gfx_oval(b->at.x * c->scale - c->x - size / 2, b->at.y * c->scale - c->y - size / 2, size, size, (Color){255, 240, 180, fade});
}

static void draw_popup(const Camera *c, const Popup *n) {
    static const Color colors[] = {{255, 255, 255, 255}, {255, 214, 84, 255}, {235, 64, 64, 255}, {118, 255, 118, 255}};
    char text[16];
    snprintf(text, sizeof text, n->type == PLAYER_HIT ? "-%d" : n->type == HEALED ? "+%d" : "%d", n->amount);
    Color color = colors[n->type];
    color.a = (uint8_t)(255 * clamp((0.6f - n->age) * 5, 0, 1));
    outlined(n->at.x * c->scale - c->x, n->at.y * c->scale - c->y - 8, n->type == CRIT_HIT ? 0.6f : 0.48f, CENTER, color, text);
}

static void draw_hud(const Game *g) {
    char text[48];
    const Pack *p = g->pack;
    int most = run_max_hp(g->me->run);
    gfx_rect(6, 6, 104, 16, INK);
    gfx_rect(8, 8, 100 * clamp(g->me->health / (float)most, 0, 1), 12, RED);
    snprintf(text, sizeof text, "%d / %d", (int)ceilf(g->me->health), most);
    outlined(58, 6, 0.45f, CENTER, WHITE, text);
    gfx_rect(6, 23, 104, 7, INK);
    gfx_rect(8, 25, 100 * clamp(g->me->run->xp / run_xp_needed(g->me->run), 0, 1), 3, GREEN);
    snprintf(text, sizeof text, "Lv %d", g->me->run->level);
    outlined(114, 14, 0.45f, LEFT, WHITE, text);

    gfx_sprite(&p->sprites[p->spr_material_icon], 16, 42, 1, 1, 0, solid(p->material_color));
    snprintf(text, sizeof text, g->me->run->bag ? "%d  (+%d)" : "%d", g->me->run->materials, g->me->run->bag);
    outlined(28, 33, 0.55f, LEFT, GREEN, text);
    for (int i = 0; i < g->me->run->crates_waiting + g->me->run->red_crates_waiting && i < 5; i++)
        gfx_sprite(&p->sprites[p->spr_crate], 18 + (float)i * 18, 62, 0.6f, 0.6f, 0, WHITE);
    for (int i = 0; i < g->me->run->levels_waiting && i < 5; i++)
        outlined(TOP_W - 8 - (float)i * 12, 4, 0.6f, RIGHT, GOLD, "^");

    for (int i = 0; i < g->player_count; i++) {
        const Player *other = &g->players[i];
        if (other == g->me) continue;
        gfx_rect(6, 74, 74, 9, INK);
        gfx_rect(8, 76, 70 * clamp(other->health / (float)run_max_hp(other->run), 0, 1), 5, (Color){90, 170, 255, 255});
        if (g->me->down && g->phase == FIGHTING) outlined(TOP_W / 2, 100, 0.55f, CENTER, WHITE, "You're down until this wave ends");
    }

    float left = clamp(g->length - g->time, 0, 9999);
    snprintf(text, sizeof text, "Wave %d", g->me->run->wave);
    outlined(TOP_W / 2, 3, 0.5f, CENTER, WHITE, text);
    snprintf(text, sizeof text, "%d", (int)ceilf(left));
    outlined(TOP_W / 2, 16, 0.8f, CENTER, left <= 5 ? RED : WHITE, text);

    for (int i = 0, shown = 0; i < MAX_BOSSES && shown < 3; i++) {
        if (g->bosses[i] < 0) continue;
        const Enemy *boss = &g->enemies[g->bosses[i]];
        float y = 222 - (float)shown++ * 30;
        gfx_rect(60, y, 280, 12, INK);
        gfx_rect(62, y + 2, 276 * clamp(boss->health / boss->max_health, 0, 1), 8, RED);
        outlined(TOP_W / 2, y - 15, 0.45f, CENTER, WHITE, p->kinds[boss->kind].name);
    }
    if (g->time >= 3) return;
    int special = run_special(g->me->run, g->me->run->wave);
    const char *news = g->elites > 1 ? "Elites!" : g->elites ? "Elite!" : special >= 0 && g->me->run->horde[special] && g->endless <= 0 ? "Horde!" : NULL;
    if (news) outlined(TOP_W / 2, 50, 0.7f, CENTER, RED, news);
    if (g->hail || g->light > 0) outlined(TOP_W / 2, 76, 0.55f, CENTER, WHITE, g->hail ? "Watch out for flying shots" : "Fog");
}

/* ---- pets and fog ---------------------------------------------------------- */

static void draw_pet(const Game *g, const Camera *c, const Pet *p) {
    static const Color TIRED = {130, 130, 150, 190};
    bool floats = p->type == JELLYSHIELD || p->type == WANDERING_BOT || p->type == DOC_MOTH;
    float bob = sinf(p->walk) * 0.06f, up = floats ? sinf(p->walk) * 6 : 0;
    if (p->type == WANDERING_BOT || p->type == DOC_MOTH) {      /* shows how far they help */
        float size = 2 * (p->type == DOC_MOTH ? g->pack->pets[p->type].zone : g->pack->pets[p->type].hit) * c->scale;
        Color area = p->type == DOC_MOTH ? (Color){118, 255, 118, 26} : (Color){104, 172, 255, 26};
        gfx_oval(p->at.x * c->scale - c->x - size / 2, p->at.y * c->scale - c->y - size / 2, size, size, area);
    }
    if (p->type != JELLYSHIELD) draw_shadow(c, add_down(p->at, floats ? 40 : 4), 50);
    art(g->pack, c, g->pack->pets[p->type].sprite, add_down(p->at, (floats ? 0 : -24) + up), p->faces_left, 0.9f - bob, 0.9f + bob, 0, p->down ? TIRED : WHITE);
    if (p->type != SCAPEGOAT) return;
    float share = p->down ? p->help / fmaxf(0.1f, g->pack->pets[SCAPEGOAT].revive) : p->health / fmaxf(1, g->pack->pets[SCAPEGOAT].health);
    float x = p->at.x * c->scale - c->x - 14, y = (p->at.y - 78) * c->scale - c->y;
    gfx_rect(x, y, 28, 4, INK);
    gfx_rect(x + 1, y + 1, 26 * clamp(share, 0, 1), 2, p->down ? GOLD : GREEN);
}

#define FOG_CELL 16
#define FOG_W (TOP_W / FOG_CELL + 1)
#define FOG_H (SCREEN_H / FOG_CELL + 1)
#define MAX_LIGHTS 40

/* Darkness with holes in it, worked out on a coarse grid. The screen smooths it. */
static void draw_fog(const Game *g, const Camera *c) {
    static uint8_t dark[FOG_H][FOG_W];
    struct { float x, y, radius; } lights[MAX_LIGHTS];
    int count = 0;
#define LIGHT(where, size) do { \
        if (count < MAX_LIGHTS && on_screen(c, where, (size) * c->scale)) { \
            lights[count].x = (where).x * c->scale - c->x; lights[count].y = (where).y * c->scale - c->y; lights[count++].radius = (size) * c->scale; } } while (0)
    for (int i = 0; i < g->player_count; i++) if (!g->players[i].down) LIGHT(g->players[i].at, g->light);
    for (int i = 0; i < g->pet_count; i++) if (g->pets[i].type != JELLYSHIELD) LIGHT(g->pets[i].at, 170);
    for (int i = 0; i < MAX_BUILT; i++) if (g->built[i].on) LIGHT(g->built[i].at, 150);
    for (int i = 0; i < MAX_BLASTS; i++) if (g->blasts[i].on) LIGHT(g->blasts[i].at, g->blasts[i].radius * 1.4f);
    for (int i = 0; i < MAX_ENEMIES; i++) if (g->enemies[i].on && g->enemies[i].burns > 0) LIGHT(g->enemies[i].at, 120);
#undef LIGHT
    for (int y = 0; y < FOG_H; y++)
        for (int x = 0; x < FOG_W; x++) {
            float most = 1;
            for (int i = 0; i < count && most > 0; i++) {
                float dx = (float)(x * FOG_CELL) - lights[i].x, dy = (float)(y * FOG_CELL) - lights[i].y;
                float share = (dx * dx + dy * dy) / (lights[i].radius * lights[i].radius);
                most = fminf(most, clamp((share - 0.35f) / 0.65f, 0, 1));
            }
            dark[y][x] = (uint8_t)(242 * most);
        }
    for (int y = 0; y + 1 < FOG_H; y++)
        for (int x = 0; x + 1 < FOG_W; x++) {
            uint8_t corners[4] = {dark[y][x], dark[y][x + 1], dark[y + 1][x], dark[y + 1][x + 1]};
            if (corners[0] | corners[1] | corners[2] | corners[3])
                gfx_shade((float)(x * FOG_CELL), (float)(y * FOG_CELL), FOG_CELL, FOG_CELL, corners);
        }
}

/* Shots that appear in place show a growing spot first, as a warning. */
static void draw_shot(const Camera *c, const Game *g, const Shot *s) {
    float angle = s->turns ? s->angle : 0;
    if (s->delay <= 0) { art(g->pack, c, s->sprite, s->at, false, 1, 1, angle, WHITE); return; }
    if (s->is_long > 0) { art(g->pack, c, s->sprite, s->at, false, 1, 0.3f, angle, (Color){235, 64, 64, 150}); return; }
    float size = 56 * c->scale * (0.5f + 0.5f * clamp(1 - s->delay, 0, 1));
    gfx_oval(s->at.x * c->scale - c->x - size / 2, s->at.y * c->scale - c->y - size / 2, size, size, (Color){235, 64, 64, 110});
}

/* The picture on the start screen: your last character on a patch of ground. */
void view_menu(const Pack *p, int character, float time) {
    static const uint8_t rocks[][2] = {{8, 20}, {30, 66}, {12, 88}, {70, 14}, {92, 38}, {84, 84}, {60, 92}, {42, 12}, {96, 70}, {4, 52}};
    const Character *who = &p->characters[character];
    Camera view = {-TOP_W / 2, -168, p->scale, 1};
    float grow = 2.6f, bob = sinf(time * 4) * 0.03f;
    gfx_rect(0, 0, TOP_W, SCREEN_H, solid(p->grounds[0].color));
    for (int i = 0; i < (int)(sizeof rocks / sizeof rocks[0]); i++)
        gfx_sprite(&p->sprites[p->grounds[0].first + i % p->grounds[0].count], rocks[i][0] * TOP_W / 100.0f, rocks[i][1] * SCREEN_H / 100.0f, 1, 1, 0, WHITE);
    draw_shadow(&view, (Vec){0, 0}, 62 * grow);
    Vec middle = {p->player_center.x * grow, p->player_center.y * grow};
    for (int i = 0; i < p->leg_count; i++) {
        const Leg *leg = &p->legs[i];
        art(p, &view, leg->sprite, (Vec){middle.x + (leg->joint.x + leg->art.x) * grow, middle.y + (leg->joint.y + leg->art.y) * grow}, false, grow, grow, 0, WHITE);
    }
    middle.y -= bob * 30 * grow;
    for (int i = 0; i < who->part_count; i++) art(p, &view, who->parts[i], middle, false, grow * (1 - bob), grow * (1 + bob), 0, WHITE);
    outlined(TOP_W / 2, 10, 2, CENTER, WHITE, "SPUD");
}

void view_world(const Game *g, float zoom) {
    const Pack *p = g->pack;
    int order[MAX_ENEMIES], count = 0;
    Camera view = camera(g, zoom);
    const Camera *c = &view;
    draw_ground(g, c);

    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &g->enemies[i];
        if (!e->on || !on_screen(c, e->at, 110)) continue;
        if (e->warning > 0) {
            Color tint = solid(p->warning_color);
            tint.a = (uint8_t)(170 + 80 * sinf(e->warning * 14));
            art(g->pack, c, p->spr_warning, e->at, false, 1, 1, 0, tint);
            continue;
        }
        int at = count++;       /* keep the list sorted from back to front */
        while (at > 0 && g->enemies[order[at - 1]].at.y > e->at.y) { order[at] = order[at - 1]; at--; }
        order[at] = i;
    }
    for (int i = 0; i < MAX_DROPS; i++) if (g->drops[i].on && on_screen(c, g->drops[i].at, 20)) draw_drop(g, c, i);

    for (int i = 0; i < MAX_BUILT; i++) if (g->built[i].on && on_screen(c, g->built[i].at, 40)) draw_built(g, c, &g->built[i]);
    for (int i = 0; i < g->pet_count; i++) if (on_screen(c, g->pets[i].at, 120)) draw_pet(g, c, &g->pets[i]);
    bool drawn[MAX_PLAYERS] = {false};
    for (int i = 0; i < count; i++) {
        const Enemy *e = &g->enemies[order[i]];
        for (int n = 0; n < g->player_count; n++)
            if (!drawn[n] && e->at.y > g->players[n].at.y) { draw_player(g, c, &g->players[n]); drawn[n] = true; }
        draw_enemy(g, c, e);
    }
    for (int n = 0; n < g->player_count; n++) if (!drawn[n]) draw_player(g, c, &g->players[n]);

    for (int i = 0; i < 8; i++) if (g->beams[i].on) draw_beam(g, c, &g->beams[i]);
    for (int i = 0; i < MAX_BLASTS; i++) if (g->blasts[i].on) draw_blast(c, &g->blasts[i]);
    for (int i = 0; i < MAX_BULLETS; i++) {
        const Bullet *b = &g->bullets[i];
        if (b->on && on_screen(c, b->at, 30)) art(g->pack, c, b->weapon->bullet, b->at, false, 1, 1, atan2f(b->dir.y, b->dir.x), WHITE);
    }
    for (int i = 0; i < MAX_SHOTS; i++) {
        const Shot *s = &g->shots[i];
        if (s->on && on_screen(c, s->at, 30)) draw_shot(c, g, s);
    }
    if (g->light > 0 && g->phase == FIGHTING) draw_fog(g, c);
    for (int i = 0; i < MAX_POPUPS; i++)
        if (g->popups[i].on && on_screen(c, g->popups[i].at, 20)) draw_popup(c, &g->popups[i]);
    for (int n = 0; n < g->player_count; n++) if (&g->players[n] != g->me) draw_partner_mark(c, &g->players[n]);
    draw_hud(g);
}
