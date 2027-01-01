/* A second player run by the computer, for the two-player test. It plays and
   shops simply, but well enough to make fights as busy as real ones. */
#ifndef HELPER_H
#define HELPER_H

#include "game.h"

Vec helper_walk(const Game *game, int player);      /* which way it goes now */
void helper_shop(Run *run);                         /* everything between two waves */
/* Skips ahead: gives a run what it would have by that wave. */
void helper_skip_to(Run *run, int wave);

#endif
