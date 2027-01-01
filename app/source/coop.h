/* Two systems playing one run together. Between fights each player only changes
   their own run, and sends it over when done. During a fight both systems play
   the same thing and swap only presses (lockstep.h). Doesn't know about screens. */
#ifndef COOP_H
#define COOP_H

#include "game.h"
#include "lockstep.h"

#define COOP_DELAY 2            /* steps before a press counts, about 33 ms */

/* What a round is made of. A new one starts after every fight. */
typedef enum { CHOOSING, CHOSEN, READY } Place;       /* choosing: crates and level-ups, or a character */

enum { PRESS_PAUSE = 1, PRESS_SKIP = 2 };

typedef struct {
    bool on, host, opened, met;     /* met: heard from the other system */
    bool gone;                      /* and it's over */
    const char *problem;            /* why */
    uint32_t mark, look_at;
    int round, their_round;
    Place place, their_place;

    Lockstep lock;
    int lock_round;                 /* the round the fight belongs to, or 0 */
    uint16_t pending;               /* buttons that still have to go out */
    float wait;                     /* seconds the fight has been waiting for the other one */

    uint32_t heard_at, looked_at, sent;
    int out_round, out_part, in_round, got_round, their_got;    /* runs going out and coming in */
    uint32_t in_parts;
    uint8_t out[sizeof(Run)], in[sizeof(Run)];
} Coop;

void coop_open(Coop *coop, bool host, uint32_t mark);       /* mark: from the pack, which must be the same */
void coop_close(Coop *coop);
/* Both once per frame. clock is in microseconds. */
void coop_receive(Coop *coop, uint32_t clock);
void coop_send(Coop *coop, uint32_t clock);

void coop_next_round(Coop *coop);
void coop_ready(Coop *coop, const Run *mine);               /* done with this round: sends your run */
bool coop_reached(const Coop *coop, Place place);           /* whether the other player got there too */
bool coop_take(Coop *coop, const Pack *pack, Run *theirs);  /* their run, once all of it is here */

void coop_begin_fight(Coop *coop);
/* Once per step. True if both players' presses are there: then play the step and
   call coop_stepped. both[0] is the host's. */
bool coop_press(Coop *coop, Vec stick, int buttons, Press both[2]);
void coop_stepped(Coop *coop, const Game *game);

#endif
