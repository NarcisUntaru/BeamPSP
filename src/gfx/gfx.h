#ifndef BEAMPSP_GFX_GFX_H
#define BEAMPSP_GFX_GFX_H

/*
 * Minimal 2D renderer on the PSP GPU: double-buffered 480x272 32-bit
 * screen, filled rectangles, lines, PSP button icons and text drawn with
 * the firmware fonts through intraFont. Colors are 0xAABBGGRR.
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

typedef enum {
    ICON_CROSS,
    ICON_CIRCLE,
    ICON_TRIANGLE,
    ICON_SQUARE,
    ICON_DPAD,
    ICON_SELECT,
    ICON_START,
    ICON_LR
} GfxIcon;

#define ALIGN_LEFT   0
#define ALIGN_CENTER 1
#define ALIGN_RIGHT  2

/* Set up the GPU and load the fonts. Returns 0, or < 0 if a font is missing. */
int gfx_init(void);
void gfx_shutdown(void);

/* Start a frame cleared to `color`. */
void gfx_begin(unsigned int color);
/* Finish the frame: wait for the GPU, then show it at the next vblank. */
void gfx_end(void);
/* The two halves of gfx_end, for system dialogs that draw in between. */
void gfx_finish(void);
void gfx_present(void);

void gfx_rect(int x, int y, int w, int h, unsigned int color);
void gfx_line(float x0, float y0, float x1, float y1, unsigned int color);

/* Text with its baseline at y. Returns the x after the text. */
float gfx_text(GfxFont font, float x, float y, float size, unsigned int color,
               int align, const char *text);
float gfx_textf(GfxFont font, float x, float y, float size, unsigned int color,
                int align, const char *fmt, ...) __attribute__((format(printf, 7, 8)));
float gfx_text_width(GfxFont font, float size, const char *text);
/* Left-aligned text cut with "..." to fit in max_w pixels. */
void gfx_text_fit(GfxFont font, float x, float y, float size, unsigned int color,
                  float max_w, const char *text);

/* Save the frame currently on screen as a 24-bit BMP. Returns 0 or < 0. */
int gfx_screenshot(const char *path);

/* A PSP button icon centred in a box of h x h pixels at (x, y). Returns its width. */
int gfx_icon(GfxIcon icon, int x, int y, int h);

#endif
