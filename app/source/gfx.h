/* The few drawing jobs the game needs. gfx_3ds.c does them on the console. */
#ifndef GFX_H
#define GFX_H

#include "pack.h"

#define TOP_W 400
#define BOTTOM_W 320
#define SCREEN_H 240

typedef struct { uint8_t r, g, b, a; } Color;
typedef enum { LEFT, CENTER, RIGHT } Align;

/* x, y is the middle of the picture. Negative sizes flip it. Angle in radians. */
void gfx_sprite(const Sprite *sprite, float x, float y, float grow_x, float grow_y, float angle, Color tint);
void gfx_rect(float x, float y, float w, float h, Color color);
/* A dark patch. The numbers say how dark each corner is, 0 to 255:
   top left, top right, bottom left, bottom right. */
void gfx_shade(float x, float y, float w, float h, const uint8_t dark[4]);
void gfx_oval(float x, float y, float w, float h, Color color);
/* size 1 is about 30 pixels tall */
void gfx_text(float x, float y, float size, Align align, Color color, const char *text);

#endif
