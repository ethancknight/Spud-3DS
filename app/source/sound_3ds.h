#ifndef SOUND_3DS_H
#define SOUND_3DS_H

#include "noise.h"

/* The game plays on in silence if sound can't start. */
bool sound_start(const Pack *pack);
void sound_play(const Pack *pack, Noises *noises, float volume);
void sound_stop(void);

#endif
