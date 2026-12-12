#include "gfx.h"
#include "../util/log.h"

#include <intraFont.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define BUF_WIDTH  512
#define FRAME_SIZE (BUF_WIDTH * GFX_HEIGHT * 4)

static unsigned int __attribute__((aligned(16))) g_list[256 * 1024 / 4];
static unsigned int __attribute__((aligned(16))) g_atlas[ATLAS_SIZE * ATLAS_SIZE];
static intraFont *g_fonts[FONT_COUNT];
static unsigned int g_front = FRAME_SIZE; /* VRAM offset of the buffer on screen */
static int g_atlas_bound = 0;             /* atlas is the current texture */

typedef struct {
    unsigned int color;
    float x, y, z;
} Vertex;

typedef struct {
    float u, v;
    unsigned int color;
    float x, y, z;
} TexVertex;

#define VERTEX_FORMAT     (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define TEX_VERTEX_FORMAT (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static const char *const k_font_files[FONT_COUNT][2] = {
    { "flash0:/font/ltn0.pgf", "flash0:/font/ltn8.pgf" },   /* sans regular */
    { "flash0:/font/ltn4.pgf", "flash0:/font/ltn12.pgf" },  /* sans bold */
};

static void load_atlas(void)
{
    /* White pixels; the alpha mask decides the shape, vertex colors tint it. */
    for (int i = 0; i < ATLAS_SIZE * ATLAS_SIZE; i++)
        g_atlas[i] = ((unsigned int)k_atlas_alpha[i] << 24) | 0x00FFFFFF;
    sceKernelDcacheWritebackAll();
}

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

    load_atlas();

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
}

void gfx_begin(unsigned int color)
{
    sceGuStart(GU_DIRECT, g_list);
    sceGuClearColor(color);
    sceGuClear(GU_COLOR_BUFFER_BIT);
    g_atlas_bound = 0;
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

void gfx_end(void)
{
    gfx_finish();
    gfx_present();
}

/* ---- flat shapes ------------------------------------------------------- */

void gfx_rect(float x, float y, float w, float h, unsigned int color)
{
    if (w <= 0 || h <= 0)
        return;
    Vertex *v = sceGuGetMemory(2 * sizeof(Vertex));
    v[0].color = color; v[0].x = x;     v[0].y = y;     v[0].z = 0;
    v[1].color = color; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_SPRITES, VERTEX_FORMAT, 2, 0, v);
}

void gfx_gradient(float x, float y, float w, float h, unsigned int top, unsigned int bottom)
{
    Vertex *v = sceGuGetMemory(4 * sizeof(Vertex));
    v[0].color = top;    v[0].x = x;     v[0].y = y;     v[0].z = 0;
    v[1].color = top;    v[1].x = x + w; v[1].y = y;     v[1].z = 0;
    v[2].color = bottom; v[2].x = x;     v[2].y = y + h; v[2].z = 0;
    v[3].color = bottom; v[3].x = x + w; v[3].y = y + h; v[3].z = 0;
    sceGuDisable(GU_TEXTURE_2D);
    sceGuDrawArray(GU_TRIANGLE_STRIP, VERTEX_FORMAT, 4, 0, v);
}

/* ---- atlas shapes ------------------------------------------------------ */

static void bind_atlas(void)
{
    sceGuEnable(GU_TEXTURE_2D);
    if (g_atlas_bound)
        return;
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, ATLAS_SIZE, ATLAS_SIZE, ATLAS_SIZE, g_atlas);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    g_atlas_bound = 1;
}

/* Textured sprite from atlas pixels (u0,v0)-(u1,v1). */
static void tex_quad(float u0, float v0, float u1, float v1,
                     float x, float y, float w, float h, unsigned int color)
{
    if (w <= 0 || h <= 0)
        return;
    bind_atlas();
    TexVertex *v = sceGuGetMemory(2 * sizeof(TexVertex));
    v[0].u = u0; v[0].v = v0; v[0].color = color; v[0].x = x;     v[0].y = y;     v[0].z = 0;
    v[1].u = u1; v[1].v = v1; v[1].color = color; v[1].x = x + w; v[1].y = y + h; v[1].z = 0;
    sceGuDrawArray(GU_SPRITES, TEX_VERTEX_FORMAT, 2, 0, v);
}

void gfx_sprite(AtlasRegion region, float x, float y, float w, float h, unsigned int color)
{
    const unsigned char *r = k_atlas_regions[region];
    /* Half-texel inset: linear filtering must not bleed in the neighbour region. */
    tex_quad(r[0] + 0.5f, r[1] + 0.5f, r[0] + r[2] - 0.5f, r[1] + r[3] - 0.5f, x, y, w, h, color);
}

void gfx_circle(float cx, float cy, float r, unsigned int color)
{
    gfx_sprite(SHAPE_CIRCLE, cx - r, cy - r, r * 2, r * 2, color);
}

void gfx_ring(float cx, float cy, float r, unsigned int color)
{
    gfx_sprite(SHAPE_RING, cx - r, cy - r, r * 2, r * 2, color);
}

void gfx_glow(float cx, float cy, float r, unsigned int color)
{
    gfx_sprite(SHAPE_GLOW, cx - r, cy - r, r * 2, r * 2, color);
}

void gfx_rrect(float x, float y, float w, float h, float r, unsigned int color)
{
    if (r * 2 > w)
        r = w / 2;
    if (r * 2 > h)
        r = h / 2;
    if (r < 1) {
        gfx_rect(x, y, w, h, color);
        return;
    }
    /* Centre band and side bands, then the four quarter circles. */
    gfx_rect(x + r, y, w - 2 * r, h, color);
    gfx_rect(x, y + r, r, h - 2 * r, color);
    gfx_rect(x + w - r, y + r, r, h - 2 * r, color);
    const unsigned char *c = k_atlas_regions[SHAPE_CIRCLE];
    float u0 = c[0], v0 = c[1], um = c[0] + c[2] / 2.0f, vm = c[1] + c[3] / 2.0f;
    float u1 = c[0] + c[2], v1 = c[1] + c[3];
    tex_quad(u0, v0, um, vm, x, y, r, r, color);
    tex_quad(um, v0, u1, vm, x + w - r, y, r, r, color);
    tex_quad(u0, vm, um, v1, x, y + h - r, r, r, color);
    tex_quad(um, vm, u1, v1, x + w - r, y + h - r, r, r, color);
}

void gfx_icon(AtlasRegion icon, float cx, float cy, float size, unsigned int color)
{
    gfx_sprite(icon, cx - size / 2, cy - size / 2, size, size, color);
}

void gfx_logo(float cx, float cy, float size, unsigned int badge)
{
    float x = cx - size / 2, y = cy - size / 2, r = size * 0.28f;
    gfx_rrect(x, y + size * 0.05f, size, size, r, 0x50000000);
    gfx_rrect(x, y, size, size, r, badge);
    gfx_icon(ICON_LOGO, cx, cy, size * 0.8f, 0xFFFFFFFF);
}

/* ---- text -------------------------------------------------------------- */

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
    g_atlas_bound = 0; /* it also replaced the texture */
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
                  int align, float max_w, const char *text)
{
    /* Shrink by up to 18 % first, then cut with an ellipsis. */
    float min_size = size * 0.82f;
    while (size > min_size && gfx_text_width(font, size, text) > max_w)
        size -= 0.01f;
    if (gfx_text_width(font, size, text) <= max_w) {
        gfx_text(font, x, y, size, color, align, text);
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
    gfx_text(font, x, y, size, color, align, len > 0 ? buf : "...");
}

/* ---- screenshots ------------------------------------------------------- */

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
