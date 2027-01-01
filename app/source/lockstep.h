/* Keeps two games identical by swapping only what each player presses.

   Both sides run the same steps with the same presses. What you press now is
   used a few steps later ("delay"), so it can reach the other side in time. If
   it doesn't, the game waits. Nothing in here is specific to the 3DS. */
#ifndef LOCKSTEP_H
#define LOCKSTEP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define KEPT 256            /* steps of presses remembered, a power of two */
#define MOST_SENT 48        /* steps of presses in one message */
#define MOST_DELAY 12
#define CHECK_EVERY 30      /* steps between comparing both games */
#define MESSAGE_VERSION 1

typedef struct { int8_t x, y; uint16_t buttons; } Press;

typedef struct {
    uint32_t mark;
    uint32_t number;            /* counts messages, to notice lost ones */
    uint32_t first;             /* the step the first press below is for */
    uint32_t wanted;            /* the first step the sender has no press for yet */
    uint32_t sent_at;           /* the sender's clock, in microseconds */
    uint32_t answer_to;         /* sent_at of the newest message it got */
    uint32_t held;              /* how long ago it got that one, in microseconds */
    uint32_t check_step, check; /* a sum of its whole game at some step */
    uint32_t count;
    Press presses[MOST_SENT];
} Message;

typedef struct {
    uint32_t step;                      /* the next step to play */
    Press mine[KEPT], theirs[KEPT];
    uint32_t mine_until, theirs_until;  /* the first step without a press */
    uint32_t they_want;

    uint32_t sent, newest, arrived;     /* messages */
    uint32_t their_clock, heard_at;
    bool heard;
    uint32_t trips, worst_trip;         /* there and back, in microseconds */
    uint64_t trip_sum;

    uint32_t checks[KEPT / CHECK_EVERY + 1], check_steps[KEPT / CHECK_EVERY + 1];
    uint32_t their_check, their_check_step;
    bool have_their_check;
    uint32_t compared;
    bool differs;                       /* the two games aren't the same anymore */
    uint32_t differs_at;
} Lockstep;

void lock_start(Lockstep *lock);
/* What is pressed now. True once it was taken: until then, keep buttons for the next call. */
bool lock_press(Lockstep *lock, Press press, uint32_t delay);
/* Fills in a message and gives its size. clock is in microseconds. */
size_t lock_write(Lockstep *lock, Message *message, uint32_t clock);
/* False if it isn't a message from this program. */
bool lock_read(Lockstep *lock, const void *data, size_t size, uint32_t clock);
/* True if both presses for the next step are here. Then play it and call lock_done. */
bool lock_ready(const Lockstep *lock, Press *mine, Press *theirs);
void lock_done(Lockstep *lock, uint32_t check);

#endif
