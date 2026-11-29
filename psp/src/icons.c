/* Iconos: ver icons.h.  Los archivos de 64 iconos se cargan al pedirlos (caché de 16 por juego de iconos).
 * Forzado por la PSP (la Memory Stick es lenta): como mucho 2 archivos nuevos por cuadro, y nunca se saca de la
 * caché uno que ya se dibujó en este cuadro; lo que falta sale en los cuadros siguientes en vez de trabar la
 * pantalla. */
#include "icons.h"
#include "fieldmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id; uint16_t slot, pad; } IconId;
#define CACHE 16
#define LOADS_PER_FRAME 2
typedef struct {
    const char *dir;            /* "icons" (habilidades, objetos…) o "units" (unit_icon de cada unidad) */
    IconId *ids;
    uint32_t n;
    FieldMap cache[CACHE];
    int group[CACHE];
    unsigned used[CACHE], clock, seen[CACHE];
} IconSet;
static IconSet g_sets[2] = {{"icons"}, {"units"}};
static unsigned g_frame = 1;
static int g_loads;

void icons_new_frame(void) { g_frame++; g_loads = 0; }
static char g_base[256];

static int set_load(IconSet *s) {
    char path[320];
    snprintf(path, sizeof(path), "%sui/%s.dat", g_base, s->dir);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t nicons;
    int ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FIC1", 4) && fread(&s->n, 4, 1, f) == 1 &&
             fread(&nicons, 4, 1, f) == 1 && s->n < 200000;
    if (ok) {
        s->ids = malloc(s->n * sizeof(IconId));
        ok = s->ids && fread(s->ids, sizeof(IconId), s->n, f) == s->n;
    }
    fclose(f);
    if (!ok) { free(s->ids); s->ids = NULL; s->n = 0; }
    return ok;
}

int icons_load(const char *base) {
    snprintf(g_base, sizeof(g_base), "%s", base);
    for (int i = 0; i < 2; i++)
        for (int k = 0; k < CACHE; k++) g_sets[i].group[k] = -1;
    set_load(&g_sets[1]);
    return set_load(&g_sets[0]);
}

static int slot_of(const IconSet *s, uint32_t id) {
    int lo = 0, hi = (int)s->n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (s->ids[m].id == id) return s->ids[m].slot;
        if (s->ids[m].id < id) lo = m + 1; else hi = m - 1;
    }
    return -1;
}

int icon_has(uint32_t id) { return slot_of(&g_sets[0], id) >= 0; }

static FieldMap *group_map(IconSet *s, int g) {
    int free_k = -1;
    for (int k = 0; k < CACHE; k++) {
        if (s->group[k] == g) {
            s->used[k] = ++s->clock;
            s->seen[k] = g_frame;
            return s->cache[k].data ? &s->cache[k] : NULL;
        }
        if (s->seen[k] != g_frame && (free_k < 0 || s->group[k] < 0 || (s->group[free_k] >= 0 && s->used[k] < s->used[free_k])))
            free_k = k;
    }
    if (free_k < 0 || g_loads >= LOADS_PER_FRAME) return NULL;   /* en el siguiente cuadro */
    g_loads++;
    fieldmap_free(&s->cache[free_k]);
    char path[320];
    snprintf(path, sizeof(path), "%sui/%s/g%03d.fmp", g_base, s->dir, g);
    s->group[free_k] = g;
    s->used[free_k] = ++s->clock;
    s->seen[free_k] = g_frame;
    if (!fieldmap_load(&s->cache[free_k], path)) return NULL;
    return &s->cache[free_k];
}

static const FieldMap *find(IconSet *s, uint32_t id, int *img) {
    int k = slot_of(s, id);
    if (k < 0) return NULL;
    *img = k % 64;
    FieldMap *m = group_map(s, k / 64);
    return m && *img < (int)m->nimg ? m : NULL;
}

int icon_draw(uint32_t id, float x, float y, float size, uint32_t color) {
    int img;
    const FieldMap *m = find(&g_sets[0], id, &img);
    if (!m) return 0;
    fieldmap_draw_image(m, img, x, y, size, size, color);
    return 1;
}

int unit_icon_draw(uint32_t unit, float x, float y, float scale, uint32_t color) {
    int img;
    const FieldMap *m = find(&g_sets[1], unit, &img);
    if (!m) return 0;
    const FmImage *im = &m->images[img];
    fieldmap_draw_image(m, img, x, y, im->w * scale, im->h * scale, color);
    return 1;
}
