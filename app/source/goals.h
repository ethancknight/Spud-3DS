/* Unlocking characters, items and weapons. What you have to do comes from
   data.pak; this keeps count and says what is open. */
#ifndef GOALS_H
#define GOALS_H

#include "save.h"

/* Kept on the SD card. The numbers are tied to names, so they still fit after
   data.pak was made again. */
typedef struct {
    uint32_t magic;
    bool everything;                /* skip all this: everything is open */
    bool left_late;                 /* went to the menu in the last seconds of a wave */
    bool lost_once;
    int totals[TOTALS];
    int done_count;
    uint32_t done[MAX_GOALS * 2];
    int spare[16];                  /* for later versions */
    uint32_t sum;
} Progress;

void goals_check(Progress *progress);               /* starts over if the file was damaged or missing */
bool goals_fits(const Progress *progress);          /* false for a damaged file */
void goals_seal(Progress *progress);                /* before writing it */
bool goals_done(const Progress *progress, const Pack *pack, int goal);
bool goals_open(const Progress *progress, const Pack *pack, int goal_number);      /* takes the "goal" of an item, weapon or character */
void goals_prepare(const Progress *progress, Run *run);      /* keeps locked things out of this run's shops */

/* Looks for goals that were just reached. run is NULL between runs. Returns
   how many, and puts the first ones in fresh. */
int goals_look(Progress *progress, const Pack *pack, Run *run, const Records *records, int *fresh, int room);
/* How far along a goal is, or false if there's nothing to count. */
bool goals_count(const Progress *progress, const Pack *pack, int goal, int *have, int *need);

#endif
