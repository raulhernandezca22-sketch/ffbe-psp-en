/* Tutoriales con imágenes: ver tutorials.h. */
#include "tutorials.h"

#include <pspctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fieldmap.h"
#include "render.h"
#include "se.h"

#define PAGE_W 320
#define PAGE_H 378   /* 755 a la mitad */
#define PAGE_X ((SCREEN_W - PAGE_W) / 2)

static char g_base[256];
static Tutorial *g_tut;
static int g_n;
static FieldMap g_fm;
static const Tutorial *g_open;
static int g_page, g_scroll, g_fail;

int tut_load(const char *base) {
    snprintf(g_base, sizeof(g_base), "%s", base);
    char path[320];
    snprintf(path, sizeof(path), "%stutorials.dat", base);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t n = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "FTU1", 4) || fread(&n, 4, 1, f) != 1 || n > 4096) { fclose(f); return 0; }
    g_tut = (Tutorial *)malloc(n * sizeof(Tutorial));
    if (g_tut && fread(g_tut, sizeof(Tutorial), n, f) == n) g_n = (int)n;
    fclose(f);
    for (int i = 0; i < g_n; i++) g_tut[i].name[sizeof(g_tut[i].name) - 1] = 0;
    return g_n;
}

int tut_count(void) { return g_n; }
const Tutorial *tut_at(int i) { return i >= 0 && i < g_n ? &g_tut[i] : NULL; }

int tut_unlocked(const Tutorial *t, int (*sw)(uint32_t id)) { return !t->need || sw(t->need); }

int tut_trigger(int use, int (*sw)(uint32_t id), void (*set)(uint32_t id)) {
    if (g_open || g_fail) return 0;
    const Tutorial *best = NULL;
    for (int i = 0; i < g_n; i++) {
        const Tutorial *t = &g_tut[i];
        if (t->use != use || !t->sw || sw(t->sw) || !tut_unlocked(t, sw)) continue;
        if (!best || t->priority < best->priority) best = t;
    }
    if (!best) return 0;
    set(best->sw);   /* una vez: aunque falte la imagen, no vuelve a intentarlo */
    return tut_open(best);
}

int tut_trigger_switch(uint32_t sw_id, int (*sw)(uint32_t id), void (*set)(uint32_t id)) {
    if (g_open || !sw_id) return 0;
    for (int i = 0; i < g_n; i++)
        if (g_tut[i].sw == sw_id) {
            if (sw(sw_id)) return 0;
            set(sw_id);
            return tut_open(&g_tut[i]);
        }
    return 0;
}

int tut_open(const Tutorial *t) {
    if (!t) return 0;
    char path[320];
    snprintf(path, sizeof(path), "%stuto/t%u.fmp", g_base, (unsigned)t->id);
    fieldmap_free(&g_fm);
    if (!fieldmap_load(&g_fm, path)) { g_fail = 1; return 0; }   /* sin la carpeta tuto/: no se insiste */
    g_open = t;
    g_page = g_scroll = 0;
    return 1;
}

int tut_active(void) { return g_open != NULL; }

static void tut_close(void) {
    g_open = NULL;
    fieldmap_free(&g_fm);
}

void tut_input(unsigned int pressed, unsigned int held) {
    if (!g_open) return;
    int pages = g_open->pages;
    if (held & PSP_CTRL_DOWN) g_scroll += 5;
    if (held & PSP_CTRL_UP) g_scroll -= 5;
    if (g_scroll > PAGE_H - SCREEN_H) g_scroll = PAGE_H - SCREEN_H;
    if (g_scroll < 0) g_scroll = 0;
    if ((pressed & (PSP_CTRL_RIGHT | PSP_CTRL_RTRIGGER)) && g_page + 1 < pages) { g_page++; g_scroll = 0; se_play('s', 2); }
    if ((pressed & (PSP_CTRL_LEFT | PSP_CTRL_LTRIGGER)) && g_page > 0) { g_page--; g_scroll = 0; se_play('s', 2); }
    if (pressed & PSP_CTRL_CROSS) {
        if (g_page + 1 < pages) { g_page++; g_scroll = 0; se_play('s', 0); }
        else { se_play('s', 0); tut_close(); }
    }
    if (pressed & PSP_CTRL_CIRCLE) { se_play('s', 1); tut_close(); }
}

void tut_draw(void) {
    if (!g_open) return;
    render_rect(0, 0, SCREEN_W, SCREEN_H, 0xff100804);
    for (int k = 0; k < 4; k++) {
        int img = g_page * 4 + k;
        if (img >= (int)g_fm.nimg) break;
        const FmImage *im = &g_fm.images[img];
        float x = PAGE_X + (k & 1) * 256, y = (k >> 1) * 256 - g_scroll;
        fieldmap_draw_image(&g_fm, img, x, y, im->w, im->h, 0xffffffff);
    }
    if (PAGE_H > SCREEN_H) {   /* barra de desplazamiento */
        float h = (float)SCREEN_H * SCREEN_H / PAGE_H;
        render_rect(PAGE_X + PAGE_W + 4, (SCREEN_H - h) * g_scroll / (PAGE_H - SCREEN_H), 3, h, 0xa0ffffff);
    }
    char t[24];
    snprintf(t, sizeof(t), "%d / %d", g_page + 1, g_open->pages);
    render_text(4, 6, 0xffffffff, t);
    render_text_scaled(4, 20, 0xffc0c0c0, g_page + 1 < g_open->pages ? "X next" : "X close", 0.8f);
    render_text_scaled(4, 32, 0xffc0c0c0, "<> page", 0.8f);
    render_text_scaled(4, 44, 0xffc0c0c0, "^v scroll", 0.8f);
    render_text_scaled(4, 56, 0xffc0c0c0, "O close", 0.8f);
}
