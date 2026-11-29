/* Efectos visuales de batalla: ver battlefx.h.
 *
 * Cada .fbe ('FBE1', tools/bishamon/fbe.py) trae, por cuadro y comprimido con zlib, lo que dibujó el motor
 * BISHAMON original: tandas de triángulos con su mezcla, textura y repetición, y vértices de 16 B
 * (uv ×4096, color ABGR, posición ×4 en unidades del juego, ya en el mundo del efecto).  Aquí se
 * descomprime el cuadro y se dibuja con la cámara en perspectiva, como la de cocos2d del juego
 * (60° de alto en 640 × 1136, ojo a alto / 1.1547) llevada a la PSP: FX_K px de la PSP por unidad del juego
 * y el ojo a la misma distancia en esa escala, así lo que tiene profundidad se ve igual. */
#include "battlefx.h"

#include <math.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pspgu.h>
#include <pspgum.h>
#include <pspkernel.h>
#include <zlib.h>

#include "fieldmap.h"

#define SCREEN_W 480
#define SCREEN_H 272
/* px de la PSP por unidad del juego: los sprites van a 0.75 y BishamonData::SCALE_FACTOR
 * (1 / mín(alto, ancho de la pantalla / 1136)) es 1136 / 1080 en un teléfono de 1080 de ancho */
#define FX_K (0.75f * 1136.0f / 1080.0f)
#define ZEYE_GAME (1136.0f / 1.1547005f)   /* cocos2d::Director::getZEye en 640 × 1136 */
#define MAX_INST 48
#define MAX_TEX 192
#define ARENA_BYTES (6 * 1024 * 1024)      /* cuadros descomprimidos de este cuadro de pantalla */
#define FBE_BUDGET (14 * 1024 * 1024)      /* .fbe en memoria */
#define TEX_BUDGET (8 * 1024 * 1024)
#define FX_VTYPE (GU_TEXTURE_16BIT | GU_COLOR_8888 | GU_VERTEX_16BIT | GU_TRANSFORM_3D)

typedef struct { uint32_t key, first; uint16_t n, pad; } BfxRow;
_Static_assert(sizeof(BfxEvent) == 24, "BfxEvent = 24 B (tools/build_battle_fx.py)");
typedef struct {
    char name[48];
    FieldMap map;
    int loaded, refs;
    uint32_t last;
} Tex;
typedef struct {
    uint8_t *file;                 /* NULL = sin cargar */
    uint32_t size;
    uint16_t frames, ntex;
    uint8_t missing;
    int refs;
    uint32_t last;
    int16_t tex[24];               /* índice en g_tex (−1 = no está) */
} Var;
typedef struct {
    int on;
    uint16_t var;
    int frame;
    float x, y, sx, sy, tx, ty;    /* px de la PSP, y hacia abajo */
    int move, moved;
    float scale;
    uint8_t front, loop;
} Inst;
#define BFX_EXTRA 8                /* efectos pedidos por nombre (battlefx_play_named: invocación) */
static char g_xnames[BFX_EXTRA][48];

typedef struct {
    int on, type, delay, t;      /* t: cuadros desde que empezó */
    int w, h, count, time1, time2;
    int8_t sx[16], sy[16];       /* signo de cada vez (judgePercent(50)) */
    int16_t ax[16], ay[16];      /* amplitud de cada vez: getRandom(ancho / 2, ancho) */
} Shake;
#define MAX_SHAKE 8
static Shake g_shake[MAX_SHAKE];
static int shake_at(const Shake *s, float *x, float *y);
static uint8_t *g_dat;
static const BfxRow *g_tab[4];
static uint32_t g_tab_n[4], g_nev, g_nvar;
static const BfxEvent *g_ev;
static const char *g_names;
static Var *g_var;
static Tex g_tex[MAX_TEX];
static Inst g_inst[MAX_INST];
static uint8_t *g_arena;
static uint32_t g_arena_size;      /* ARENA_BYTES en las peleas; en la invocación, lo que pida su .fbe */
static uint32_t g_arena_used, g_clock, g_fbe_bytes, g_tex_bytes;
static char g_base[160];

static int g_dat_failed;

/* battlefx.dat y el área de cuadros: se leen la primera vez que hace falta (ver battlefx_sleep) */
static void bfx_wake(void) {
    if (g_dat || g_dat_failed || !g_base[0]) return;
    if (g_var) battlefx_sleep();   /* venía del modo ligero de la invocación */
    const char *base = g_base;
    char path[200];
    snprintf(path, sizeof(path), "%sbattlefx.dat", base);
    FILE *f = fopen(path, "rb");
    if (!f) { g_dat_failed = 1; return; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_dat = (uint8_t *)malloc((size_t)n);
    if (!g_dat || fread(g_dat, 1, (size_t)n, f) != (size_t)n || memcmp(g_dat, "FBF2", 4)) {
        free(g_dat);
        g_dat = 0;
        fclose(f);
        g_dat_failed = 1;
        return;
    }
    fclose(f);
    const uint32_t *h = (const uint32_t *)(g_dat + 4);
    const BfxRow *r = (const BfxRow *)(g_dat + 28);
    for (int t = 0; t < 4; t++) { g_tab[t] = r; g_tab_n[t] = h[t]; r += h[t]; }
    g_nev = h[4];
    g_nvar = h[5];
    g_ev = (const BfxEvent *)r;
    g_names = (const char *)(g_ev + g_nev);
    g_var = (Var *)calloc(g_nvar + BFX_EXTRA, sizeof(Var));   /* + los que se piden por nombre */
    g_arena = (uint8_t *)memalign(64, ARENA_BYTES);
    g_arena_size = g_arena ? ARENA_BYTES : 0;
    if (!g_var || !g_arena) { free(g_var); free(g_arena); free(g_dat); g_dat = 0; g_var = 0; g_arena = 0; g_dat_failed = 1; }
}

void battlefx_init(const char *base) {
    snprintf(g_base, sizeof(g_base), "%s", base);   /* battlefx.dat se lee en la primera pelea */
}

/* Forzado por la PSP: fuera de las peleas se suelta todo (battlefx.dat, el área de cuadros y las cachés de .fbe
 * y texturas: hasta ~34 MB) para que quepan los mapas de las escenas; la siguiente pelea lo vuelve a leer. */
void battlefx_sleep(void) {
    g_dat_failed = 0;   /* sin memoria antes: se vuelve a intentar en la próxima pelea */
    if (!g_dat && !g_var) return;
    battlefx_clear();
    for (uint32_t i = 0; i < g_nvar + BFX_EXTRA; i++) free(g_var[i].file);
    memset(g_xnames, 0, sizeof(g_xnames));
    for (int i = 0; i < MAX_TEX; i++) {
        if (g_tex[i].loaded) fieldmap_free(&g_tex[i].map);
        g_tex[i].loaded = 0;
        g_tex[i].refs = 0;
        g_tex[i].name[0] = 0;
    }
    free(g_var);
    free(g_arena);
    free(g_dat);
    g_var = 0;
    g_arena = 0;
    g_dat = 0;
    g_fbe_bytes = g_tex_bytes = g_arena_used = g_arena_size = 0;
    g_nvar = 0;
}

void battlefx_find(int table, uint32_t key, uint32_t *first, uint32_t *n) {
    *first = *n = 0;
    bfx_wake();
    if (!g_dat) return;
    int lo = 0, hi = (int)g_tab_n[table] - 1;
    const BfxRow *r = g_tab[table];
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (r[m].key == key) { *first = r[m].first; *n = r[m].n; return; }
        if (r[m].key < key) lo = m + 1; else hi = m - 1;
    }
}

const BfxEvent *battlefx_event(uint32_t index) { bfx_wake(); return g_dat && index < g_nev ? &g_ev[index] : NULL; }

/* ---- caché de texturas y .fbe ---- */
static void tex_evict(void) {
    while (g_tex_bytes > TEX_BUDGET) {
        int best = -1;
        for (int i = 0; i < MAX_TEX; i++)
            if (g_tex[i].loaded && !g_tex[i].refs && (best < 0 || g_tex[i].last < g_tex[best].last)) best = i;
        if (best < 0) return;
        g_tex_bytes -= g_tex[best].map.size;
        fieldmap_free(&g_tex[best].map);
        g_tex[best].loaded = 0;
        g_tex[best].name[0] = 0;
    }
}

static int tex_get(const char *name) {
    int empty = -1;
    for (int i = 0; i < MAX_TEX; i++) {
        if (g_tex[i].name[0] && !strcmp(g_tex[i].name, name)) { g_tex[i].last = g_clock; return g_tex[i].loaded ? i : -1; }
        if (empty < 0 && !g_tex[i].name[0]) empty = i;
    }
    if (empty < 0) {   /* lleno: la menos usada sin referencias */
        for (int i = 0; i < MAX_TEX; i++)
            if (!g_tex[i].refs && (empty < 0 || g_tex[i].last < g_tex[empty].last)) empty = i;
        if (empty < 0) return -1;
        if (g_tex[empty].loaded) { g_tex_bytes -= g_tex[empty].map.size; fieldmap_free(&g_tex[empty].map); }
        g_tex[empty].loaded = 0;
    }
    Tex *t = &g_tex[empty];
    snprintf(t->name, sizeof(t->name), "%s", name);
    t->refs = 0;
    t->last = g_clock;
    char path[240];
    snprintf(path, sizeof(path), "%sfx/tex/%s.fmp", g_base, name);
    t->loaded = fieldmap_load(&t->map, path) && t->map.nimg > 0;
    if (!t->loaded) return -1;   /* se queda el nombre: no volver a buscarla */
    g_tex_bytes += t->map.size;
    tex_evict();
    return empty;
}

static void var_evict(void) {
    while (g_fbe_bytes > FBE_BUDGET) {
        int best = -1;
        for (uint32_t i = 0; i < g_nvar; i++)
            if (g_var[i].file && !g_var[i].refs && (best < 0 || g_var[i].last < g_var[best].last)) best = (int)i;
        if (best < 0) return;
        Var *v = &g_var[best];
        for (int k = 0; k < v->ntex && k < 24; k++)
            if (v->tex[k] >= 0 && g_tex[v->tex[k]].refs > 0) g_tex[v->tex[k]].refs--;
        g_fbe_bytes -= v->size;
        free(v->file);
        v->file = 0;
    }
}

static Var *var_load(uint16_t index) {
    if (!g_var || index >= g_nvar + BFX_EXTRA) return NULL;
    Var *v = &g_var[index];
    v->last = g_clock;
    if (v->file) return v;
    if (v->missing) return NULL;
    char path[240];
    snprintf(path, sizeof(path), "%sfx/%.47s.fbe", g_base, index < g_nvar ? g_names + 48 * index : g_xnames[index - g_nvar]);
    FILE *f = fopen(path, "rb");
    if (!f) { v->missing = 1; return NULL; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n > FBE_BUDGET) { fclose(f); v->missing = 1; return NULL; }   /* no cabe en la caché (27 efectos enormes): no se ve */
    uint8_t *b = (uint8_t *)malloc((size_t)n);
    if (!b || n < 32 || fread(b, 1, (size_t)n, f) != (size_t)n || memcmp(b, "FBE1", 4)) {
        free(b);
        fclose(f);
        v->missing = 1;
        return NULL;
    }
    fclose(f);
    v->file = b;
    v->size = (uint32_t)n;
    memcpy(&v->frames, b + 4, 2);
    memcpy(&v->ntex, b + 6, 2);
    uint32_t off_names;
    memcpy(&off_names, b + 8, 4);
    for (int k = 0; k < v->ntex && k < 24; k++) {
        char name[49];
        memcpy(name, b + off_names + 48 * k, 48);
        name[48] = 0;
        v->tex[k] = (int16_t)tex_get(name);
        if (v->tex[k] >= 0) g_tex[v->tex[k]].refs++;
    }
    g_fbe_bytes += v->size;
    v->refs++;                 /* que no se vaya mientras se cargan otras */
    var_evict();
    v->refs--;
    return v;
}

int battlefx_off;   /* Battle Effect Options → Battle Effects OFF: sin los efectos de las habilidades */

void battlefx_preload(uint32_t first, uint32_t n, int flip) {
    if (battlefx_off) return;
    g_clock++;
    for (uint32_t i = 0; i < n; i++) {
        const BfxEvent *e = battlefx_event(first + i);
        if (e) var_load(flip ? e->var_flip : e->var);
    }
}

void battlefx_spawn(const BfxEvent *e, int flip, float x, float y, float tx, float ty) {
    battlefx_spawn_later(e, flip, x, y, tx, ty, 0);
}

void battlefx_spawn_later(const BfxEvent *e, int flip, float x, float y, float tx, float ty, int delay) {
    if (!e || battlefx_off) return;
    uint16_t index = flip ? e->var_flip : e->var;
    Var *v = var_load(index);
    if (!v || !v->frames) return;
    Inst *slot = NULL;
    for (int i = 0; i < MAX_INST && !slot; i++) if (!g_inst[i].on) slot = &g_inst[i];
    if (!slot) return;
    memset(slot, 0, sizeof(*slot));
    slot->on = 1;
    slot->frame = -1 - (delay > 0 ? delay : 0);   /* battlefx_update lo pone en 0 antes de dibujarlo */
    slot->var = index;
    slot->x = slot->sx = x;
    slot->y = slot->sy = y;
    slot->tx = tx;
    slot->ty = ty;
    slot->move = e->move;
    slot->scale = (flip ? e->scale_flip : e->scale) / 100.0f;
    slot->front = e->layer != 2;
    v->refs++;
}

static void inst_end(Inst *in) {
    in->on = 0;
    if (g_var[in->var].refs > 0) g_var[in->var].refs--;
}

void battlefx_update(void) {
    g_clock++;
    g_arena_used = 0;   /* lo que se descomprimió para el cuadro anterior ya se dibujó (render_end espera) */
    for (int i = 0; i < MAX_SHAKE; i++) {
        Shake *s = &g_shake[i];
        if (!s->on) continue;
        if (s->delay > 0) { s->delay--; continue; }
        float x, y;
        if (!shake_at(s, &x, &y) && s->t > 0) s->on = 0;
        s->t++;
    }
    for (int i = 0; i < MAX_INST; i++) {
        Inst *in = &g_inst[i];
        if (!in->on) continue;
        Var *v = &g_var[in->var];
        if (in->loop && v->file && in->frame + 1 >= v->frames) in->frame = -1;   /* en bucle */
        if (++in->frame >= v->frames || !v->file) { inst_end(in); continue; }
        if (in->frame < 0) continue;   /* aún esperando (setWaitFrame) */
        if (in->move > 0 && in->moved < in->move) {   /* MoveTo: recta y a velocidad constante */
            in->moved++;
            float t = (float)in->moved / (float)in->move;
            in->x = in->sx + (in->tx - in->sx) * t;
            in->y = in->sy + (in->ty - in->sy) * t;
        }
    }
}

void battlefx_clear(void) {
    for (int i = 0; i < MAX_INST; i++) if (g_inst[i].on) inst_end(&g_inst[i]);
    memset(g_shake, 0, sizeof(g_shake));
}

static int rnd_between(int a, int b) { if (a > b) { int t = a; a = b; b = t; } return a + rand() % (b - a + 1); }

void battlefx_shake(const BfxEvent *e, int reverse, int delay) {
    Shake *s = NULL;
    for (int i = 0; i < MAX_SHAKE && !s; i++) if (!g_shake[i].on) s = &g_shake[i];
    if (!s) return;
    memset(s, 0, sizeof(*s));
    s->on = 1;
    s->type = e->layer;
    s->delay = delay;
    s->w = e->dx;
    s->h = e->dy;
    s->count = e->scale > 16 ? 16 : e->scale;
    s->time1 = e->scale_flip > 0 ? e->scale_flip : 1;
    s->time2 = e->move > 0 ? e->move : 1;
    if (s->type == 2 && reverse) s->w = -s->w;
    for (int k = 0; k < s->count; k++) {
        s->ax[k] = (int16_t)rnd_between(s->w / 2, s->w);
        s->ay[k] = (int16_t)rnd_between(s->h / 2, s->h);
        s->sx[k] = (rand() % 100) < 50 ? -1 : 1;
        s->sy[k] = (rand() % 100) < 50 ? -1 : 1;
    }
}

static float ease_in3(float t) { return t * t * t; }
static float ease_out3(float t) { float u = 1 - t; return 1 - u * u * u; }

/* desplazamiento de una sacudida en unidades del juego (y hacia arriba, como cocos) */
static int shake_at(const Shake *s, float *x, float *y) {
    float t = (float)s->t;
    *x = *y = 0;
    if (s->type == 1) {   /* por cada vez: MoveBy(t/2, +d), MoveBy(t/2, −d), DelayTime(t/2) */
        float half = s->time1 * 0.5f, step = s->time1 * 1.5f;
        int k = (int)(t / step);
        if (k >= s->count) return 0;
        float r = t - k * step, f = r < half ? r / half : r < 2 * half ? 2 - r / half : 0;
        *x = s->sx[k] * s->ax[k] * f;
        *y = s->sy[k] * s->ay[k] * f;
        return 1;
    }
    /* tipo 2: EaseIn(MoveBy(t1, (w, h)), 3) y luego EaseOut(MoveBy(t2, −(w, h)), 3) */
    if (t < s->time1) { float f = ease_in3(t / s->time1); *x = s->w * f; *y = s->h * f; return 1; }
    t -= s->time1;
    if (t < s->time2) { float f = 1 - ease_out3(t / s->time2); *x = s->w * f; *y = s->h * f; return 1; }
    return 0;
}

void battlefx_shake_offset(float *dx, float *dy) {
    *dx = *dy = 0;
    for (int i = 0; i < MAX_SHAKE; i++) {
        const Shake *s = &g_shake[i];
        if (!s->on || s->delay > 0) continue;
        float x, y;
        if (shake_at(s, &x, &y)) { *dx += x; *dy += y; }
    }
    *dx *= 0.75f;                /* unidades del juego → px de la PSP, como los sprites */
    *dy *= -0.75f;               /* y hacia abajo en la PSP */
}

int battlefx_active(void) {
    for (int i = 0; i < MAX_INST; i++) if (g_inst[i].on) return 1;
    return 0;
}

/* ---- dibujo ---- */
static void set_blend(int code) {
    switch (code) {
    case 1: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffff); break;               /* SRC_ALPHA, ONE */
    case 2: sceGuBlendFunc(GU_REVERSE_SUBTRACT, GU_SRC_ALPHA, GU_FIX, 0, 0xffffffff); break;  /* restar */
    case 3: sceGuBlendFunc(GU_ADD, GU_DST_COLOR, GU_FIX, 0, 0); break;                        /* multiplicar */
    case 4: sceGuBlendFunc(GU_ADD, GU_FIX, GU_ONE_MINUS_SRC_ALPHA, 0xffffffff, 0); break;     /* premultiplicado */
    case 5: sceGuBlendFunc(GU_ADD, GU_FIX, GU_FIX, 0xffffffff, 0xffffffff); break;            /* ONE, ONE */
    default: sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0); break;
    }
}

static void bind_tex(const FieldMap *m, int wrap_flags) {
    const FmImage *im = &m->images[0];
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, fieldmap_ptr(m, im->pal_off));
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuTexImage(0, im->tw, im->th, im->tw, fieldmap_ptr(m, im->pix_off));
    sceGuTexFilter(GU_LINEAR, GU_LINEAR);
    sceGuTexWrap((wrap_flags & 1) ? GU_REPEAT : GU_CLAMP, (wrap_flags & 2) ? GU_REPEAT : GU_CLAMP);
    sceGuTexFlush();
}

static float g_draw_dx, g_draw_dy;

void battlefx_draw(int front) {
    if (!g_var || !g_arena) return;
    battlefx_shake_offset(&g_draw_dx, &g_draw_dy);
    int any = 0;
    for (int i = 0; i < MAX_INST; i++) if (g_inst[i].on && g_inst[i].front == front) any = 1;
    if (!any) return;
    const float zeye = ZEYE_GAME * FX_K;
    sceGumMatrixMode(GU_PROJECTION);
    sceGumLoadIdentity();
    sceGumPerspective(2.0f * atanf((SCREEN_H * 0.5f) / zeye) * 57.29578f, (float)SCREEN_W / SCREEN_H, 10.0f, zeye * 4.0f);
    sceGumMatrixMode(GU_VIEW);
    sceGumLoadIdentity();
    {
        ScePspFVector3 eye = {SCREEN_W * 0.5f, SCREEN_H * 0.5f, zeye}, at = {SCREEN_W * 0.5f, SCREEN_H * 0.5f, 0}, up = {0, 1, 0};
        sceGumLookAt(&eye, &at, &up);
    }
    sceGuDepthRange(65535, 0);
    sceGuDepthMask(GU_TRUE);                         /* no hay búfer de profundidad: no escribir z */
    sceGuDisable(GU_DEPTH_TEST);
    sceGuEnable(GU_CLIP_PLANES);
    sceGuEnable(GU_BLEND);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    sceGuTexScale(8.0f, 8.0f);                       /* uv de 16 bits: 32768 = 8 → ×4096 = 1 */
    sceGuTexOffset(0.0f, 0.0f);
    for (int i = 0; i < MAX_INST; i++) {
        Inst *in = &g_inst[i];
        if (!in->on || in->front != front) continue;
        Var *v = &g_var[in->var];
        if (!v->file || in->frame < 0 || in->frame >= v->frames) continue;
        uint32_t off_table, maxraw, rec[3];
        memcpy(&off_table, v->file + 12, 4);
        memcpy(&maxraw, v->file + 20, 4);
        memcpy(rec, v->file + off_table + 12 * in->frame, 12);
        if (rec[0] + rec[1] > v->size || g_arena_used + rec[2] + 64 > g_arena_size) continue;
        uint8_t *dst = g_arena + g_arena_used;
        uLongf len = rec[2];
        if (uncompress(dst, &len, v->file + rec[0], rec[1]) != Z_OK || len != rec[2]) continue;
        g_arena_used += (rec[2] + 63) & ~63u;
        sceKernelDcacheWritebackRange(dst, rec[2]);
        sceGumMatrixMode(GU_MODEL);
        sceGumLoadIdentity();
        {
            ScePspFVector3 t = {in->x + g_draw_dx, SCREEN_H - (in->y + g_draw_dy), 0};   /* el mundo del efecto tiene y hacia arriba */
            float s = in->scale * FX_K * 8192.0f;              /* posición s16 (×4): 32768 = 8192 unidades */
            ScePspFVector3 sc = {s, s, s};
            sceGumTranslate(&t);
            sceGumScale(&sc);
        }
        sceGumUpdateMatrix();
        uint16_t ndraws;
        memcpy(&ndraws, dst, 2);
        uint32_t p = 4;
        for (int d = 0; d < ndraws && p + 8 <= rec[2]; d++) {
            uint8_t blend = dst[p], flags = dst[p + 1];
            uint16_t tex, nv;
            memcpy(&tex, dst + p + 2, 2);
            memcpy(&nv, dst + p + 4, 2);
            p += 8;
            if (p + 16u * nv > rec[2]) break;
            int ti = tex < v->ntex && tex < 24 ? v->tex[tex] : -1;
            if (tex != 0xffff && ti < 0) { p += 16u * nv; continue; }   /* textura que falta: no dibujar */
            set_blend(blend);
            if (ti >= 0) {
                sceGuEnable(GU_TEXTURE_2D);
                bind_tex(&g_tex[ti].map, flags);
            } else {
                sceGuDisable(GU_TEXTURE_2D);
            }
            if (nv >= 3) sceGuDrawArray(GU_TRIANGLES, FX_VTYPE, nv - nv % 3, 0, dst + p);
            p += 16u * nv;
        }
    }
    /* lo que espera el resto del dibujo (2D) */
    sceGuEnable(GU_TEXTURE_2D);
    sceGuTexScale(1.0f, 1.0f);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    fieldmap_bind(NULL, 0, 0);
}

/* Un .fbe por nombre (fx/<nombre>.fbe), fuera de battlefx.dat: la animación de invocación (GachaEffectScene).
 * Devuelve la instancia (o -1); loop = vuelve a empezar al acabar (la fase de «toca la pantalla»). */
int battlefx_play_named(const char *name, float x, float y, float scale, int front, int loop) {
    if (!g_var) {   /* modo ligero: sin battlefx.dat, solo los efectos por nombre (cabe en el menú) */
        g_nvar = 0;
        g_var = (Var *)calloc(BFX_EXTRA, sizeof(Var));
        if (!g_var) return -1;
    }
    int k = -1;
    for (int i = 0; i < BFX_EXTRA; i++) if (!strcmp(g_xnames[i], name)) { k = i; break; }
    if (k < 0)
        for (int i = 0; i < BFX_EXTRA; i++) if (!g_xnames[i][0] || (!g_var[g_nvar + i].refs && !g_var[g_nvar + i].file)) {
            k = i;
            g_var[g_nvar + i].missing = 0;
            snprintf(g_xnames[i], sizeof(g_xnames[i]), "%s", name);
            break;
        }
    if (k < 0) return -1;
    uint16_t index = (uint16_t)(g_nvar + k);
    g_clock++;
    Var *v = var_load(index);
    if (!v || !v->frames) return -1;
    {   /* el área de cuadros: lo que pida el cuadro más grande de este efecto (en peleas ya es ARENA_BYTES) */
        uint32_t maxraw;
        memcpy(&maxraw, v->file + 20, 4);
        uint32_t need = ((maxraw + 64 + 63) & ~63u) * 2;
        if (g_arena_size < need) {
            free(g_arena);
            g_arena = (uint8_t *)memalign(64, need);
            g_arena_size = g_arena ? need : 0;
            if (!g_arena) return -1;
        }
    }
    for (int i = 0; i < MAX_INST; i++) {
        if (g_inst[i].on) continue;
        Inst *in = &g_inst[i];
        memset(in, 0, sizeof(*in));
        in->on = 1;
        in->frame = -1;
        in->var = index;
        in->x = in->sx = in->tx = x;
        in->y = in->sy = in->ty = y;
        in->scale = scale;
        in->front = (uint8_t)front;
        in->loop = (uint8_t)loop;
        v->refs++;
        return i;
    }
    return -1;
}
int battlefx_inst_frame(int i) { return i >= 0 && i < MAX_INST && g_inst[i].on ? g_inst[i].frame : -1; }
void battlefx_inst_stop(int i) { if (i >= 0 && i < MAX_INST && g_inst[i].on) inst_end(&g_inst[i]); }
