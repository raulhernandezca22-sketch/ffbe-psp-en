/* Fuentes de números del juego.  Ver bmfont.h y tools/build_fonts.py. */
#include "bmfont.h"

#include <malloc.h>
#include <pspgu.h>
#include <stdio.h>
#include <string.h>

#include "fieldmap.h"

typedef struct { uint16_t code, x, y, w, h; int16_t xo, yo, adv; } Glyph;
typedef struct {
    int tried, ok;
    uint16_t n, line_h;
    Glyph *g;
    FieldMap page;
} BmFont;

static const char *k_names[64] = {
    [BMF_DAMAGE] = "battle_damage", [BMF_RECOVER] = "battle_recover", [BMF_CHAIN] = "battle_chain",
    [BMF_PHYSICS] = "battle_damage_physics", [BMF_MAGIC] = "battle_damage_magic",
    [BMF_COMPLEX] = "battle_damage_complex", [BMF_CHAIN_WHITE] = "battle_chain_damage_mag_white",
    [BMF_CHAIN_BLUE] = "battle_chain_damage_mag_blue", [BMF_CHAIN_YELLOW] = "battle_chain_damage_mag_yellow",
    [BMF_CHAIN_RED] = "battle_chain_damage_mag_red", [BMF_CHAIN_UI] = "battle_chain_damage_mag_ui", [BMF_WAVE_UI] = "battle_wave_ui",
    [BMF_NUM34] = "battle_num34", [BMF_NUM48] = "battle_num48",
};
static BmFont g_fonts[64];
static char g_base[256];

typedef struct { float u, v; uint32_t color; float x, y, z; } BfVertex;

void bmfont_init(const char *base_dir) { snprintf(g_base, sizeof(g_base), "%s", base_dir); }

static BmFont *get(int id) {
    if (id < 0 || id >= 64 || !k_names[id]) return 0;
    BmFont *f = &g_fonts[id];
    if (f->tried) return f->ok ? f : 0;
    f->tried = 1;
    char path[400];
    snprintf(path, sizeof(path), "%sfonts/%s.fnb", g_base, k_names[id]);
    FILE *fp = fopen(path, "rb");
    if (!fp) return 0;
    char magic[4];
    uint16_t hdr[2];
    if (fread(magic, 1, 4, fp) != 4 || memcmp(magic, "FNB1", 4) || fread(hdr, 2, 2, fp) != 2) { fclose(fp); return 0; }
    f->n = hdr[0];
    f->line_h = hdr[1];
    f->g = (Glyph *)malloc(sizeof(Glyph) * f->n);
    if (!f->g || fread(f->g, sizeof(Glyph), f->n, fp) != f->n) { fclose(fp); free(f->g); f->g = 0; return 0; }
    fclose(fp);
    snprintf(path, sizeof(path), "%sfonts/%s.fmp", g_base, k_names[id]);
    if (!fieldmap_load(&f->page, path)) { free(f->g); f->g = 0; return 0; }
    f->ok = 1;
    return f;
}

int bmfont_ok(int id) { return get(id) != 0; }

static const Glyph *glyph(const BmFont *f, int c) {
    for (int i = 0; i < f->n; i++) if (f->g[i].code == c) return &f->g[i];
    return 0;
}

float bmfont_width(int id, const char *s) {
    BmFont *f = get(id);
    if (!f) return 0;
    float w = 0;
    const Glyph *last = 0;
    for (; *s; s++) {
        const Glyph *g = glyph(f, (unsigned char)*s);
        if (!g) continue;
        w += g->adv;
        last = g;
    }
    if (last) w += (float)(last->w + last->xo) - (float)last->adv;
    return w;
}

void bmfont_draw(int id, const char *s, float x, float y, float ax, float ay, float scale, int alpha) {
    BmFont *f = get(id);
    if (!f || alpha <= 0) return;
    float w = bmfont_width(id, s) * scale, h = (float)f->line_h * scale;
    float px = x - w * ax, py = y - h * ay;
    uint32_t col = 0x00ffffffu | ((uint32_t)(alpha > 255 ? 255 : alpha) << 24);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    fieldmap_bind(&f->page, 0, 1);
    for (; *s; s++) {
        const Glyph *g = glyph(f, (unsigned char)*s);
        if (!g) continue;
        BfVertex *v = (BfVertex *)sceGuGetMemory(2 * sizeof(BfVertex));
        float x0 = px + g->xo * scale, y0 = py + g->yo * scale;
        v[0] = (BfVertex){g->x, g->y, col, x0, y0, 0};
        v[1] = (BfVertex){g->x + g->w, g->y + g->h, col, x0 + g->w * scale, y0 + g->h * scale, 0};
        sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
        px += g->adv * scale;
    }
    fieldmap_bind(0, -1, 0);
}

void bmfont_draw_glyph(int id, int code, float x, float y, float wfrac, float scale, int alpha) {
    BmFont *f = get(id);
    if (!f || alpha <= 0 || wfrac <= 0) return;
    const Glyph *g = glyph(f, code);
    if (!g) return;
    if (wfrac > 1) wfrac = 1;
    float w = g->w * wfrac;
    uint32_t col = 0x00ffffffu | ((uint32_t)(alpha > 255 ? 255 : alpha) << 24);
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    fieldmap_bind(&f->page, 0, 1);
    BfVertex *v = (BfVertex *)sceGuGetMemory(2 * sizeof(BfVertex));
    v[0] = (BfVertex){g->x, g->y, col, x, y, 0};
    v[1] = (BfVertex){g->x + w, g->y + g->h, col, x + w * scale, y + g->h * scale, 0};
    sceGuDrawArray(GU_SPRITES, GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D, 2, 0, v);
    fieldmap_bind(0, -1, 0);
}
