#ifndef GFX_3DS_H
#define GFX_3DS_H

#include "gfx.h"

bool gfx_start(const Pack *pack);
void gfx_stop(void);
/* Turns the wide mode of the top screen and the sharper art on or off. False if
   this console or SD card can't, and then it stays off. */
bool gfx_set_high(const Pack *pack, const char *art_file, bool on);
void gfx_frame_begin(void);
void gfx_target_top(void);
void gfx_target_bottom(void);
void gfx_frame_end(void);

#endif
