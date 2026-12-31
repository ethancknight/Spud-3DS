#include "save.h"

#include <stddef.h>
#include <string.h>

#define OPTIONS_MAGIC 0x314f5053u
#define RUN_MAGIC 0x31525053u
#define RECORDS_MAGIC 0x31425053u

static uint32_t add_up(const void *data, size_t size) {
    uint32_t sum = 2166136261u;
    for (size_t i = 0; i < size; i++) sum = (sum ^ ((const uint8_t *)data)[i]) * 16777619u;
    return sum;
}

static int steps(float volume) { return volume <= 0 ? 0 : volume >= 1 ? 10 : (int)(volume * 10 + 0.5f); }

void save_options_check(Options *o, const Pack *pack, bool strong) {
    if (o->magic == OPTIONS_MAGIC && o->sum == add_up(o, offsetof(Options, sum)) && o->music >= 0 && o->music <= 10 && o->sounds >= 0 && o->sounds <= 10) return;
    memset(o, 0, sizeof *o);
    o->magic = OPTIONS_MAGIC;
    o->music = steps(pack->music_volume);
    o->sounds = steps(pack->volume);
    o->high = strong;
}

void save_options(Options *o) { o->sum = add_up(o, offsetof(Options, sum)); }

void save_run(SavedRun *s, const Run *run, int screen) {
    memset(s, 0, sizeof *s);
    s->magic = RUN_MAGIC;
    s->size = sizeof *s;
    s->mark = run->pack->mark;
    s->screen = screen;
    s->run = *run;
    s->run.pack = NULL;
    s->sum = add_up(s, offsetof(SavedRun, sum));
}

bool save_run_fits(const SavedRun *s, const Pack *pack) {
    return s->magic == RUN_MAGIC && s->size == sizeof *s && s->mark == pack->mark && s->sum == add_up(s, offsetof(SavedRun, sum));
}

void save_records_check(Records *r) {
    if (r->magic == RECORDS_MAGIC && r->count >= 0 && r->count <= MAX_CHARACTERS * 2 && r->sum == add_up(r, offsetof(Records, sum))) return;
    memset(r, 0, sizeof *r);
    r->magic = RECORDS_MAGIC;
}

const Record *save_record(const Records *r, const char *character) {
    for (int i = 0; i < r->count; i++) if (!strncmp(r->list[i].name, character, NAME_LENGTH)) return &r->list[i];
    return NULL;
}

int save_best_danger(const Records *r) {
    int best = -1;
    for (int i = 0; i < r->count; i++) if (r->list[i].danger > best) best = r->list[i].danger;
    return best;
}

void save_result(Records *r, const char *character, bool won, int danger, int endless_wave) {
    Record *best = (Record *)save_record(r, character);
    if (!best) {
        if (r->count == MAX_CHARACTERS * 2) return;
        best = &r->list[r->count++];
        memset(best, 0, sizeof *best);
        strncpy(best->name, character, NAME_LENGTH - 1);
        best->danger = -1;
    }
    best->wins += won;
    if (won && danger > best->danger) best->danger = danger;
    if (endless_wave > best->endless) best->endless = endless_wave;
    r->sum = add_up(r, offsetof(Records, sum));
}
