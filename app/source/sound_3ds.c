#include "sound_3ds.h"

#include <3ds.h>

#include <string.h>

#define CHANNELS 16

static ndspWaveBuf waves[CHANNELS];
static int16_t *samples;        /* the sound chip can only read this kind of memory */
static bool started;

bool sound_start(const Pack *pack) {
    if (!pack->sound_count || !pack->sound_bytes) return false;
    if (R_FAILED(ndspInit())) return false;
    samples = linearAlloc(pack->sound_bytes);
    if (!samples) { ndspExit(); return false; }
    memcpy(samples, pack->sound_data, pack->sound_bytes);
    DSP_FlushDataCache(samples, pack->sound_bytes);
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (int i = 0; i < CHANNELS; i++) {
        ndspChnReset(i);
        ndspChnSetInterp(i, NDSP_INTERP_LINEAR);
        ndspChnSetRate(i, (float)pack->sound_rate);
        ndspChnSetFormat(i, NDSP_FORMAT_MONO_PCM16);
    }
    memset(waves, 0, sizeof waves);
    return started = true;
}

void sound_play(const Pack *pack, Noises *noises, float volume) {
    for (int n = 0; started && volume > 0 && n < noises->count; n++) {
        const Sound *sound = &pack->sounds[noises->list[n].sound];
        int channel = 0;
        while (channel < CHANNELS && (waves[channel].status == NDSP_WBUF_QUEUED || waves[channel].status == NDSP_WBUF_PLAYING)) channel++;
        if (channel == CHANNELS) break;     /* everything is busy, so skip this one */
        float loud = noises->list[n].loudness * volume, mix[12] = {0};
        mix[0] = mix[1] = loud > 1 ? 1 : loud;
        ndspChnSetMix(channel, mix);
        memset(&waves[channel], 0, sizeof waves[channel]);
        waves[channel].data_vaddr = samples + sound->at / 2;
        waves[channel].nsamples = sound->length;
        ndspChnWaveBufAdd(channel, &waves[channel]);
    }
    noises->count = 0;
}

void sound_stop(void) {
    if (!started) return;
    for (int i = 0; i < CHANNELS; i++) ndspChnWaveBufClear(i);
    ndspExit();
    linearFree(samples);
    started = false;
}
