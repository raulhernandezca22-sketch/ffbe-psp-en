#include "fieldmap.h"

#include <malloc.h>
#include <stdio.h>
#include <string.h>
#include <pspgu.h>
#include <pspkernel.h>
#include <zlib.h>

#include "render.h"

typedef struct { float u, v; uint32_t color; float x, y, z; } FmVertex;
#define FM_VTYPE (GU_TEXTURE_32BITF | GU_COLOR_8888 | GU_VERTEX_32BITF | GU_TRANSFORM_2D)

/* Lee un archivo entero en un búfer alineado a 64. Si empieza por 'FZL1' (u32 tamaño, luego zlib; ver
 * tools/fmp_link.py) lo descomprime: forzado por la PSP, los mapas ocupan ~6 veces menos en la memoria y se
 * leen antes (la Memory Stick es lenta). */
int fieldmap_err;   /* por qué falló el último fieldmap_load (para las pruebas) */

static uint8_t *read_file(const char *path, long *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) { fieldmap_err = 1; return 0; }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t head[8];
    if (size < 8 || fread(head, 1, 8, f) != 8) { fclose(f); return 0; }
    if (memcmp(head, "FZL1", 4) != 0) {
        uint8_t *buf = (uint8_t *)memalign(64, (size_t)size);
        if (!buf) { fclose(f); return 0; }
        memcpy(buf, head, 8);
        if (fread(buf + 8, 1, (size_t)size - 8, f) != (size_t)size - 8) { fclose(f); free(buf); return 0; }
        fclose(f);
        *out_size = size;
        return buf;
    }
    /* comprimido: se descomprime leyendo de a 32 KB, sin tener el archivo entero en memoria */
    uint32_t raw = (uint32_t)head[4] | (uint32_t)head[5] << 8 | (uint32_t)head[6] << 16 | (uint32_t)head[7] << 24;
    uint8_t *out = (uint8_t *)memalign(64, raw);
    static uint8_t chunk[131072];
    z_stream zs;
    memset(&zs, 0, sizeof(zs));
    if (!out) { fieldmap_err = 2; fclose(f); return 0; }
    if (inflateInit(&zs) != Z_OK) { fieldmap_err = 3; fclose(f); free(out); return 0; }
    zs.next_out = out;
    zs.avail_out = raw;
    int rc = Z_OK;
    while (rc == Z_OK) {
        if (!zs.avail_in) {
            size_t n = fread(chunk, 1, sizeof(chunk), f);
            if (!n) break;
            zs.next_in = chunk;
            zs.avail_in = (uInt)n;
        }
        rc = inflate(&zs, Z_NO_FLUSH);
    }
    inflateEnd(&zs);
    fclose(f);
    if (rc != Z_STREAM_END || zs.total_out != raw) { fieldmap_err = 300 + rc; free(out); return 0; }
    *out_size = (long)raw;
    return out;
}

int fieldmap_load(FieldMap *m, const char *path) {
    memset(m, 0, sizeof(*m));
    fieldmap_err = 0;
    long size = 0;
    m->data = read_file(path, &size);
    if (!m->data) return 0;
    sceKernelDcacheWritebackAll();
    if (memcmp(m->data, "FMP2", 4) != 0) { free(m->data); m->data = 0; return 0; }
    const uint32_t *h = (const uint32_t *)m->data;
    m->size = (uint32_t)size;
    m->version = h[1] & 0x7fffffffu;
    if (h[1] & 0x80000000u) {          /* hojas en maps/sb/<nombre>.fmi (fmp_link.py) */
        char fmi[256];
        const char *slash = strrchr(path, '/');
        int dl = slash ? (int)(slash - path) + 1 : 0;
        snprintf(fmi, sizeof(fmi), "%.*ssb/%.31s.fmi", dl, path, (const char *)(m->data + 64));
        long gs = 0;
        m->ext = read_file(fmi, &gs);
        if (!m->ext || gs < 16 || memcmp(m->ext, "FMI1", 4) != 0) {
            fieldmap_err += 1000;
            free(m->ext);
            free(m->data);
            memset(m, 0, sizeof(*m));
            return 0;
        }
        sceKernelDcacheWritebackAll();
    }
    m->nimg = h[2];
    m->nsub = h[3];
    m->images = (const FmImage *)(m->data + h[4]);
    m->sub_offs = (const uint32_t *)(m->data + h[5]);
    m->texts = m->data + h[6];
    m->ntext = h[7];
    m->tellers = m->data + h[8];
    m->nteller = h[9];
    if (h[12] && h[11] < m->size) {
        m->treasures = (const FmTreasure *)(m->data + h[11]);
        m->ntreasure = h[12];
    }
    m->start_sub = m->nsub ? (int)h[13] : -1;
    m->start_x = (int)(h[14] & 0xffff);
    m->start_y = (int)(h[14] >> 16);
    m->start_dir = (int)h[15];
    if (m->nsub && h[10] && h[10] + 16 <= m->size) {
        const uint32_t *x = (const uint32_t *)(m->data + h[10]);
        m->mission = x[0];
        m->nfield = x[1];
        m->nenc = x[2];
        m->nscen = x[3];
        m->fields = (const FmEncField *)(x + 4);
        m->enc = (const FmEncRow *)(m->fields + m->nfield);
        m->scen = (const FmScenRow *)(m->enc + m->nenc);
    }
    return 1;
}

const uint8_t *fieldmap_ptr(const FieldMap *m, uint32_t off) {
    return (off & 0x80000000u) ? m->ext + (off & 0x7fffffffu) : m->data + off;
}

void fieldmap_free(FieldMap *m) {
    free(m->ext);
    free(m->data);
    memset(m, 0, sizeof(*m));
}

int fieldmap_submap(const FieldMap *m, int index, FmSubmap *s) {
    if (index < 0 || (uint32_t)index >= m->nsub) return 0;
    const uint8_t *base = m->data + m->sub_offs[index];
    const FmSubmapHeader *h = (const FmSubmapHeader *)base;
    uint32_t n = (uint32_t)h->w * h->h;
    s->h = h;
    for (int l = 0; l < 5; l++) s->layers[l] = (const FmCell *)(base + h->layers_off) + l * n;
    s->hit = base + h->hit_off;
    s->enc = base + h->enc_off;
    s->objs = (const FmObject *)(base + h->obj_off);
    s->events = (const FmEvent *)(base + h->ev_off);
    s->pages = base + h->pages_off;
    return 1;
}

int fieldmap_find_submap(const FieldMap *m, uint32_t id) {
    for (uint32_t k = 0; k < m->nsub; k++)
        if (((const FmSubmapHeader *)(m->data + m->sub_offs[k]))->id == id) return (int)k;
    return -1;
}

static const char *lookup(const uint8_t *table, uint32_t n, uint32_t id) {
    const uint32_t *t = (const uint32_t *)table;
    int lo = 0, hi = (int)n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t k = t[mid * 2];
        if (k == id) return (const char *)(table + t[mid * 2 + 1]);
        if (k < id) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

const char *fieldmap_text(const FieldMap *m, uint32_t id) { return lookup(m->texts, m->ntext, id); }
const char *fieldmap_teller(const FieldMap *m, uint32_t id) { return lookup(m->tellers, m->nteller, id); }

static uint32_t page_size(const FmPage *p) {
    uint32_t sz = 32 + p->nconds * 8u + p->nlabels * 2u + p->script_len;
    return (sz + 3u) & ~3u;
}

const FmPage *fieldmap_page(const FmSubmap *s, const FmEvent *e, int k) {
    if (k < 0 || k >= e->npages) return 0;
    const uint8_t *p = s->pages + e->page_off;
    for (int i = 0; i < k; i++) p += page_size((const FmPage *)p);
    return (const FmPage *)p;
}

const uint8_t *fieldmap_page_script(const FmPage *p) {
    return (const uint8_t *)p + 32 + p->nconds * 8u + p->nlabels * 2u;
}

int fieldmap_walkable(const FmSubmap *s, int cx, int cy) {
    if (cx < 0 || cy < 0 || cx >= s->h->w || cy >= s->h->h) return 0;
    return !s->hit[cy * s->h->w + cx];
}

/* ¿hay alguna baldosa dibujada en la celda? (fuera del mapa o vacía en todas las capas = no) */
int fieldmap_has_tile(const FmSubmap *s, int cx, int cy) {
    if (cx < 0 || cy < 0 || cx >= s->h->w || cy >= s->h->h) return 0;
    for (int l = 0; l < 5; l++) if (s->layers[l][cy * s->h->w + cx].img != 255) return 1;
    return 0;
}

/* ---- dibujo ---- */

static int g_bound = -1;
static const FieldMap *g_bound_map;
static const FieldMap *g_ext_map;          /* hoja enlazada por fieldmap_bind (efectos) */
static int g_ext_img = -1, g_ext_lin = -1;

static void bind_image(const FieldMap *m, int img) {
    if (g_bound == img && g_bound_map == m) return;
    g_ext_map = 0;
    const FmImage *im = &m->images[img];
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, fieldmap_ptr(m, im->pal_off));
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuTexImage(0, im->tw, im->th, im->tw, fieldmap_ptr(m, im->pix_off));
    sceGuTexFilter(GU_NEAREST, GU_NEAREST);
    sceGuTexFlush();
    g_bound = img;
    g_bound_map = m;
}

/* Para otros módulos (efectos de mapa): enlaza una hoja con filtro bilineal o no; m = 0 solo olvida la
 * textura enlazada (la siguiente baldosa vuelve a enlazar la suya). */
void fieldmap_bind(const FieldMap *m, int img, int linear) {
    if (!m) { g_ext_map = 0; g_ext_img = -1; g_bound = -1; return; }
    if (g_bound == -1 && g_ext_map == m && g_ext_img == img && g_ext_lin == linear) return;
    if (img < 0 || (uint32_t)img >= m->nimg) return;
    const FmImage *im = &m->images[img];
    sceGuClutMode(GU_PSM_8888, 0, 0xff, 0);
    sceGuClutLoad(256 / 8, fieldmap_ptr(m, im->pal_off));
    sceGuTexMode(GU_PSM_T8, 0, 0, 1);
    sceGuTexImage(0, im->tw, im->th, im->tw, fieldmap_ptr(m, im->pix_off));
    sceGuTexFilter(linear ? GU_LINEAR : GU_NEAREST, linear ? GU_LINEAR : GU_NEAREST);
    sceGuTexWrap(GU_CLAMP, GU_CLAMP);
    sceGuTexFlush();
    g_bound = -1;
    g_ext_map = m;
    g_ext_img = img;
    g_ext_lin = linear;
}

void (*fieldmap_fx_hook)(int zmax);

/* Una capa de baldosas: una pasada por imagen para no cambiar de textura por baldosa. */
float fm_view = FM_SCALE;

static void draw_layer(const FieldMap *m, const FmSubmap *s, const FmCell *cells, float cam_x, float cam_y) {
    const int W = s->h->w, H = s->h->h;
    const float T = FM_TILE * FM_SCALE;     /* en la textura */
    const float TS = FM_TILE * fm_view;     /* en pantalla */
    int x0 = (int)(cam_x / FM_TILE), y0 = (int)(cam_y / FM_TILE);
    int x1 = (int)((cam_x + SCREEN_W / fm_view) / FM_TILE) + 1;
    int y1 = (int)((cam_y + SCREEN_H / fm_view) / FM_TILE) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W) x1 = W;
    if (y1 > H) y1 = H;
    if (x0 >= x1 || y0 >= y1) return;

    uint8_t used[256];
    memset(used, 0, sizeof(used));
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            uint8_t img = cells[y * W + x].img;
            if (img != 255 && img < m->nimg && m->images[img].tw) used[img] = 1;
        }
    float ox = -cam_x * fm_view, oy = -cam_y * fm_view;
    ox = (float)(int)ox;
    oy = (float)(int)oy;
    for (int img = 0; img < (int)m->nimg; img++) {
        if (!used[img]) continue;
        const FmImage *im = &m->images[img];
        int cols = (int)((im->full_w ? im->full_w : im->w) / T + 0.5f);
        if (cols < 1) cols = 1;
        if (im->slice_h) {               /* hoja partida en tiras (rara): baldosa por baldosa */
            for (int y = y0; y < y1; y++)
                for (int x = x0; x < x1; x++) {
                    const FmCell *c = &cells[y * W + x];
                    if (c->img != img) continue;
                    fieldmap_draw_sprite(m, img, (float)(c->chip % cols) * FM_TILE, (float)(c->chip / cols) * FM_TILE,
                                         FM_TILE, FM_TILE, ox + x * TS, oy + y * TS, 0);
                }
            continue;
        }
        int count = 0;
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++)
                if (cells[y * W + x].img == img) count++;
        FmVertex *v = (FmVertex *)sceGuGetMemory((unsigned)count * 2 * sizeof(FmVertex));
        int k = 0;
        for (int y = y0; y < y1; y++)
            for (int x = x0; x < x1; x++) {
                const FmCell *c = &cells[y * W + x];
                if (c->img != img) continue;
                float u = (float)(c->chip % cols) * T, vv = (float)(c->chip / cols) * T;
                /* bordes redondeados por separado: sin huecos entre baldosas a cualquier escala */
                float sx = (float)(int)(ox + x * TS), sy = (float)(int)(oy + y * TS);
                float ex = (float)(int)(ox + (x + 1) * TS), ey = (float)(int)(oy + (y + 1) * TS);
                v[k].u = u; v[k].v = vv; v[k].color = 0xffffffff; v[k].x = sx; v[k].y = sy; v[k].z = 0;
                k++;
                v[k].u = u + T; v[k].v = vv + T; v[k].color = 0xffffffff; v[k].x = ex; v[k].y = ey; v[k].z = 0;
                k++;
            }
        bind_image(m, img);
        sceGuDrawArray(GU_SPRITES, FM_VTYPE, k, 0, v);
    }
}

static void draw_objects(const FieldMap *m, const FmSubmap *s, int layer, float cam_x, float cam_y) {
    for (uint32_t i = 0; i < s->h->nobj; i++) {
        const FmObject *o = &s->objs[i];
        if (!o->disp || o->layer != layer || o->img < 0 || o->img >= (int)m->nimg) continue;
        const FmImage *im = &m->images[o->img];
        if (!im->tw) continue;
        float sc = o->scale / 100.0f;
        float sx = (o->x - cam_x) * fm_view, sy = (o->y - cam_y) * fm_view;
        float w = o->w * sc * fm_view, h = o->h * sc * fm_view;
        if (sx > SCREEN_W || sy > SCREEN_H || sx + w < 0 || sy + h < 0) continue;
        if (im->slice_h) {
            fieldmap_draw_sprite(m, o->img, o->img_x, o->img_y, o->w, o->h, sx, sy, o->rev);
            continue;
        }
        float u0 = o->img_x * FM_SCALE, v0 = o->img_y * FM_SCALE;
        float u1 = u0 + o->w * FM_SCALE, v1 = v0 + o->h * FM_SCALE;
        if (o->rev) { float t = u0; u0 = u1; u1 = t; }
        FmVertex *v = (FmVertex *)sceGuGetMemory(2 * sizeof(FmVertex));
        v[0].u = u0; v[0].v = v0; v[0].color = 0xffffffff; v[0].x = (float)(int)sx; v[0].y = (float)(int)sy; v[0].z = 0;
        v[1].u = u1; v[1].v = v1; v[1].color = 0xffffffff; v[1].x = (float)(int)sx + w; v[1].y = (float)(int)sy + h; v[1].z = 0;
        bind_image(m, o->img);
        sceGuDrawArray(GU_SPRITES, FM_VTYPE, 2, 0, v);
    }
}

void fieldmap_draw(const FieldMap *m, const FmSubmap *s, float cam_x, float cam_y,
                   void (*draw_chars)(void *), void *ctx) {
    g_bound = -1;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    /* GameLayer: base 2; capa L en 3L+11 y sus objetos en 3L+12; personajes en 18 */
    /* efectos 0x55 (mapfx): z 3..10 sobre la base, 12..13 tras la capa 0, 15..16 tras la 1, 18..19 tras
     * los personajes, 21..22 encima de todo */
    static const int fx_z[4] = {13, 16, 19, 22};
    draw_layer(m, s, s->layers[0], cam_x, cam_y);
    if (fieldmap_fx_hook) { fieldmap_fx_hook(10); g_bound = -1; }
    for (int l = 0; l < 4; l++) {
        draw_layer(m, s, s->layers[l + 1], cam_x, cam_y);
        draw_objects(m, s, l, cam_x, cam_y);
        if (l == 2 && draw_chars) {
            draw_chars(ctx);
            g_bound = -1;
            sceGuEnable(GU_TEXTURE_2D);
            sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        }
        if (fieldmap_fx_hook) {
            fieldmap_fx_hook(fx_z[l]);
            g_bound = -1;
            sceGuEnable(GU_TEXTURE_2D);
            sceGuEnable(GU_BLEND);
            sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
        }
    }
    sceGuDisable(GU_TEXTURE_2D);
}

void fieldmap_draw_sprite(const FieldMap *m, int img, float u, float v, float w, float h,
                          float sx, float sy, int flip) {
    if (img < 0 || (uint32_t)img >= m->nimg || !m->images[img].tw) return;
    float u0 = u * FM_SCALE, v0 = v * FM_SCALE, u1 = (u + w) * FM_SCALE, v1 = (v + h) * FM_SCALE;
    /* hojas partidas: pasar al trozo (por filas) que tiene esta u y esta v */
    if (m->images[img].slice_h) {
        const FmImage *im = &m->images[img];
        /* a lo ancho los trozos miden 512 y empiezan cada slice_w (256): se solapan */
        int sw = im->slice_w, ncols = 1;
        while (sw && (ncols - 1) * sw + 512 < im->full_w) ncols++;
        int row = (int)(v0 / im->slice_h), col = sw ? (int)(u0 / sw) : 0;
        if (col > ncols - 1) col = ncols - 1;
        v0 -= row * im->slice_h; v1 -= row * im->slice_h;
        if (sw) { u0 -= col * sw; u1 -= col * sw; }
        for (int n = row * ncols + col; n > 0 && m->images[img].next != 0xffff; n--) img = m->images[img].next;
    }
    if (flip) { float t = u0; u0 = u1; u1 = t; }
    FmVertex *vx = (FmVertex *)sceGuGetMemory(2 * sizeof(FmVertex));
    float x = (float)(int)sx, y = (float)(int)sy;
    vx[0].u = u0; vx[0].v = v0; vx[0].color = 0xffffffff; vx[0].x = x; vx[0].y = y; vx[0].z = 0;
    vx[1].u = u1; vx[1].v = v1; vx[1].color = 0xffffffff; vx[1].x = x + w * fm_view; vx[1].y = y + h * fm_view; vx[1].z = 0;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    g_bound = -1;          /* pudo haber texto u otra textura entre medias */
    bind_image(m, img);
    sceGuDrawArray(GU_SPRITES, FM_VTYPE, 2, 0, vx);
}

void fieldmap_draw_image(const FieldMap *m, int img, float sx, float sy, float dw, float dh, uint32_t color) {
    if (img < 0 || (uint32_t)img >= m->nimg || !m->images[img].tw) return;
    const FmImage *im = &m->images[img];
    FmVertex *vx = (FmVertex *)sceGuGetMemory(2 * sizeof(FmVertex));
    vx[0].u = 0; vx[0].v = 0; vx[0].color = color; vx[0].x = sx; vx[0].y = sy; vx[0].z = 0;
    vx[1].u = im->w; vx[1].v = im->h; vx[1].color = color; vx[1].x = sx + dw; vx[1].y = sy + dh; vx[1].z = 0;
    sceGuEnable(GU_TEXTURE_2D);
    sceGuEnable(GU_BLEND);
    sceGuBlendFunc(GU_ADD, GU_SRC_ALPHA, GU_ONE_MINUS_SRC_ALPHA, 0, 0);
    sceGuTexFunc(GU_TFX_MODULATE, GU_TCC_RGBA);
    fieldmap_bind(m, img, 1);
    sceGuDrawArray(GU_SPRITES, FM_VTYPE, 2, 0, vx);
    fieldmap_bind(0, -1, 0);
}

const FmPage *fieldmap_active_page(const FmSubmap *s, const FmEvent *e, const uint8_t *switches, int nsw) {
    /* la última página cuyas condiciones (interruptor, encendido) se cumplen */
    for (int k = e->npages - 1; k >= 0; k--) {
        const FmPage *p = fieldmap_page(s, e, k);
        const int32_t *c = (const int32_t *)((const uint8_t *)p + 32);
        int ok = 1;
        for (int i = 0; i < p->nconds && ok; i++) {
            int sw = c[i * 2], want = c[i * 2 + 1];
            int on = (switches && sw >= 0 && sw < nsw) ? switches[sw] : 0;
            if (on != want) ok = 0;
        }
        if (ok) return p;
    }
    return 0;
}
