/* What is kept on the SD card: the run you are in, and your best results.
   This only fills and checks the memory. main.c reads and writes the files. */
#ifndef SAVE_H
#define SAVE_H

#include "run.h"

typedef struct {
    uint32_t magic, size, mark;     /* mark: which pack it belongs to */
    int screen;
    Run run;
    uint32_t sum;                   /* a damaged file has the wrong one */
} SavedRun;

typedef struct { char name[NAME_LENGTH]; int wins, danger, endless; } Record;      /* danger: the best one won, or -1 */
typedef struct { uint32_t magic; int count; Record list[MAX_CHARACTERS * 2]; uint32_t sum; } Records;

/* Volumes go from 0 to 10. */
typedef struct { uint32_t magic; int music, sounds; bool high, far; uint32_t sum; } Options;

void save_options_check(Options *options, const Pack *pack, bool strong);      /* starting values if there were none */
void save_options(Options *options);

void save_run(SavedRun *saved, const Run *run, int screen);
bool save_run_fits(const SavedRun *saved, const Pack *pack);

void save_records_check(Records *records);          /* empties them if the file was damaged or missing */
const Record *save_record(const Records *records, const char *character);       /* NULL if there is none */
int save_best_danger(const Records *records);        /* the hardest level won with anyone, or -1 */
void save_result(Records *records, const char *character, bool won, int danger, int endless_wave);

#endif
