#include "box.h"

#include <stdlib.h>
#include <string.h>

#define BOX_MAXB 5
#define BOX_MAXE 64
typedef struct {
    uint32_t banner, item, amount;
    int nbox;
    int n[BOX_MAXB];
    const BoxEntry *e[BOX_MAXB];
} BoxBanner;
typedef struct {
    uint32_t banner;
    uint8_t index, pad[3];
    uint16_t drawn[BOX_MAXB][BOX_MAXE];
} BoxState;                     /* 648 B */

static uint8_t *g_raw;
static BoxBanner *g_bb;
static int g_nbb;
static BoxState *g_st;
static int g_nst;

int box_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    g_raw = (uint8_t *)malloc((size_t)size + 4);
    if (!g_raw || fread(g_raw, 1, (size_t)size, f) != (size_t)size || memcmp(g_raw, "FBX1", 4)) {
        fclose(f);
        free(g_raw);
        g_raw = 0;
        return 0;
    }
    fclose(f);
    uint32_t n;
    memcpy(&n, g_raw + 4, 4);
    g_bb = (BoxBanner *)calloc(n + 1, sizeof(BoxBanner));
    g_st = (BoxState *)calloc(n + 1, sizeof(BoxState));
    if (!g_bb || !g_st) return 0;
    const uint8_t *p = g_raw + 8, *end = g_raw + size;
    for (uint32_t i = 0; i < n && p + 16 <= end; i++) {
        BoxBanner *b = &g_bb[g_nbb];
        memcpy(&b->banner, p, 4);
        memcpy(&b->item, p + 4, 4);
        memcpy(&b->amount, p + 8, 4);
        b->nbox = p[12] < BOX_MAXB ? p[12] : BOX_MAXB;
        int nb = p[12];
        p += 16;
        for (int k = 0; k < nb && p + 4 <= end; k++) {
            uint16_t ne;
            memcpy(&ne, p, 2);
            p += 4;
            if (k < BOX_MAXB) {
                b->n[k] = ne < BOX_MAXE ? ne : BOX_MAXE;
                b->e[k] = (const BoxEntry *)p;
            }
            p += (size_t)ne * sizeof(BoxEntry);
        }
        g_st[g_nbb].banner = b->banner;
        g_nbb++;
    }
    g_nst = g_nbb;
    return g_nbb;
}

static int find(uint32_t banner) {
    for (int i = 0; i < g_nbb; i++) if (g_bb[i].banner == banner) return i;
    return -1;
}
int box_has(uint32_t banner) { return find(banner) >= 0; }
int box_index(uint32_t banner) { int i = find(banner); return i < 0 ? 0 : g_st[i].index; }
int box_count(uint32_t banner) { int i = find(banner); return i < 0 ? 0 : g_bb[i].nbox; }
int box_entries(uint32_t banner, int box, const BoxEntry **out) {
    int i = find(banner);
    if (i < 0 || box < 0 || box >= g_bb[i].nbox) return 0;
    *out = g_bb[i].e[box];
    return g_bb[i].n[box];
}
int box_drawn(uint32_t banner, int box, int entry) {
    int i = find(banner);
    return i < 0 || box < 0 || box >= BOX_MAXB || entry < 0 || entry >= BOX_MAXE ? 0 : g_st[i].drawn[box][entry];
}
void box_cost(uint32_t banner, uint32_t *item, uint32_t *amount) {
    int i = find(banner);
    *item = i < 0 ? 0 : g_bb[i].item;
    *amount = i < 0 ? 0 : g_bb[i].amount;
}
int box_left(uint32_t banner) {
    int i = find(banner);
    if (i < 0) return 0;
    int k = g_st[i].index, left = 0;
    if (k >= g_bb[i].nbox) return 0;
    for (int e = 0; e < g_bb[i].n[k]; e++) left += g_bb[i].e[k][e].copies - g_st[i].drawn[k][e];
    return left;
}
int box_can_next(uint32_t banner) {   /* next_box: sin destacados pendientes */
    int i = find(banner);
    if (i < 0) return 0;
    int k = g_st[i].index;
    if (k >= g_bb[i].nbox) return 0;
    for (int e = 0; e < g_bb[i].n[k]; e++)
        if (g_bb[i].e[k][e].featured && g_st[i].drawn[k][e] < g_bb[i].e[k][e].copies) return 0;
    return 1;
}
int box_next(uint32_t banner) {
    int i = find(banner);
    if (i < 0 || !box_can_next(banner)) return 0;
    g_st[i].index++;
    return 1;
}
int box_draw(uint32_t banner, int n, int *out, int max) {   /* roll: sin reponer, por copias que quedan */
    int i = find(banner), got = 0;
    if (i < 0) return 0;
    int k = g_st[i].index;
    if (k >= g_bb[i].nbox) return 0;
    while (got < n && got < max) {
        int total = box_left(banner);
        if (total <= 0) break;
        int pick = rand() % total, e;
        for (e = 0; e < g_bb[i].n[k]; e++) {
            pick -= g_bb[i].e[k][e].copies - g_st[i].drawn[k][e];
            if (pick < 0) break;
        }
        if (e >= g_bb[i].n[k]) break;
        g_st[i].drawn[k][e]++;
        out[got++] = e;
    }
    return got;
}

void box_write(FILE *f) {
    uint32_t n = 0;
    for (int i = 0; i < g_nst; i++) {
        int any = g_st[i].index != 0;
        for (int k = 0; k < BOX_MAXB && !any; k++)
            for (int e = 0; e < BOX_MAXE && !any; e++) any = g_st[i].drawn[k][e] != 0;
        n += any;
    }
    fwrite("BOX1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    for (int i = 0; i < g_nst; i++) {
        int any = g_st[i].index != 0;
        for (int k = 0; k < BOX_MAXB && !any; k++)
            for (int e = 0; e < BOX_MAXE && !any; e++) any = g_st[i].drawn[k][e] != 0;
        if (any) fwrite(&g_st[i], sizeof(BoxState), 1, f);
    }
}

void box_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4 || memcmp(m, "BOX1", 4) || fread(&n, 4, 1, f) != 1 || n > 1024) return;
    for (uint32_t j = 0; j < n; j++) {
        BoxState s;
        if (fread(&s, sizeof(s), 1, f) != 1) return;
        int i = find(s.banner);
        if (i >= 0) g_st[i] = s;
    }
}
