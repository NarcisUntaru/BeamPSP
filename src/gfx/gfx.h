#ifndef BEAMPSP_GFX_GFX_H
#define BEAMPSP_GFX_GFX_H

#include "atlas_data.h"

/*
 * Minimal 2D renderer on the PSP GPU: double-buffered 480x272 32-bit
 * screen, flat and gradient rectangles, anti-aliased shapes and icons from
 * a texture atlas (tools/make_atlas.py), and text drawn with the firmware
 * fonts through intraFont. Colors are 0xAABBGGRR.
 *
 * Every frame: gfx_begin(), draw, gfx_end().
 */
#define GFX_WIDTH  480
#define GFX_HEIGHT 272

typedef enum {
    FONT_REGULAR,
    FONT_BOLD,
    FONT_COUNT
} GfxFont;

#define ALIGN_LEFT   0
#define ALIGN_CENTER 1
#define ALIGN_RIGHT  2

/* Set up the GPU, fonts and atlas. Returns 0, or < 0 if a font is missing. */
int gfx_init(void);
void gfx_shutdown(void);

/* Start a frame cleared to `color`. */
void gfx_begin(unsigned int color);
/* Finish the frame: wait for the GPU, then show it at the next vblank. */
void gfx_end(void);
/* The two halves of gfx_end, for system dialogs that draw in between. */
void gfx_finish(void);
void gfx_present(void);

/* Flat shapes. */
void gfx_rect(float x, float y, float w, float h, unsigned int color);
void gfx_gradient(float x, float y, float w, float h, unsigned int top, unsigned int bottom);

/* Anti-aliased shapes from the atlas. */
void gfx_sprite(AtlasRegion region, float x, float y, float w, float h, unsigned int color);
void gfx_circle(float cx, float cy, float r, unsigned int color);
void gfx_ring(float cx, float cy, float r, unsigned int color);
void gfx_glow(float cx, float cy, float r, unsigned int color);
void gfx_rrect(float x, float y, float w, float h, float r, unsigned int color);
/* An atlas icon (ICON_*) centred at (cx, cy), `size` pixels wide. */
void gfx_icon(AtlasRegion icon, float cx, float cy, float size, unsigned int color);
/* App logo: a `badge` coloured rounded square, `size` pixels, with the white mark. */
void gfx_logo(float cx, float cy, float size, unsigned int badge);

/* Text with its baseline at y. Returns the x after the text. */
float gfx_text(GfxFont font, float x, float y, float size, unsigned int color,
               int align, const char *text);
float gfx_textf(GfxFont font, float x, float y, float size, unsigned int color,
                int align, const char *fmt, ...) __attribute__((format(printf, 7, 8)));
float gfx_text_width(GfxFont font, float size, const char *text);
/* Text cut with "..." to fit in max_w pixels. */
void gfx_text_fit(GfxFont font, float x, float y, float size, unsigned int color,
                  int align, float max_w, const char *text);

/* Same color with a new alpha (0-255). */
static inline unsigned int gfx_alpha(unsigned int color, unsigned int alpha)
{
    return (color & 0x00FFFFFF) | (alpha << 24);
}

/* Save the frame currently on screen as a 24-bit BMP. Returns 0 or < 0. */
int gfx_screenshot(const char *path);

#endif
