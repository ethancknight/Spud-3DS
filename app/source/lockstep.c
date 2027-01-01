#include "lockstep.h"

#include <string.h>

#define MARK (0x53505500u | MESSAGE_VERSION)
#define HEAD offsetof(Message, presses)
#define CHECKS (sizeof ((Lockstep *)0)->checks / sizeof(uint32_t))

void lock_start(Lockstep *lock) { memset(lock, 0, sizeof *lock); }

bool lock_press(Lockstep *lock, Press press, uint32_t delay) {
    if (delay > MOST_DELAY) delay = MOST_DELAY;
    bool taken = false;
    while (lock->mine_until <= lock->step + delay) {
        lock->mine[lock->mine_until++ % KEPT] = press;
        press.buttons = 0;              /* one press must not count twice */
        taken = true;
    }
    return taken;
}

size_t lock_write(Lockstep *lock, Message *m, uint32_t clock) {
    memset(m, 0, sizeof *m);
    m->mark = MARK;
    m->number = ++lock->sent;
    m->first = lock->they_want;
    m->wanted = lock->theirs_until;
    m->sent_at = clock;
    m->answer_to = lock->their_clock;
    m->held = lock->heard ? clock - lock->heard_at : UINT32_MAX;
    /* Always the newest sum the other side can already have reached. */
    uint32_t last = lock->step / CHECK_EVERY;
    if (last) {
        m->check_step = last * CHECK_EVERY;
        m->check = lock->checks[last % CHECKS];
    }
    /* Everything the other side hasn't confirmed, so a lost message does no harm. */
    while (m->count < MOST_SENT && m->first + m->count < lock->mine_until) {
        m->presses[m->count] = lock->mine[(m->first + m->count) % KEPT];
        m->count++;
    }
    return HEAD + m->count * sizeof(Press);
}

static void compare(Lockstep *lock) {
    if (!lock->have_their_check || lock->differs) return;
    uint32_t place = lock->their_check_step / CHECK_EVERY % CHECKS;
    if (lock->check_steps[place] != lock->their_check_step) return;     /* not there yet, or long past */
    lock->have_their_check = false;
    lock->compared++;
    if (lock->checks[place] != lock->their_check) {
        lock->differs = true;
        lock->differs_at = lock->their_check_step;
    }
}

bool lock_read(Lockstep *lock, const void *data, size_t size, uint32_t clock) {
    Message m;
    if (size < HEAD || size > sizeof m) return false;
    memset(&m, 0, sizeof m);
    memcpy(&m, data, size);
    if (m.mark != MARK || m.count > MOST_SENT || size != HEAD + m.count * sizeof(Press)) return false;
    /* Neither side can ever be this far ahead of the other. */
    if (m.wanted > lock->mine_until || m.first > lock->theirs_until || m.first + KEPT / 2 < lock->theirs_until) return false;
    lock->arrived++;
    if (m.wanted > lock->they_want) lock->they_want = m.wanted;
    for (uint32_t i = 0; i < m.count; i++)
        if (m.first + i == lock->theirs_until) lock->theirs[lock->theirs_until++ % KEPT] = m.presses[i];
    if (lock->heard && m.number <= lock->newest) return true;           /* arrived out of order */
    lock->newest = m.number;
    if (m.held != UINT32_MAX) {
        uint32_t trip = clock - m.answer_to - m.held;
        if (trip < 10000000) {
            lock->trips++;
            lock->trip_sum += trip;
            if (trip > lock->worst_trip) lock->worst_trip = trip;
        }
    }
    lock->their_clock = m.sent_at;
    lock->heard_at = clock;
    lock->heard = true;
    if (m.check_step > lock->their_check_step) {       /* the same sum comes many times */
        lock->their_check_step = m.check_step;
        lock->their_check = m.check;
        lock->have_their_check = true;
        compare(lock);
    }
    return true;
}

bool lock_ready(const Lockstep *lock, Press *mine, Press *theirs) {
    if (lock->step >= lock->mine_until || lock->step >= lock->theirs_until) return false;
    *mine = lock->mine[lock->step % KEPT];
    *theirs = lock->theirs[lock->step % KEPT];
    return true;
}

void lock_done(Lockstep *lock, uint32_t check) {
    lock->step++;
    if (lock->step % CHECK_EVERY) return;
    uint32_t place = lock->step / CHECK_EVERY % CHECKS;
    lock->checks[place] = check;
    lock->check_steps[place] = lock->step;
    compare(lock);
}
