#include "helper.h"

#include "fight.h"

static Vec flee(Vec way, Vec from, Vec me, float reach, float fear) {
    Vec d = sub(me, from);
    float far = dot(d, d) + 1;
    return far < reach * reach ? add(way, times(d, fear / far)) : way;
}

Vec helper_walk(const Game *g, int player) {
    const Player *who = &g->players[player], *other = &g->players[!player];
    Vec way = {0, 0}, loot = {0, 0};
    float near = 500 * 500, room = 170;
    for (int i = 0; i < MAX_ENEMIES; i++) {
        const Enemy *e = &g->enemies[i];
        if (e->on && g->pack->kinds[e->kind].is_tree <= 0) way = flee(way, e->at, who->at, 230, e->warning > 0 ? 90 : 300);
    }
    for (int i = 0; i < MAX_SHOTS; i++) if (g->shots[i].on) way = flee(way, g->shots[i].at, who->at, 150, 250);
    for (int i = 0; i < MAX_DROPS; i++) {
        if (!g->drops[i].on || g->drops[i].pulled) continue;
        Vec d = sub(g->drops[i].at, who->at);
        if (dot(d, d) < near) { near = dot(d, d); loot = d; }
    }
    way = add(way, times(loot, 0.8f / (length(loot) + 1)));
    Vec apart = sub(other->at, who->at);            /* doesn't wander off too far */
    if (g->player_count > 1 && !other->down && length(apart) > 450) way = add(way, times(apart, 1 / length(apart)));
    if (who->at.x < room) way.x += 2 * (room - who->at.x) / room;
    if (who->at.y < room) way.y += 2 * (room - who->at.y) / room;
    if (g->zone_w - who->at.x < room) way.x -= 2 * (room - g->zone_w + who->at.x) / room;
    if (g->zone_h - who->at.y < room) way.y -= 2 * (room - g->zone_h + who->at.y) / room;
    return way;
}

static bool combine_one(Run *run) {
    for (int i = 0; i < run->weapon_count; i++) if (run_combine_partner(run, i) >= 0 && run_combine(run, i)) return true;
    return false;
}

static bool buy_one(Run *run) {
    int best = -1;
    for (int i = 0; i < OFFERS; i++) if (run_can_buy(run, i) && (best < 0 || run->offers[i].weapon)) best = i;
    return best >= 0 && run_buy(run, best);
}

void helper_shop(Run *run) {
    for (int i = 0; i < 40 && run->crates_waiting + run->red_crates_waiting > 0; i++) {
        run_open_crate(run);
        run_close_crate(run, true);
    }
    for (int i = 0; i < 60 && run->levels_waiting > 0; i++) {
        run_roll_choices(run);
        run_take_choice(run, 0);
    }
    run_open_shop(run);
    for (int i = 0; i < 80; i++) {
        if (combine_one(run) || buy_one(run)) continue;
        if (run->rerolls > 5 || run->materials < run->wave * 12 + run_reroll_price(run) || !run_reroll(run)) break;
    }
    run_leave_shop(run);
}

void helper_skip_to(Run *run, int wave) {
    run->earned[MAX_HP] += 40;                  /* the computer shops badly, so this evens it out */
    run->earned[ARMOR] += 5;
    while (run->wave < wave) {
        int harvested, before = run->wave;
        run_begin_wave(run);
        run_gain(run, 10 + 27 * (run->wave < 13 ? run->wave : 13));     /* about what a careful player picks up */
        run->crates_waiting += run->wave % 2;
        run_finish_wave(run, 0, &harvested);
        helper_shop(run);
        if (run->wave <= before) return;
    }
}
