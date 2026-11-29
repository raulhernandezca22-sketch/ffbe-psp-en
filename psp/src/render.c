#include "render.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <malloc.h>
#include <stdlib.h>
#include <stdint.h>
#include <pspdisplay.h>
#include <pspgu.h>
#include <pspkernel.h>

#define BUF_WIDTH 512
#define FRAME_BYTES (BUF_WIDTH * SCREEN_H * 4)

static unsigned int __attribute__((aligned(16))) g_list[256 * 1024];
static void *g_draw;   /* búfer de dibujo actual, relativo al inicio de la VRAM */
static uint32_t __attribute__((aligned(16))) g_font[128 * 128];   /* 256 caracteres de 8x8 en 16x16 */
extern unsigned char msx[];                                       /* fuente integrada de pspsdk */

static void build_font(void) {
    for (int c = 0; c < 256; c++)
        for (int row = 0; row < 8; row++)
            for (int col = 0; col < 8; col++) {
                int x = (c % 16) * 8 + col, y = (c / 16) * 8 + row;
                g_font[y * 128 + x] = (msx[c * 8 + row] & (0x80 >> col)) ? 0xffffffffu : 0;
            }
    sceKernelDcacheWritebackAll();
}

typedef struct { float u, v; uint32_t color; float x, y, z; } TexVertex;
typedef struct { uint32_t color; float x, y, z; } ColorVertex;

#define TEX_VTYPE (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)
#define COLOR_VTYPE (GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

void render_init(void) {
    build_font();
    void *fbp0 = (void *)0;
    void *fbp1 = (void *)FRAME_BYTES;

    sceGuInit();
    sceGuStart(GU_DIRECT, g_list);
    sceGuDrawBuffer(GU_PSM_8888, fbp0, BUF_WIDTH);
    sceGuDispBuffer(SCREEN_W, SCREEN_H, fbp1, BUF_WIDTH);
    sceGuOffset(2048 - SCREEN_W / 2, 2048 - SCREEN_H / 2);
    sceGuViewport(2048, 2048, SCREEN_W, SCREEN_H);
    sceGuScissor(0, 0, SCREEN_W, SCREEN_H);
    sceGuEnable(GU_SCISSOR_TEST);
    sceGuDisable(GU_DEPTH_TEST);
    sceGuDisable(GU_CULL_FACE);       /* los giros y espejos cambian el sentido de los triángulos */
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuShadeModel(GU_SMOOTH);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexOffset(0.0f, 0.0f);
    sceGuFinish();
    sceGuSync(0, 0);
    sceDisplayWaitVblankStart();
    sceGuDisplay(GU_TRUE);
    g_draw = fbp0;
}

void render_shutdown(void) { sceGuTerm(); }

void render_begin(uint32_t clear_abgr) {
    sceGuStart(GU_DIRECT, g_list);
    sceGuClearColor(clear_abgr);
    sceGuClear(GU_COLOR_BUFFER_BIT);
}

/* L + R + SELECT: memoria en uso y el mayor bloque libre (para diagnosticar cargas en la PSP real) */
int render_memdbg;
static void memdbg_draw(void) {
    struct mallinfo mi = mallinfo();
    size_t lo = 0, hi = 64u << 20;   /* el mayor bloque que se puede reservar, por bisección */
    while (hi - lo > 16384) {
        size_t mid = (lo + hi) / 2;
        void *p = malloc(mid);
        if (p) { free(p); lo = mid; } else hi = mid;
    }
    char t[96];
    snprintf(t, sizeof(t), "heap %d KB  used %d KB  max block %d KB", (int)(mi.arena / 1024), (int)(mi.uordblks / 1024),
             (int)(lo / 1024));
    render_rect(0, 0, 480, 12, 0xc0000000);
    render_text(2, 1, 0xff80ff80, t);
}

void render_end(void) {
    if (render_memdbg) memdbg_draw();
    sceGuFinish();
    sceGuSync(0, 0);
}

uint32_t *render_draw_buffer(void) {
    return (uint32_t *)(0x44000000u + (uintptr_t)g_draw);   /* VRAM sin caché */
}

void render_present(void) {
    sceDisplayWaitVblankStart();
    g_draw = sceGuSwapBuffers();
}

static void bind_page(const FbuPage *page, int linear) {
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, page->palette);
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);                  /* 1 = textura con swizzle */
    sceGuTexImage(0, page->w, page->h, page->w, page->pixels);
    sceGuTexFilter(linear ? GU_LINEAR : GU_NEAREST, linear ? GU_LINEAR : GU_NEAREST);
    sceGuTexFlush();
}

static void set_blend(int additive) {
    if (additive)
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffff);
    else
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
}

static void draw_pass(const FbuUnit *unit, const FbuFrame *frame, float x, float y, float zoom,
                      const RenderOptions *options, int flash) {
    const FbuGroup *group = &unit->groups[frame->group];
    int current_page = -1, current_blend = -1;

    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);

    for (uint32_t k = 0; k < group->part_count; k++) {
        uint32_t index = options->reversed ? group->part_count - 1 - k : k;
        const FbuPart *p = &unit->parts[group->first_part + index];
        if (p->opacity == 0) continue;
        if (p->page != current_page) {
            bind_page(&unit->pages[p->page], options->linear);
            current_page = p->page;
        }
        int blend = flash ? 1 : p->blend;   /* el destello se suma encima de todo */
        if (blend != current_blend) {
            set_blend(blend);
            current_blend = blend;
        }

        float hw = p->w * 0.5f, hh = p->h * 0.5f;
        float mx = options->mirror ? -1.0f : 1.0f;
        float cx = x + mx * (p->x + frame->ox + hw) * zoom;
        float cy = y + (p->y + frame->oy + hh) * zoom;
        float u0 = p->u, u1 = p->u + p->tw, v0 = p->v, v1 = p->v + p->th;
        if (p->flip & 1) { float t = u0; u0 = u1; u1 = t; }
        if (p->flip & 2) { float t = v0; v0 = v1; v1 = t; }

        float c = 1.0f, s = 0.0f;
        if (p->rotate) {
            float a = options->rot_sign * p->rotate * 3.14159265f / 180.0f;
            c = cosf(a);
            s = sinf(a);
        }
        const float lx[4] = {-hw, hw, hw, -hw};
        const float ly[4] = {-hh, -hh, hh, hh};
        const float tu[4] = {u0, u1, u1, u0};
        const float tv[4] = {v0, v0, v1, v1};
        uint32_t alpha = (uint32_t)p->opacity * 255u / 100u;
        if (flash) {
            if (p->blend) continue;          /* no iluminar los efectos, solo el cuerpo */
            alpha = alpha * (uint32_t)flash / 255u;
        }
        uint32_t color = (alpha << 24) | 0x00ffffffu;

        TexVertex corner[4];
        for (int i = 0; i < 4; i++) {
            corner[i].u = tu[i];
            corner[i].v = tv[i];
            corner[i].color = color;
            corner[i].x = cx + mx * (lx[i] * c - ly[i] * s) * zoom;
            corner[i].y = cy + (lx[i] * s + ly[i] * c) * zoom;
            corner[i].z = 0.0f;
        }
        TexVertex *v = (TexVertex *)sceGuGetMemory(6 * sizeof(TexVertex));
        v[0] = corner[0]; v[1] = corner[1]; v[2] = corner[2];
        v[3] = corner[0]; v[4] = corner[2]; v[5] = corner[3];
        sceGuDrawArray(GU_TRIANGLES, TEX_VTYPE, 6, 0, v);
    }
    set_blend(0);
}

void render_unit(const FbuUnit *unit, const FbuFrame *frame, float x, float y, float zoom,
                 const RenderOptions *options) {
    if (!unit->header || !frame) return;
    draw_pass(unit, frame, x, y, zoom, options, 0);
    if (options->flash > 0) draw_pass(unit, frame, x, y, zoom, options, options->flash > 255 ? 255 : options->flash);
}

/* recorte de lo que se dibuja después (sceGuScissor); render_clip_off vuelve a la pantalla entera */
void render_clip(int x, int y, int w, int h) {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    sceGuScissor(x, y, w, h);
}
void render_clip_off(void) { sceGuScissor(0, 0, SCREEN_W, SCREEN_H); }

void render_rect(float x, float y, float w, float h, uint32_t abgr) {
    sceGuDisable(GU_TEXTURE_2D);
    ColorVertex *v = (ColorVertex *)sceGuGetMemory(2 * sizeof(ColorVertex));
    v[0] = (ColorVertex){abgr, x, y, 0};
    v[1] = (ColorVertex){abgr, x + w, y + h, 0};
    sceGuDrawArray(GU_SPRITES, COLOR_VTYPE, 2, 0, v);
}

void render_background(const uint16_t *pixels) { render_background_shift(pixels, 0, 0); }

/* el fondo movido (dx, dy) px: se corre la textura y no la imagen, así no se ven bordes vacíos */
void render_background_shift(const uint16_t *pixels, float dx, float dy) {
    sceGuEnable(GU_TEXTURE_2D);
    sceGuDisable(GU_BLEND);
    sceGuTexMode(GU_PSM_5650, 0, 0, 0);
    sceGuTexImage(0, 512, 512, 512, pixels);
    sceGuTexFunc(GU_TFX_REPLACE, GU_TCC_RGB);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    for (int x = 0; x < SCREEN_W; x += 32) {   /* franjas de 32 px: más rápido para la caché de texturas */
        TexVertex *v = (TexVertex *)sceGuGetMemory(2 * sizeof(TexVertex));
        float u0 = x - dx, u1 = x + 32 - dx, v0 = -dy, v1 = SCREEN_H - dy;
        if (u0 < 0) u0 = 0;
        if (u1 > SCREEN_W) u1 = SCREEN_W;
        if (v0 < 0) v0 = 0;
        if (v1 > SCREEN_H) v1 = SCREEN_H;
        v[0] = (TexVertex){u0, v0, 0xffffffffu, (float)x, 0, 0};
        v[1] = (TexVertex){u1, v1, 0xffffffffu, (float)(x + 32), (float)SCREEN_H, 0};
        sceGuDrawArray(GU_SPRITES, TEX_VTYPE, 2, 0, v);
    }
    sceGuEnable(GU_BLEND);
}

/* Copia el cuadro que se está mostrando (512 × 272, 32 bits) a la VRAM libre detrás de los dos búferes, con una
 * transferencia de la GPU (así también funciona en PPSSPP, que no copia sus búferes a la VRAM emulada), para
 * usarlo de fondo (videos de invocación). Devuelve la dirección para texturizar. */
const uint32_t *render_snapshot(void) {
    void *shown = (void *)(0x04000000u + (g_draw ? 0u : (uintptr_t)FRAME_BYTES));
    void *copy = (void *)(0x04000000u + 2u * FRAME_BYTES);
    sceGuStart(GU_DIRECT, g_list);
    sceGuCopyImage(GU_PSM_8888, 0, 0, SCREEN_W, SCREEN_H, BUF_WIDTH, shown, 0, 0, BUF_WIDTH, copy);
    sceGuTexSync();
    sceGuFinish();
    sceGuSync(0, 0);
    return (const uint32_t *)copy;
}

/* Imagen de 32 bits (512 de ancho de búfer) puesta en un cuadrilátero cualquiera: las esquinas xy[0..3] de la
 * pantalla reciben los texeles uv[0..3] (arriba-izq., arriba-der., abajo-der., abajo-izq. del cuadrilátero).
 * Se dibuja en franjas para la caché de texturas. use_alpha 0: se ignora el alfa de la imagen. */
void render_image(const uint32_t *pixels, const float xy[4][2], const float uv[4][2], uint32_t abgr, int use_alpha) {
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 512, 512, 512, pixels);
    sceGuTexFunc(GU_TFX_MODULATE, use_alpha ? GU_TCC_RGBA : GU_TCC_RGB);
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexFlush();
    const int strips = 16;
    for (int k = 0; k < strips; k++) {
        float s0 = (float)k / strips, s1 = (float)(k + 1) / strips;
        TexVertex *v = (TexVertex *)sceGuGetMemory(4 * sizeof(TexVertex));
        const float ss[4] = {s0, s0, s1, s1}, tt[4] = {0, 1, 0, 1};
        for (int i = 0; i < 4; i++) {
            float s = ss[i], t = tt[i];
            float w0 = (1 - s) * (1 - t), w1 = s * (1 - t), w2 = s * t, w3 = (1 - s) * t;
            v[i].u = w0 * uv[0][0] + w1 * uv[1][0] + w2 * uv[2][0] + w3 * uv[3][0];
            v[i].v = w0 * uv[0][1] + w1 * uv[1][1] + w2 * uv[2][1] + w3 * uv[3][1];
            v[i].x = w0 * xy[0][0] + w1 * xy[1][0] + w2 * xy[2][0] + w3 * xy[3][0];
            v[i].y = w0 * xy[0][1] + w1 * xy[1][1] + w2 * xy[2][1] + w3 * xy[3][1];
            v[i].z = 0;
            v[i].color = abgr;
        }
        sceGuDrawArray(GU_TRIANGLE_STRIP, TEX_VTYPE, 4, 0, v);
    }
}

void render_cross(float x, float y, int size, uint32_t abgr) {
    sceGuDisable(GU_TEXTURE_2D);
    ColorVertex *v = (ColorVertex *)sceGuGetMemory(4 * sizeof(ColorVertex));
    v[0] = (ColorVertex){abgr, x - size, y, 0};
    v[1] = (ColorVertex){abgr, x + size, y, 0};
    v[2] = (ColorVertex){abgr, x, y - size, 0};
    v[3] = (ColorVertex){abgr, x, y + size, 0};
    sceGuDrawArray(GU_LINES, COLOR_VTYPE, 4, 0, v);
}

/* Fuente de los textos (ui/font.uif de tools/build_uifont.py: M PLUS Rounded 1c Bold a 10 px con sombra, la que
 * más se parece a la FOT-SkipStd-E del juego y se lee en la PSP; o la del juego con borde): letras de 16 × 16;
 * avance proporcional, salvo tras dos o más espacios seguidos, que llevan a la columna de 8 px que tendría la
 * fuente de 8 × 8 (así las columnas hechas con printf "%-20s" siguen alineadas). El texto va en UTF-8; lo que
 * no es Latin-1 sale como '?'. */
static uint32_t *g_uif;              /* 256 × 256 RGBA */
static uint8_t g_uif_adv[256], g_uif_sub;

int render_load_font(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t h[8];
    int ok = fread(h, 1, 8, f) == 8 && h[0] == 'U' && h[1] == 'I' && h[2] == 'F' && h[3] == '1' && h[4] == 16 &&
             fread(g_uif_adv, 1, 256, f) == 256;
    if (ok) {
        if (!g_uif) g_uif = (uint32_t *)memalign(16, 256 * 256 * 4);
        ok = g_uif && fread(g_uif, 4, 256 * 256, f) == 256 * 256;
        g_uif_sub = h[6];
    }
    fclose(f);
    if (!ok) { free(g_uif); g_uif = NULL; }
    else sceKernelDcacheWritebackRange(g_uif, 256 * 256 * 4);
    return ok;
}

/* siguiente letra Latin-1 del texto UTF-8 */
static int next_code(const unsigned char **p) {
    unsigned c = *(*p)++;
    if (c < 0x80) return (int)c;
    if ((c & 0xe0) == 0xc0 && (**p & 0xc0) == 0x80) { unsigned d = *(*p)++; c = ((c & 0x1f) << 6) | (d & 0x3f); return c < 256 ? (int)c : '?'; }
    while ((**p & 0xc0) == 0x80) (*p)++;
    return c >= 0xa0 && c < 0xc0 ? (int)c : '?';   /* byte suelto de Latin-1 o secuencia larga */
}

int render_text_width(const char *text) {
    if (!g_uif) { int n = 0; for (const char *p = text; *p && *p != '\n'; p++) n++; return n * 8; }
    int w = 0, col = 0, spaces = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p && *p != '\n';) {
        int c = next_code(&p);
        col++;
        if (c == ' ') spaces++;
        else { if (spaces >= 2 && w < (col - 1) * 8) w = (col - 1) * 8; spaces = 0; }
        w += g_uif_adv[c & 255];
    }
    return w;
}

static float g_text_k = 1.0f;   /* escala de render_text_scaled */

static void render_text_uif(int x, int y, uint32_t abgr, const char *text) {
    int count = 0;
    for (const char *p = text; *p; p++) if (*p != '\n') count++;
    if (!count) return;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 256, 256, 256, g_uif);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    if (g_text_k != 1.0f) sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    else sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    TexVertex *v = (TexVertex *)sceGuGetMemory(count * 2 * sizeof(TexVertex));
    int n = 0, cx = x, cy = y, col = 0, spaces = 0;
    float k = g_text_k, fx = (float)x;
    for (const unsigned char *p = (const unsigned char *)text; *p;) {
        if (*p == '\n') { p++; cx = x; cy += 10; col = 0; spaces = 0; continue; }
        int c = next_code(&p) & 255;
        col++;
        if (c == ' ') { spaces++; cx += g_uif_adv[32]; fx += g_uif_adv[32] * k; continue; }
        if (spaces >= 2 && cx < x + (col - 1) * 8) cx = x + (col - 1) * 8;   /* columna de printf */
        spaces = 0;
        float u = (c % 16) * 16.0f, t = (c / 16) * 16.0f;
        if (k != 1.0f) {   /* escalado: solo una línea, sin columnas */
            float sy = (float)y - g_uif_sub * k;
            v[n++] = (TexVertex){u, t, abgr, fx - k, sy, 0};
            v[n++] = (TexVertex){u + 16, t + 16, abgr, fx - k + 16 * k, sy + 16 * k, 0};
            fx += g_uif_adv[c] * k;
            continue;
        }
        float sx = (float)(cx - 1), sy = (float)(cy - g_uif_sub);
        v[n++] = (TexVertex){u, t, abgr, sx, sy, 0};
        v[n++] = (TexVertex){u + 16, t + 16, abgr, sx + 16, sy + 16, 0};
        cx += g_uif_adv[c];
    }
    if (n) sceGuDrawArray(GU_SPRITES, TEX_VTYPE, n, 0, v);
}

void render_text(int x, int y, uint32_t abgr, const char *text) {
    if (g_uif) { render_text_uif(x, y, abgr, text); return; }
    int count = 0;
    for (const char *p = text; *p; p++) if (*p != '\n') count++;
    if (!count) return;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexMode(GU_PSM_8888, 0, 0, 0);
    sceGuTexImage(0, 128, 128, 128, g_font);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    for (int pass = 0; pass < 2; pass++) {          /* sombra negra y luego el texto */
        TexVertex *v = (TexVertex *)sceGuGetMemory(count * 2 * sizeof(TexVertex));
        int n = 0, cx = x, cy = y;
        uint32_t color = pass == 0 ? 0xc0000000u : abgr;
        int off = pass == 0 ? 1 : 0;
        for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
            if (*p == '\n') { cx = x; cy += 9; continue; }
            float u = (*p % 16) * 8.0f, t = (*p / 16) * 8.0f;
            v[n++] = (TexVertex){u, t, color, (float)(cx + off), (float)(cy + off), 0};
            v[n++] = (TexVertex){u + 8, t + 8, color, (float)(cx + off + 8), (float)(cy + off + 8), 0};
            cx += 8;
        }
        sceGuDrawArray(GU_SPRITES, TEX_VTYPE, n, 0, v);
    }
}

void render_text_scaled(int x, int y, uint32_t abgr, const char *text, float k) {
    if (!g_uif) { render_text(x, y, abgr, text); return; }
    g_text_k = k;
    render_text_uif(x, y, abgr, text);
    g_text_k = 1.0f;
}

void render_textf(int x, int y, uint32_t abgr, const char *format, ...) {
    char buffer[256];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    render_text(x, y, abgr, buffer);
}
