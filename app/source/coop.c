#include "coop.h"

#include <stddef.h>
#include <string.h>

#include "link.h"

#define PROTOCOL 1
#define PART 900                /* bytes of a run in one message */
#define PARTS ((sizeof(Run) + PART - 1) / PART)
#define SILENCE 8000000u        /* microseconds without a word before giving up */
#define LOOK_EVERY 500000u

/* What every message starts with. It says everything again each time, so it
   doesn't matter if some get lost. */
typedef struct {
    uint32_t magic, build, mark, number;
    int32_t round, place, lock_round;
    int32_t got_round;                      /* the newest run that arrived whole */
    int32_t run_round;                      /* which run the part below is from, or 0 */
    uint32_t part, part_size, run_sum, lock_size;
    uint32_t bye;
    uint32_t sum;                           /* of the whole message */
} Head;

typedef struct { Head head; uint8_t rest[sizeof(Message) + PART]; } Packet;

#define MAGIC 0x53435550u
#define BUILD ((uint32_t)sizeof(Run) << 8 | PROTOCOL)

static uint32_t add_up(uint32_t sum, const void *data, size_t size) {
    const uint8_t *bytes = data;
    for (size_t i = 0; i < size; i++) sum = (sum ^ bytes[i]) * 16777619u;
    return sum;
}

static uint32_t packet_sum(const Packet *p, size_t size) {
    uint32_t sum = add_up(2166136261u, p, offsetof(Head, sum));
    return add_up(sum, p->rest, size - sizeof(Head));
}

static void end(Coop *c, const char *problem) {
    if (c->gone) return;
    c->gone = true;
    c->problem = problem;
}

void coop_open(Coop *c, bool host, uint32_t mark) {
    memset(c, 0, sizeof *c);
    c->on = true;
    c->host = host;
    c->mark = mark;
    c->round = 1;
}

/* ---- sending ------------------------------------------------------------- */

static void send(Coop *c, uint32_t clock, bool bye) {
    Packet p;
    size_t used = 0;
    memset(&p.head, 0, sizeof p.head);
    p.head.magic = MAGIC;
    p.head.build = BUILD;
    p.head.mark = c->mark;
    p.head.number = ++c->sent;
    p.head.round = c->round;
    p.head.place = c->place;
    p.head.got_round = c->got_round;
    p.head.bye = bye;
    /* The last fight's presses keep going out until the next one starts: the
       other system may not have all of them yet. */
    if (c->lock_round) {
        Message m;
        p.head.lock_round = c->lock_round;
        used = p.head.lock_size = (uint32_t)lock_write(&c->lock, &m, clock);
        memcpy(p.rest, &m, used);
    }
    if (c->out_round > c->their_got) {
        size_t from = (size_t)c->out_part * PART;
        p.head.run_round = c->out_round;
        p.head.part = (uint32_t)c->out_part;
        p.head.part_size = (uint32_t)(sizeof(Run) - from < PART ? sizeof(Run) - from : PART);
        p.head.run_sum = add_up(2166136261u, c->out, sizeof c->out);
        memcpy(p.rest + used, c->out + from, p.head.part_size);
        used += p.head.part_size;
        c->out_part = (c->out_part + 1) % (int)PARTS;
    }
    p.head.sum = packet_sum(&p, sizeof(Head) + used);
    if (!link_send(&p, sizeof(Head) + used) && !bye) end(c, "The connection was lost.");
}

void coop_send(Coop *c, uint32_t clock) {
    if (!c->on || c->gone || !c->opened) return;
    if (c->met || (c->host ? link_there() : c->looked_at)) send(c, clock, false);
}

void coop_close(Coop *c) {
    if (c->met && !c->gone) for (int i = 0; i < 4; i++) send(c, c->heard_at, true);
    if (c->opened) link_close();
    c->on = c->opened = c->met = false;
    c->lock_round = 0;
}

/* ---- receiving ------------------------------------------------------------- */

static void take_part(Coop *c, const Head *h, const uint8_t *data) {
    if (h->run_round <= c->got_round || h->part >= PARTS) return;
    size_t from = (size_t)h->part * PART;
    if (from + h->part_size > sizeof c->in || (h->part + 1 < PARTS && h->part_size != PART)) return;
    if (h->run_round != c->in_round) { c->in_round = h->run_round; c->in_parts = 0; }
    memcpy(c->in + from, data, h->part_size);
    c->in_parts |= 1u << h->part;
    if (c->in_parts != (1u << PARTS) - 1) return;
    c->in_parts = 0;
    if (add_up(2166136261u, c->in, sizeof c->in) == h->run_sum) c->got_round = c->in_round;
}

static void read(Coop *c, const Packet *p, size_t size, uint32_t clock) {
    const Head *h = &p->head;
    if (size < sizeof *h || h->magic != MAGIC || h->sum != packet_sum(p, size)) return;
    if (h->build != BUILD || h->mark != c->mark) {
        for (int i = 0; i < 4; i++) send(c, clock, false);      /* so the other one finds out too */
        end(c, "Both systems need the same Spud and data.pak.");
        return;
    }
    if (h->lock_size > sizeof(Message) || h->part_size > PART || sizeof *h + h->lock_size + h->part_size != size) return;
    c->met = true;
    c->heard_at = clock;
    if (h->bye) { end(c, "The other player left."); return; }
    if (h->round > c->their_round || (h->round == c->their_round && h->place > (int)c->their_place)) {
        c->their_round = h->round;
        c->their_place = (Place)h->place;
    }
    if (h->got_round > c->their_got) c->their_got = h->got_round;
    if (h->lock_size && c->lock_round && h->lock_round == c->lock_round) lock_read(&c->lock, p->rest, h->lock_size, clock);
    if (h->run_round) take_part(c, h, p->rest + h->lock_size);
}

/* Finds the other system. Looking takes a moment, so not on every frame. */
static void look(Coop *c, uint32_t clock) {
    if (!c->look_at) { c->look_at = clock | 1; return; }        /* so the screen shows first */
    if (clock - c->look_at < LOOK_EVERY / 4) return;
    if (!c->opened) {
        if (!link_open() || (c->host && !link_host())) { link_close(); end(c, link_problem()); return; }
        c->opened = true;
    }
    if (c->host || c->looked_at || clock - c->look_at < LOOK_EVERY) return;
    bool joined;
    if (!link_join(&joined)) { end(c, link_problem()); return; }
    if (joined) { c->looked_at = clock | 1; c->heard_at = clock; }
    c->look_at = clock | 1;
}

void coop_receive(Coop *c, uint32_t clock) {
    static union { Packet packet; uint8_t bytes[1500]; } in;
    if (!c->on || c->gone) return;
    if (!c->met) look(c, clock);
    if (c->gone || !c->opened || (!c->host && !c->looked_at)) return;
    size_t size;
    for (int i = 0; i < 32 && !c->gone && (size = link_receive(&in, sizeof in)); i++) if (size <= sizeof(Packet)) read(c, &in.packet, size, clock);
    if (c->gone || (c->host && !c->met)) return;
    uint32_t quiet = clock - c->heard_at;
    if (quiet > SILENCE || (quiet > 1000000 && !link_there())) end(c, "The other 3DS stopped answering.");
}

/* ---- rounds ----------------------------------------------------------------- */

void coop_next_round(Coop *c) {
    c->round++;
    c->place = CHOOSING;
}

void coop_ready(Coop *c, const Run *mine) {
    Run copy = *mine;
    copy.pack = NULL;           /* means nothing on the other system */
    memcpy(c->out, &copy, sizeof copy);
    c->out_round = c->round;
    c->out_part = 0;
    c->place = READY;
}

bool coop_reached(const Coop *c, Place place) {
    return c->their_round > c->round || (c->their_round == c->round && c->their_place >= place);
}

bool coop_take(Coop *c, const Pack *pack, Run *theirs) {
    if (c->got_round != c->round) return false;
    memcpy(theirs, c->in, sizeof *theirs);
    theirs->pack = pack;
    bool fits = theirs->character >= 0 && theirs->character < pack->character_count && theirs->wave > 0 && theirs->danger >= 0 &&
                theirs->danger < pack->danger_count && theirs->weapon_count >= 0 && theirs->weapon_count <= MAX_HELD;
    for (int i = 0; fits && i < theirs->weapon_count; i++) fits = theirs->weapons[i] >= 0 && theirs->weapons[i] < pack->weapon_count;
    if (!fits) end(c, "The two games don't match.");
    return fits;
}

/* ---- fights ------------------------------------------------------------------- */

void coop_begin_fight(Coop *c) {
    lock_start(&c->lock);
    c->lock_round = c->round;
    c->pending = 0;
    c->wait = 0;
}

static int8_t hundredths(float v) { return (int8_t)(v > 1 ? 100 : v < -1 ? -100 : v * 100); }

bool coop_press(Coop *c, Vec stick, int buttons, Press both[2]) {
    Press mine, theirs;
    c->pending |= (uint16_t)buttons;
    if (lock_press(&c->lock, (Press){hundredths(stick.x), hundredths(stick.y), c->pending}, COOP_DELAY)) c->pending = 0;
    /* Only if the games drifted apart: the other one's fight is over, this one isn't. */
    if (c->their_round > c->lock_round && c->lock.step >= c->lock.theirs_until)
        c->lock.theirs[c->lock.theirs_until++ % KEPT] = (Press){0, 0, 0};
    if (!lock_ready(&c->lock, &mine, &theirs)) { c->wait += STEP; return false; }
    c->wait = 0;
    both[0] = c->host ? mine : theirs;
    both[1] = c->host ? theirs : mine;
    return true;
}

void coop_stepped(Coop *c, const Game *g) {
    uint32_t sum = 2166136261u;
    if ((c->lock.step + 1) % CHECK_EVERY == 0) {
        for (int i = 0; i < g->player_count; i++) {
            const Player *p = &g->players[i];
            sum = add_up(sum, &p->at, sizeof p->at);
            sum = add_up(sum, &p->health, sizeof p->health);
            sum = add_up(sum, &p->run->seed, sizeof p->run->seed);
            sum = add_up(sum, &p->run->materials, sizeof p->run->materials);
            sum = add_up(sum, &p->run->xp, sizeof p->run->xp);
        }
        for (int i = 0; i < MAX_ENEMIES; i++) {
            const Enemy *e = &g->enemies[i];
            if (!e->on) continue;
            sum = add_up(sum, &e->at, sizeof e->at);
            sum = add_up(sum, &e->health, sizeof e->health);
        }
    }
    lock_done(&c->lock, sum);
}
