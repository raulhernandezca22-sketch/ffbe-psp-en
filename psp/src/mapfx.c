/* Efectos de mapa SpriteStudio (0x55).  Ver mapfx.h y tools/build_mapfx.py. */
#include "mapfx.h"

#include <malloc.h>
#include <math.h>
#include <pspgu.h>
#include <stdio.h>
#include <string.h>

#include "fieldmap.h"
#include "render.h"

#define MAX_FX 48
#define MAX_ASSET 80   /* + las nubes de los mapas de la historia (maps/area/anims.dat) */
#define BATTLE_Z 100   /* efectos de la interfaz de batalla (mapfx_play_at): aparte de los del mapa */
/* Efectos fijos en la pantalla: el lienzo del original (640 × 1136, vertical) se centra en la PSP con el
 * ancho del lienzo en el de la pantalla (480 / 640); el alto que no cabe queda fuera (arriba y abajo). */
#define FX_FIXED_SCALE 0.75f

typedef struct {
    char name[96];
    uint8_t *fxa;
    FieldMap pages;
    int refs;
} FxAsset;

typedef struct {
    int used, id, z, fixed, oneshot;   /* fixed: 0 mapa, 1 pantalla (lienzo 640 × 1136), 2 punto de la PSP */
    float scale;                       /* con fixed 2: escala (0 = FX_FIXED_SCALE) */
    float x, y;
    unsigned ticks;
    FxAsset *asset;
} FxInst;

typedef struct { float u, v; uint32_t color; float x, y, z; } FxVertex;
#define FX_VTYPE (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

static char g_base[256];
static FxAsset g_assets[MAX_ASSET];
static FxInst g_fx[MAX_FX];
static int g_drawn[MAX_FX];
static float g_cam_x, g_cam_y;

/* z de GameLayer por capa (MapScriptData::doScript, 0x55) */
static const int k_layer_z[8] = {3, 5, 7, 9, 12, 15, 18, 21};

void mapfx_init(const char *base_dir) {
    snprintf(g_base, sizeof(g_base), "%s", base_dir);
}

static uint8_t *read_file(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *p = (uint8_t *)memalign(16, (size_t)n + 16);
    if (p && fread(p, 1, (size_t)n, f) != (size_t)n) { free(p); p = 0; }
    fclose(f);
    return p;
}

/* los que no están: no se vuelven a buscar en el disco (en la Memory Stick cada búsqueda fallida tarda) */
#define MAX_MISSING 256
static char g_missing[MAX_MISSING][48];
static int g_missing_n;

static FxAsset *asset_get(const char *name) {
    for (int k = 0; k < MAX_ASSET; k++)
        if (g_assets[k].fxa && !strcmp(g_assets[k].name, name)) return &g_assets[k];
    for (int k = 0; k < g_missing_n && k < MAX_MISSING; k++) if (!strcmp(g_missing[k], name)) return 0;
    for (int k = 0; k < MAX_ASSET; k++) {
        FxAsset *a = &g_assets[k];
        if (a->fxa) continue;
        char path[400];
        snprintf(path, sizeof(path), "%smaps/fx/%s.fxa", g_base, name);
        a->fxa = read_file(path);
        if (!a->fxa) { snprintf(g_missing[g_missing_n++ % MAX_MISSING], 48, "%s", name); return 0; }
        snprintf(path, sizeof(path), "%smaps/fx/%s.fmp", g_base, name);
        if (memcmp(a->fxa, "FXA1", 4) || !fieldmap_load(&a->pages, path)) {
            free(a->fxa);
            a->fxa = 0;
            snprintf(g_missing[g_missing_n++ % MAX_MISSING], 48, "%s", name);
            return 0;
        }
        snprintf(a->name, sizeof(a->name), "%s", name);
        a->refs = 0;
        return a;
    }
    return 0;
}

static void asset_release(FxAsset *a) {
    if (!a || --a->refs > 0) return;
    free(a->fxa);
    a->fxa = 0;
    fieldmap_free(&a->pages);
    memset(&a->pages, 0, sizeof(a->pages));
}

/* suelta todo lo cargado que no usa ninguna instancia viva (los rótulos de batalla, las nubes de los mapas…);
 * se vuelven a leer cuando hagan falta.  Forzado por la PSP: la memoria no da para tenerlos todos siempre. */
void mapfx_purge(void) {
    for (int k = 0; k < MAX_ASSET; k++) {
        FxAsset *a = &g_assets[k];
        if (!a->fxa) continue;
        int used = 0;
        for (int i = 0; i < MAX_FX && !used; i++) used = g_fx[i].used && g_fx[i].asset == a;
        if (used) continue;
        free(a->fxa);
        a->fxa = 0;
        a->refs = 0;
        fieldmap_free(&a->pages);
        memset(&a->pages, 0, sizeof(a->pages));
    }
}

void mapfx_add(int id, const char *ssbp, const char *anims, int x, int y, int layer, int fixed) {
    char stem[64];
    snprintf(stem, sizeof(stem), "%s", ssbp);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = 0;
    const char *p = anims;
    while (*p) {                                   /* "paquete/anim&paquete/anim" (CommonUtils::parseList) */
        const char *e = strchr(p, '&');
        int n = e ? (int)(e - p) : (int)strlen(p);
        char pack[64];
        int m = 0;
        while (m < n && p[m] != '/' && m < 63) { pack[m] = p[m]; m++; }
        pack[m] = 0;
        char name[96];
        snprintf(name, sizeof(name), "%s__%s", stem, pack);
        FxAsset *a = asset_get(name);
        if (a) {
            for (int k = 0; k < MAX_FX; k++)
                if (!g_fx[k].used) {
                    FxInst *f = &g_fx[k];
                    f->used = 1;
                    f->id = id;
                    f->fixed = fixed;
                    f->z = k_layer_z[layer & 7] + (fixed ? 1 : 0);
                    f->x = (float)x;
                    f->y = (float)y;
                    f->ticks = 0;
                    f->oneshot = 0;
                    f->asset = a;
                    a->refs++;
                    break;
                }
        }
        if (!e) break;
        p = e + 1;
    }
}

static int anim_frames(const FxAsset *a, int *fps) {
    const uint8_t *h = a->fxa + 8;
    *fps = *(const uint16_t *)(h + 2);
    return *(const uint16_t *)h;
}

int mapfx_play_ex(const char *name, float x, float y, int hold) { return mapfx_play_scaled(name, x, y, hold, 0); }

int mapfx_play_scaled(const char *name, float x, float y, int hold, float scale) {
    FxAsset *a = asset_get(name);
    if (!a) return 0;
    if (!a->refs) a->refs = 1;   /* se queda cargado: sale en cada golpe y la Memory Stick es lenta */
    for (int k = 0; k < MAX_FX; k++)
        if (!g_fx[k].used) {
            FxInst *f = &g_fx[k];
            memset(f, 0, sizeof(*f));
            f->used = 1;
            f->id = -1;
            f->fixed = 2;
            f->oneshot = (hold & 1) ? 2 : 1;
            f->z = (hold & 2) ? BATTLE_Z + 1 : BATTLE_Z;
            f->x = x;
            f->y = y;
            f->scale = scale;
            f->asset = a;
            a->refs++;
            int fps, nf = anim_frames(a, &fps);
            return fps ? (nf * 60 + fps - 1) / fps : 1;   /* cuánto dura, en cuadros de 60 Hz */
        }
    return 0;
}

int mapfx_play_at(const char *name, float x, float y) { return mapfx_play_ex(name, x, y, 0); }

void mapfx_clear_battle(void) {
    for (int k = 0; k < MAX_FX; k++)
        if (g_fx[k].used && g_fx[k].z >= BATTLE_Z) { g_fx[k].used = 0; asset_release(g_fx[k].asset); }
}

void mapfx_stop(int id) {
    for (int k = 0; k < MAX_FX; k++)
        if (g_fx[k].used && g_fx[k].id == id) { g_fx[k].used = 0; asset_release(g_fx[k].asset); }
}

void mapfx_clear(void) {
    for (int k = 0; k < MAX_FX; k++)
        if (g_fx[k].used) { g_fx[k].used = 0; asset_release(g_fx[k].asset); }
}

int mapfx_count(void) {
    int n = 0;
    for (int k = 0; k < MAX_FX; k++) n += g_fx[k].used;
    return n;
}

void mapfx_update(void) {
    for (int k = 0; k < MAX_FX; k++) {
        FxInst *f = &g_fx[k];
        if (!f->used) continue;
        f->ticks++;
        int fps, nf = anim_frames(f->asset, &fps);
        if (f->oneshot == 1 && (int)(f->ticks * (unsigned)fps / 60u) >= nf) { f->used = 0; asset_release(f->asset); }
    }
}

void mapfx_begin(float cam_x, float cam_y) {
    g_cam_x = cam_x;
    g_cam_y = cam_y;
    memset(g_drawn, 0, sizeof(g_drawn));
}

/* ---- dibujo ---- */

typedef struct { float a, b, c, d, tx, ty; } Mat;

static Mat mat_mul(const Mat *p, const float *q) {
    Mat r;
    r.a = p->a * q[0] + p->c * q[1];
    r.b = p->b * q[0] + p->d * q[1];
    r.c = p->a * q[2] + p->c * q[3];
    r.d = p->b * q[2] + p->d * q[3];
    r.tx = p->a * q[4] + p->c * q[5] + p->tx;
    r.ty = p->b * q[4] + p->d * q[5] + p->ty;
    return r;
}

/* cuadro de la instancia (SS5Player: setFrame, partes de tipo instancia) */
static int inst_frame(float t, int key, int start, int end, int loop, int flg, float speed) {
    int reftime = (int)((t - (float)key) * speed);
    if (reftime < 0) return -1;
    int scale = end - start + 1;
    if (scale <= 0) return -1;
    int nowloop = reftime / scale;
    int chk = (flg & 4) ? loop * 2 : loop;
    if (!(flg & 1) && nowloop >= chk) { reftime = scale - 1; nowloop = chk - 1; }
    int tf = reftime % scale;
    int rev = (flg & 2) != 0;
    if ((flg & 4) && (nowloop & 1)) rev = !rev;
    return rev ? end - tf : tf + start;
}

static const FxInst *g_cur;
static int g_blend = -1, g_cmode = -1;

static void set_blend(int blend) {
    if (blend == g_blend) return;
    g_blend = blend;
    switch (blend) {
    case 1: sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_ONE_MINUS_SRC_ALPHA, 0, 0); break;      /* multiplicar */
    case 2: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffff); break;              /* sumar */
    case 3: sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffff); break; /* restar */
    default: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); break;
    }
}

static void to_screen(float X, float Y, float *sx, float *sy) {
    float wx = g_cur->x + X, wy = g_cur->y - Y;          /* la animación tiene y hacia arriba */
    if (g_cur->fixed == 2) {                             /* batalla: las unidades van a 0.75 del original */
        float k = g_cur->scale > 0 ? g_cur->scale : FX_FIXED_SCALE;
        *sx = g_cur->x + X * k;
        *sy = g_cur->y - Y * k;
    } else if (g_cur->fixed) {
        *sx = SCREEN_W * 0.5f + (wx - 320.0f) * FX_FIXED_SCALE;
        *sy = SCREEN_H * 0.5f + (wy - 568.0f) * FX_FIXED_SCALE;
    } else {
        *sx = (wx - g_cam_x) * fm_view;
        *sy = (wy - g_cam_y) * fm_view;
    }
}

static void draw_anim(const FxAsset *as, int anim, int frame, const Mat *m, float alpha, int depth) {
    const uint8_t *d = as->fxa;
    uint32_t nanim = *(const uint32_t *)(d + 4);
    if ((uint32_t)anim >= nanim || depth > 4) return;
    const uint8_t *h = d + 8 + 8 * anim;
    int nf = *(const uint16_t *)h, fps = *(const uint16_t *)(h + 2);
    uint32_t tab = *(const uint32_t *)(h + 4);
    if (nf <= 0) return;
    frame %= nf;
    if (frame < 0) frame += nf;
    const uint8_t *p = d + *(const uint32_t *)(d + tab + 4 * frame);
    int n = *(const uint16_t *)p;
    p += 4;
    for (int i = 0; i < n; i++) {
        if (p[0] == 1) {                                  /* instancia */
            int op = p[1], ref = *(const uint16_t *)(p + 2);
            const float *mm = (const float *)(p + 4);
            const int16_t *s = (const int16_t *)(p + 28);
            float speed = *(const float *)(p + 40);
            int flg = s[4];
            const uint8_t *rh = d + 8 + 8 * ref;
            int rfps = ref < (int)nanim ? *(const uint16_t *)(rh + 2) : fps;
            float t = (flg & 8) ? (float)g_cur->ticks * (float)rfps / 60.0f : (float)frame;
            int lf = inst_frame(t, s[0], s[1], s[2], s[3], flg, speed);
            if (lf >= 0) {
                Mat cm = mat_mul(m, mm);
                draw_anim(as, ref, lf, &cm, alpha * (float)op / 255.0f, depth + 1);
            }
            p += 44;
            continue;
        }
        int blend = p[1], page = p[2], cmode = p[3];
        uint32_t col = *(const uint32_t *)(p + 4);
        int op = p[8];
        const float *xy = (const float *)(p + 12);
        const float *uv = (const float *)(p + 44);
        p += 60;
        int a = (int)((float)op * alpha + 0.5f);
        if (a <= 0 || page >= (int)as->pages.nimg) continue;
        uint32_t rgb = cmode ? (col & 0x00ffffff) : 0x00ffffff;
        uint32_t vc = rgb | ((uint32_t)(a > 255 ? 255 : a) << 24);
        FxVertex *v = (FxVertex *)sceGuGetMemory(4 * sizeof(FxVertex));
        for (int c = 0; c < 4; c++) {
            float X = m->a * xy[2 * c] + m->c * xy[2 * c + 1] + m->tx;
            float Y = m->b * xy[2 * c] + m->d * xy[2 * c + 1] + m->ty;
            to_screen(X, Y, &v[c].x, &v[c].y);
            v[c].z = 0;
            v[c].u = (c & 1) ? uv[2] : uv[0];
            v[c].v = (c & 2) ? uv[3] : uv[1];
            v[c].color = vc;
        }
        fieldmap_bind(&as->pages, page, 1);
        set_blend(blend);
        if (cmode != g_cmode) {
            g_cmode = cmode;
            /* 1 = mezcla con tasa 1: el color sustituye al de la textura (TFX_BLEND con el mismo color de
             * entorno que el del vértice); 2 = multiplicar: el color del vértice modula */
            sceGuTexFunc(cmode == 1 ? GU_TFX_BLEND : GU_TFX_MODULATE, GU_TCC_RGBA);
        }
        if (cmode == 1) sceGuTexEnvColor(rgb);
        sceGuDrawArray(GU_TRIANGLE_STRIP, FX_VTYPE, 4, 0, v);
    }
}

static void draw_range(int zmin, int zmax) {
    int any = 0;
    for (int z = zmin; z <= zmax; z++)
        for (int k = 0; k < MAX_FX; k++) {
            const FxInst *f = &g_fx[k];
            if (!f->used || g_drawn[k] || f->z != z) continue;
            if (!any) {
                any = 1;
                sceGuEnable(GU_TEXTURE_2D);
                sceGuEnable(GU_BLEND);
                g_blend = -1;
                g_cmode = -1;
            }
            g_drawn[k] = 1;
            g_cur = f;
            const uint8_t *h = f->asset->fxa + 8;
            int fps = *(const uint16_t *)(h + 2);
            int frame = (int)(f->ticks * (unsigned)fps / 60u);   /* ss::Player: bucle sin fin (setLoop(0)) */
            if (f->oneshot && frame >= *(const uint16_t *)h) {
                if (f->oneshot == 1) continue;                    /* playStrSsbpEffect: una vez */
                frame = *(const uint16_t *)h - 1;                 /* se queda en el último cuadro */
            }
            Mat id = {1, 0, 0, 1, 0, 0};
            draw_anim(f->asset, 0, frame, &id, 1.0f, 0);
        }
    if (any) {
        sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
        sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        fieldmap_bind(0, -1, 0);
    }
}

int mapfx_map_off;   /* Exploration Options → Background Effects OFF (pueblos y exploraciones) */
void mapfx_draw(int zmax) { if (!mapfx_map_off) draw_range(0, zmax < BATTLE_Z ? zmax : BATTLE_Z - 1); }

void mapfx_draw_battle(void) {
    memset(g_drawn, 0, sizeof(g_drawn));
    draw_range(BATTLE_Z, BATTLE_Z);
}

void mapfx_draw_battle_top(void) {
    memset(g_drawn, 0, sizeof(g_drawn));
    draw_range(BATTLE_Z + 1, BATTLE_Z + 1);
}

int mapfx_draw_loop_s(const char *name, float x, float y, unsigned ticks, int alpha, float scale) {
    FxAsset *a = asset_get(name);
    if (!a) return 0;
    if (!a->refs) a->refs = 1;   /* se queda cargado */
    if (alpha <= 0) return 1;
    static FxInst tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.used = 1;
    tmp.fixed = 2;
    tmp.x = x;
    tmp.y = y;
    tmp.asset = a;
    tmp.ticks = ticks;
    tmp.scale = scale;
    int fps, nf = anim_frames(a, &fps);
    int frame = nf ? (int)(ticks * (unsigned)fps / 60u) % nf : 0;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    g_blend = -1;
    g_cmode = -1;
    g_cur = &tmp;
    Mat id = {1, 0, 0, 1, 0, 0};
    draw_anim(a, 0, frame, &id, (float)(alpha > 255 ? 255 : alpha) / 255.0f, 0);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    fieldmap_bind(0, -1, 0);
    return 1;
}

int mapfx_draw_loop(const char *name, float x, float y, unsigned ticks, int alpha) {
    return mapfx_draw_loop_s(name, x, y, ticks, alpha, 0);
}
