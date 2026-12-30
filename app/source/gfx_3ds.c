#include "gfx_3ds.h"

#include <3ds.h>
#include <citro2d.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

static C3D_RenderTarget *top, *bottom;
static C3D_Tex sheet;
static C2D_TextBuf words;
static C3D_Tex sharp[MAX_SHEETS];
static int sharp_count;
static bool started, has_sheet, on_top;

static u32 pack_color(Color c) { return C2D_Color32(c.r, c.g, c.b, c.a); }

bool gfx_start(const Pack *pack) {
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(8192);
    C2D_Prepare();
    C2D_SetTintMode(C2D_TintMult);
    started = true;
    top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    words = C2D_TextBufNew(4096);
    if (!top || !bottom || !words) return false;
    u16 side = (u16)pack->texture_size;
    if (!C3D_TexInit(&sheet, side, side, GPU_RGBA8) || sheet.size != pack->texture_bytes) return false;
    has_sheet = true;
    C3D_TexUpload(&sheet, pack->texture);
    C3D_TexSetFilter(&sheet, GPU_LINEAR, GPU_LINEAR);
    C3D_TexFlush(&sheet);
    return true;
}

/* ---- high resolution ------------------------------------------------------- */

static void drop_sharp(void) {
    while (sharp_count > 0) C3D_TexDelete(&sharp[--sharp_count]);
}

static bool load_sharp(const Pack *pack, const char *path) {
    uint32_t head[4];
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    bool ok = fread(head, 1, sizeof head, file) == sizeof head && !memcmp(head, "SHRP", 4) && head[1] == pack->mark &&
              head[2] == (uint32_t)pack->texture_size && head[3] <= MAX_SHEETS;
    for (uint32_t i = 0; ok && i < head[3]; i++) {
        C3D_Tex *tex = &sharp[sharp_count];
        ok = C3D_TexInit(tex, (u16)head[2], (u16)head[2], GPU_RGBA8);
        if (!ok) break;
        sharp_count++;
        ok = fread(tex->data, 1, tex->size, file) == tex->size;
        C3D_TexSetFilter(tex, GPU_LINEAR, GPU_LINEAR);
        C3D_TexFlush(tex);
    }
    fclose(file);
    for (int i = 0; ok && i < pack->sprite_count; i++) ok = pack->sprites[i].sheet < sharp_count;
    if (!ok) drop_sharp();
    return ok;
}

/* The first 2DS is the one model whose top screen has no wide mode. */
static bool can_be_wide(void) {
    u8 model = 0;
    if (R_FAILED(cfguInit())) return true;
    Result result = CFGU_GetSystemModel(&model);
    cfguExit();
    return R_FAILED(result) || model != 3;
}

static bool set_wide(bool on) {
    if (top) C3D_RenderTargetDelete(top);
    gfxSetWide(on);
    top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    return top != NULL;
}

bool gfx_set_high(const Pack *pack, const char *path, bool on) {
    if (on == gfxIsWide()) return true;
    if (!on) {
        set_wide(false);
        drop_sharp();
        return true;
    }
    if (!can_be_wide() || !load_sharp(pack, path)) return false;
    if (set_wide(true)) return true;
    set_wide(false);
    drop_sharp();
    return false;
}

void gfx_stop(void) {
    drop_sharp();
    if (words) C2D_TextBufDelete(words);
    if (has_sheet) C3D_TexDelete(&sheet);
    if (started) { C2D_Fini(); C3D_Fini(); }
    started = false;
}

void gfx_frame_begin(void) {
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TextBufClear(words);
}

static void target(C3D_RenderTarget *screen) {
    C2D_TargetClear(screen, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(screen);
}
/* In wide mode there are 800 thin dots across, but citro2d still counts them as
   400, so nothing else needs to change. */
void gfx_target_top(void) { target(top); on_top = true; }
void gfx_target_bottom(void) { target(bottom); on_top = false; }
void gfx_frame_end(void) { C3D_FrameEnd(0); }

void gfx_sprite(const Sprite *s, float x, float y, float grow_x, float grow_y, float angle, Color tint) {
    const float side = (float)sheet.width;
    bool fine = on_top && sharp_count > 0;
    int px = fine ? s->sharp_x : s->x, py = fine ? s->sharp_y : s->y, pw = fine ? s->sharp_w : s->w, ph = fine ? s->sharp_h : s->h;
    /* The 3DS counts texture height from the bottom up. */
    const Tex3DS_SubTexture part = {(u16)pw, (u16)ph, (float)px / side, 1 - (float)py / side,
                                    (float)(px + pw) / side, 1 - (float)(py + ph) / side};
    float w = s->w * grow_x, h = s->h * grow_y;
    C2D_DrawParams place = {{x, y, w, h}, {fabsf(w) / 2, fabsf(h) / 2}, 0.5f, angle};
    C2D_ImageTint color;
    C2D_PlainImageTint(&color, pack_color(tint), 1);
    C2D_DrawImage((C2D_Image){fine ? &sharp[s->sheet] : &sheet, &part}, &place, &color);
}

void gfx_rect(float x, float y, float w, float h, Color color) {
    C2D_DrawRectSolid(x, y, 0.5f, w, h, pack_color(color));
}

void gfx_shade(float x, float y, float w, float h, const uint8_t d[4]) {
    C2D_DrawRectangle(x, y, 0.5f, w, h, C2D_Color32(8, 6, 14, d[0]), C2D_Color32(8, 6, 14, d[1]),
                      C2D_Color32(8, 6, 14, d[2]), C2D_Color32(8, 6, 14, d[3]));
}

void gfx_oval(float x, float y, float w, float h, Color color) {
    C2D_DrawEllipseSolid(x, y, 0.5f, w, h, pack_color(color));
}

void gfx_text(float x, float y, float size, Align align, Color color, const char *text) {
    C2D_Text line;
    u32 flags = C2D_WithColor;
    if (align == CENTER) flags |= C2D_AlignCenter;
    if (align == RIGHT) flags |= C2D_AlignRight;
    C2D_TextParse(&line, words, text);
    C2D_TextOptimize(&line);
    C2D_DrawText(&line, flags, x, y, 0.5f, size, size, pack_color(color));
}
