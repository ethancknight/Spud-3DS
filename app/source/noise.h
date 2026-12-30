/* Sounds asked for during a step. The 3DS side plays them and empties the list. */
#ifndef NOISE_H
#define NOISE_H

#include "pack.h"

#define MAX_NOISES 12

typedef struct { int sound; float loudness; } Noise;
typedef struct { Noise list[MAX_NOISES]; int count; } Noises;

static inline void noise_add(Noises *n, int sound, float loudness) {
    for (int i = 0; i < n->count; i++) if (n->list[i].sound == sound) return;
    if (n->count < MAX_NOISES) n->list[n->count++] = (Noise){sound, loudness};
}

/* luck: any random number from 0 to 1, to vary which version plays */
static inline void noise_effect(Noises *n, const Pack *p, Effect effect, float luck) {
    int count = p->events[effect].count;
    if (count) noise_add(n, p->events[effect].sounds[(int)(luck * (float)count) % count], p->events[effect].loudness);
}

#endif
