#include "gfx.h"
#include "../util/log.h"

#include <intraFont.h>
#include <math.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BUF_WIDTH  512
#define FRAME_SIZE (BUF_WIDTH * GFX_HEIGHT * 4)

static unsigned int __attribute__((aligned(16))) g_list[256 * 1024 / 4];
static intraFont *g_fonts[FONT_COUNT];
static int g_ready = 0;
static unsigned int g_front = FRAME_SIZE; /* VRAM offset of the buffer on screen */

typedef struct {
    unsigned int color;
    float x, y, z;
} Vertex;

#define VERTEX_FORMAT (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static const char *const k_font_files[FONT_COUNT][2] = {
    { "flash0:/font/ltn0.pgf", "flash0:/font/ltn8.pgf" },   /* sans regular */
    { "flash0:/font/ltn4.pgf", "flash0:/font/ltn12.pgf" },  /* sans bold */
};

int gfx_init(void)
{
    sceGuInit();
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, (void *)0, BUF_WIDTH);
    sceGuDispBuffer(GFX_WIDTH, GFX_HEIGHT, (void *)FRAME_SIZE, BUF_WIDTH);
    sceGuOffset(2048 - GFX_WIDTH / 2, 2048 - GFX_HEIGHT / 2);
    sceGuViewport(2048, 2048, GFX_WIDTH, GFX_HEIGHT);
    sceGuDepthRange(65535, 0);
    sceGuScissor(0, 0, GFX_WIDTH, GFX_HEIGHT);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);
    sceGuShadeModel(GU_SMOOTH);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);

    intraFontInit();
    int ret = 0;
    for (int f = 0; f < FONT_COUNT; f++) {
        for (int k = 0; k < 2 && !g_fonts[f]; k++) {
            g_fonts[f] = intraFontLoad(k_font_files[f][k], INTRAFONT_CACHE_ASCII);
            if (!g_fonts[f]) {
                SceUID fd = sceIoOpen(k_font_files[f][k], PSP_O_RDONLY, 0);
                log_printf("intraFontLoad(%s) failed, sceIoOpen 0x%08X", k_font_files[f][k], fd);
                if (fd >= 0)
                    sceIoClose(fd);
            }
        }
        log_printf("font %d: %s", f, g_fonts[f] ? "loaded" : "MISSING");
        if (!g_fonts[f])
            ret = -1;
    }
    /* A missing bold font falls back to the regular one. */
    if (!g_fonts[FONT_BOLD] && g_fonts[FONT_REGULAR]) {
        g_fonts[FONT_BOLD] = g_fonts[FONT_REGULAR];
        ret = 0;
    }
    g_ready = ret == 0;
    return ret;
}

void gfx_shutdown(void)
{
    if (g_fonts[FONT_BOLD] && g_fonts[FONT_BOLD] != g_fonts[FONT_REGULAR])
        intraFontUnload(g_fonts[FONT_BOLD]);
    if (g_fonts[FONT_REGULAR])
        intraFontUnload(g_fonts[FONT_REGULAR]);
    memset(g_fonts, 0, sizeof(g_fonts));
    intraFontShutdown();
    sceGuTerm();
    g_ready = 0;
}

void gfx_begin(unsigned int color)
{
    sceGuStart(GU_DIRECT, g_list);
    sceGuClearColor(color);
    sceGuClear(GU_COLOR_BUFFER_BIT);
}

void gfx_finish(void)
{
    sceGuFinish();
    sceGuSync(GU_SYNC_FINISH, GU_SYNC_WHAT_DONE);
}

void gfx_present(void)
{
    sceDisplayWaitVblankStart();
    sceGuSwapBuffers();
    g_front = g_front ? 0 : FRAME_SIZE;
}

static void put_le(unsigned char *p, unsigned int v, int bytes)
{
    for (int i = 0; i < bytes; i++)
        p[i] = (unsigned char)(v >> (8 * i));
}

int gfx_screenshot(const char *path)
{
    static unsigned char row[GFX_WIDTH * 3];
    unsigned char hdr[54];
    int size = GFX_WIDTH * GFX_HEIGHT * 3;

    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    put_le(hdr + 2, 54 + size, 4);
    put_le(hdr + 10, 54, 4);
    put_le(hdr + 14, 40, 4);
    put_le(hdr + 18, GFX_WIDTH, 4);
    put_le(hdr + 22, GFX_HEIGHT, 4);
    put_le(hdr + 26, 1, 2);
    put_le(hdr + 28, 24, 2);
    put_le(hdr + 34, size, 4);

    SceUID fd = sceIoOpen(path, PSP_O_WRONLY | PSP_O_CREAT | PSP_O_TRUNC, 0777);
    if (fd < 0)
        return fd;
    sceIoWrite(fd, hdr, sizeof(hdr));
    /* Uncached VRAM view; BMP rows go bottom-up, pixels as B, G, R. */
    const volatile unsigned int *vram = (const volatile unsigned int *)(0x44000000 + g_front);
    for (int y = GFX_HEIGHT - 1; y >= 0; y--) {
        for (int x = 0; x < GFX_WIDTH; x++) {
            unsigned int c = vram[y * BUF_WIDTH + x];
            row[x * 3 + 0] = (unsigned char)(c >> 16);
            row[x * 3 + 1] = (unsigned char)(c >> 8);
            row[x * 3 + 2] = (unsigned char)c;
        }
        sceIoWrite(fd, row, sizeof(row));
    }
    sceIoClose(fd);
    return 0;
}

void gfx_end(void)
{
    gfx_finish();
    gfx_present();
}

void gfx_rect(int x, int y, int w, int h, unsigned int color)
{
    if (w <= 0 || h <= 0)
        return;
    Vertex *v = sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = color; v[0].x = (float)x;       v[0].y = (float)y;       v[0].z = 0;
    v[1].color = color; v[1].x = (float)(x + w); v[1].y = (float)(y + h); v[1].z = 0;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, VERTEX_FORMAT, 2, 0, v);
}

void gfx_line(float x0, float y0, float x1, float y1, unsigned int color)
{
    Vertex *v = sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = color; v[0].x = x0; v[0].y = y0; v[0].z = 0;
    v[1].color = color; v[1].x = x1; v[1].y = y1; v[1].z = 0;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_LINES, VERTEX_FORMAT, 2, 0, v);
}

/* A 2 px thick line: two 1 px lines side by side. */
static void thick_line(float x0, float y0, float x1, float y1, unsigned int color)
{
    gfx_line(x0, y0, x1, y1, color);
    if (fabsf(x1 - x0) > fabsf(y1 - y0))
        gfx_line(x0, y0 + 1, x1, y1 + 1, color);
    else
        gfx_line(x0 + 1, y0, x1 + 1, y1, color);
}

static intraFont *style(GfxFont font, float size, unsigned int color, int align)
{
    intraFont *f = g_fonts[font];
    if (!f)
        return NULL;
    unsigned int opt = align == ALIGN_RIGHT ? INTRAFONT_ALIGN_RIGHT
                     : align == ALIGN_CENTER ? INTRAFONT_ALIGN_CENTER : INTRAFONT_ALIGN_LEFT;
    intraFontSetStyle(f, size, color, 0, 0.0f, opt);
    return f;
}

float gfx_text(GfxFont font, float x, float y, float size, unsigned int color,
               int align, const char *text)
{
    intraFont *f = style(font, size, color, align);
    if (!f || !text)
        return x;
    sceGuEnable(GU_TEXTURE_2D);
    float end = intraFontPrint(f, x, y, text);
    /* intraFont turns the depth test back on after drawing; we have no depth buffer. */
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_TEXTURE_2D);
    return end;
}

float gfx_textf(GfxFont font, float x, float y, float size, unsigned int color,
                int align, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return gfx_text(font, x, y, size, color, align, buf);
}

float gfx_text_width(GfxFont font, float size, const char *text)
{
    intraFont *f = style(font, size, 0xFFFFFFFF, ALIGN_LEFT);
    return f && text ? intraFontMeasureText(f, text) : 0.0f;
}

void gfx_text_fit(GfxFont font, float x, float y, float size, unsigned int color,
                  float max_w, const char *text)
{
    if (gfx_text_width(font, size, text) <= max_w) {
        gfx_text(font, x, y, size, color, ALIGN_LEFT, text);
        return;
    }
    char buf[128];
    int len = (int)strlen(text);
    if (len > (int)sizeof(buf) - 4)
        len = (int)sizeof(buf) - 4;
    while (len > 0) {
        snprintf(buf, sizeof(buf), "%.*s...", len, text);
        if (gfx_text_width(font, size, buf) <= max_w)
            break;
        len--;
    }
    gfx_text(font, x, y, size, color, ALIGN_LEFT, len > 0 ? buf : "...");
}

/* Classic PlayStation symbol colors. */
#define ICON_BG        0xFF3A3430
#define COLOR_CROSS    0xFFE8B27E
#define COLOR_CIRCLE   0xFF6B6BFF
#define COLOR_TRIANGLE 0xFFA6D73F
#define COLOR_SQUARE   0xFFCB8AE5
#define COLOR_ICONTEXT 0xFFE0E0E0

/* Small rounded-looking pill with a label (SELECT, START, L/R). */
static int pill(const char *label, int x, int y, int h)
{
    float tw = gfx_text_width(FONT_BOLD, 0.45f, label);
    int w = (int)tw + 8;
    gfx_rect(x + 1, y, w - 2, h, ICON_BG);
    gfx_rect(x, y + 1, w, h - 2, ICON_BG);
    gfx_text(FONT_BOLD, x + w / 2.0f, y + h * 0.72f, 0.45f, COLOR_ICONTEXT, ALIGN_CENTER, label);
    return w;
}

int gfx_icon(GfxIcon icon, int x, int y, int h)
{
    float cx = x + h / 2.0f, cy = y + h / 2.0f, r = h * 0.32f;

    switch (icon) {
    case ICON_SELECT: return pill("SELECT", x, y + 1, h - 2);
    case ICON_START:  return pill("START", x, y + 1, h - 2);
    case ICON_LR:     return pill("L/R", x, y + 1, h - 2);
    default:          break;
    }

    /* Round-ish dark button behind the symbol. */
    int d = h - 2;
    gfx_rect(x + 3, y + 1, d - 4, d, ICON_BG);
    gfx_rect(x + 1, y + 3, d, d - 4, ICON_BG);
    gfx_rect(x + 2, y + 2, d - 2, d - 2, ICON_BG);
    cx -= 0.5f;
    cy -= 0.5f;

    switch (icon) {
    case ICON_CROSS:
        thick_line(cx - r, cy - r, cx + r, cy + r, COLOR_CROSS);
        thick_line(cx - r, cy + r, cx + r, cy - r, COLOR_CROSS);
        break;
    case ICON_CIRCLE:
        for (int i = 0; i < 16; i++) {
            float a0 = i * 6.2831853f / 16, a1 = (i + 1) * 6.2831853f / 16;
            thick_line(cx + r * cosf(a0), cy + r * sinf(a0),
                       cx + r * cosf(a1), cy + r * sinf(a1), COLOR_CIRCLE);
        }
        break;
    case ICON_TRIANGLE: {
        float top = cy - r, bottom = cy + r * 0.75f;
        thick_line(cx, top, cx - r, bottom, COLOR_TRIANGLE);
        thick_line(cx - r, bottom, cx + r, bottom, COLOR_TRIANGLE);
        thick_line(cx + r, bottom, cx, top, COLOR_TRIANGLE);
        break;
    }
    case ICON_SQUARE: {
        float s = r * 0.85f;
        thick_line(cx - s, cy - s, cx + s, cy - s, COLOR_SQUARE);
        thick_line(cx + s, cy - s, cx + s, cy + s, COLOR_SQUARE);
        thick_line(cx + s, cy + s, cx - s, cy + s, COLOR_SQUARE);
        thick_line(cx - s, cy + s, cx - s, cy - s, COLOR_SQUARE);
        break;
    }
    case ICON_DPAD: {
        int arm = (int)(r * 2.2f), t = h / 5;
        gfx_rect((int)cx - t / 2, (int)cy - arm / 2, t, arm, COLOR_ICONTEXT);
        gfx_rect((int)cx - arm / 2, (int)cy - t / 2, arm, t, COLOR_ICONTEXT);
        break;
    }
    default:
        break;
    }
    return h;
}
