#include "music_3ds.h"

#include <3ds.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* A public domain MP3 reader: https://github.com/lieff/minimp3 */
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wimplicit-fallthrough"
#define MINIMP3_ONLY_MP3
#define MINIMP3_NO_SIMD
#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"
#pragma GCC diagnostic pop

#define FOLDER "sdmc:/3ds/spud/music/"
#define CHANNEL 20              /* sound effects use the first 16 */
#define BUFFERS 4
#define FRAMES 10               /* in one buffer: about a quarter of a second */
#define FILE_ROOM (32 * 1024)
#define STACK (40 * 1024)
#define BUFFER_BYTES (FRAMES * MINIMP3_MAX_SAMPLES_PER_FRAME * sizeof(int16_t))
#define SHORT_NAP 20000000LL    /* 20 ms */

static struct {
    Thread thread;
    volatile bool stop;
    int songs, last;
    unsigned int seed;
    int16_t *samples;           /* in memory the sound chip can read */
    ndspWaveBuf waves[BUFFERS];
    FILE *file;
    uint8_t room[FILE_ROOM];
    size_t have;                /* bytes in room */
    bool ended;
    mp3dec_t decoder;
    int rate, channels;
} m;

static void read_more(void) {
    size_t got = fread(m.room + m.have, 1, FILE_ROOM - m.have, m.file);
    m.have += got;
    if (!got) m.ended = true;
}

static void forget(size_t bytes) {
    if (bytes > m.have) bytes = m.have;
    m.have -= bytes;
    memmove(m.room, m.room + bytes, m.have);
}

static bool open_next(void) {
    char path[64];
    int pick = 1;
    if (m.file) fclose(m.file);
    if (m.songs > 1) do {
        m.seed = m.seed * 1664525u + 1013904223u;
        pick = 1 + (int)((m.seed >> 16) % (unsigned int)m.songs);
    } while (pick == m.last);
    m.last = pick;
    snprintf(path, sizeof path, FOLDER "%d.mp3", pick);
    m.file = fopen(path, "rb");
    m.have = 0;
    m.ended = false;
    mp3dec_init(&m.decoder);
    if (!m.file) return false;
    read_more();
    if (m.have > 10 && !memcmp(m.room, "ID3", 3)) {     /* skip the cover picture and such */
        long tag = 10 + ((long)(m.room[6] & 127) << 21 | (m.room[7] & 127) << 14 | (m.room[8] & 127) << 7 | (m.room[9] & 127));
        fseek(m.file, tag, SEEK_SET);
        m.have = 0;
        read_more();
    }
    return true;
}

/* Fills one buffer. Returns how many samples it holds for each ear. */
static int decode(int16_t *to) {
    int total = 0;
    for (int frame = 0; frame < FRAMES && !m.stop;) {
        mp3dec_frame_info_t info;
        if (m.have < 8 * 1024 && !m.ended) read_more();
        int got = mp3dec_decode_frame(&m.decoder, m.room, (int)m.have, to + total * 2, &info);
        if (got > 0 && total && (info.hz != m.rate || info.channels != m.channels)) return total;
        if (!info.frame_bytes) return total;            /* the end */
        forget((size_t)info.frame_bytes);
        if (got <= 0) continue;
        m.rate = info.hz;
        m.channels = info.channels;
        if (info.channels == 1)
            for (int i = got - 1; i >= 0; i--) to[(total + i) * 2] = to[(total + i) * 2 + 1] = to[total * 2 + i];
        total += got;
        frame++;
    }
    return total;
}

static void play_songs(void *unused) {
    (void)unused;
    int failed = 0;
    for (int next = 0; !m.stop;) {
        ndspWaveBuf *wave = &m.waves[next];
        if (wave->status == NDSP_WBUF_QUEUED || wave->status == NDSP_WBUF_PLAYING) { svcSleepThread(SHORT_NAP); continue; }
        int16_t *to = m.samples + (size_t)next * BUFFER_BYTES / sizeof(int16_t);
        int count = m.file ? decode(to) : 0;
        if (!count) {
            if (++failed > 5) break;                    /* the files can't be played */
            open_next();
            continue;
        }
        failed = 0;
        ndspChnSetRate(CHANNEL, (float)m.rate);
        DSP_FlushDataCache(to, (u32)count * 4);
        memset(wave, 0, sizeof *wave);
        wave->data_vaddr = to;
        wave->nsamples = (u32)count;
        ndspChnWaveBufAdd(CHANNEL, wave);
        next = (next + 1) % BUFFERS;
    }
    if (m.file) fclose(m.file);
    m.file = NULL;
}

static bool song_exists(int number) {
    char path[64];
    snprintf(path, sizeof path, FOLDER "%d.mp3", number);
    FILE *file = fopen(path, "rb");
    if (file) fclose(file);
    return file != NULL;
}

void music_volume(float volume) {
    float mix[12] = {0};
    if (!m.samples) return;
    mix[0] = mix[1] = volume > 1 ? 1 : volume;
    ndspChnSetMix(CHANNEL, mix);
    ndspChnSetPaused(CHANNEL, volume <= 0);
}

void music_start(unsigned int seed) {
    while (m.songs < 50 && song_exists(m.songs + 1)) m.songs++;
    if (!m.songs || R_FAILED(ndspInit())) return;
    m.samples = linearAlloc(BUFFER_BYTES * BUFFERS);
    if (!m.samples) { ndspExit(); return; }
    ndspChnReset(CHANNEL);
    ndspChnSetInterp(CHANNEL, NDSP_INTERP_LINEAR);
    ndspChnSetFormat(CHANNEL, NDSP_FORMAT_STEREO_PCM16);
    music_volume(0);
    m.seed = seed;
    s32 priority = 0x30;
    svcGetThreadPriority(&priority, CUR_THREAD_HANDLE);
    /* The second processor is mostly idle, so ask for a share of it. If that
       isn't allowed, use the time the game leaves over on the first one. */
    if (R_SUCCEEDED(APT_SetAppCpuTimeLimit(30))) m.thread = threadCreate(play_songs, NULL, STACK, priority - 1, 1, false);
    if (!m.thread) m.thread = threadCreate(play_songs, NULL, STACK, priority + 1, -2, false);
    if (m.thread) return;
    linearFree(m.samples);
    m.samples = NULL;
    ndspExit();
}

void music_stop(void) {
    if (!m.samples) return;
    m.stop = true;
    threadJoin(m.thread, U64_MAX);
    threadFree(m.thread);
    ndspChnWaveBufClear(CHANNEL);
    ndspExit();
    linearFree(m.samples);
    m.samples = NULL;
}
