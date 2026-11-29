/* Mapas de la historia: ver areamap.h. */
#include "areamap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id; uint8_t plate, pad[3]; } AmMission;

static uint32_t g_n[6];
static AmWorld *g_w;
static AmPlace *g_l, *g_a;
static AmNode *g_nd;
static AmPoint *g_p;
static AmMission *g_m;

int am_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    int ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FAM1", 4) && fread(g_n, 4, 6, f) == 6;
    void **dst[6] = {(void **)&g_w, (void **)&g_l, (void **)&g_a, (void **)&g_nd, (void **)&g_p, (void **)&g_m};
    size_t sz[6] = {sizeof(AmWorld), sizeof(AmPlace), sizeof(AmPlace), sizeof(AmNode), sizeof(AmPoint), sizeof(AmMission)};
    for (int i = 0; i < 6 && ok; i++) {
        if (g_n[i] > 100000) { ok = 0; break; }
        *dst[i] = calloc(g_n[i] ? g_n[i] : 1, sz[i]);
        ok = *dst[i] && fread(*dst[i], sz[i], g_n[i], f) == g_n[i];
    }
    fclose(f);
    if (!ok) memset(g_n, 0, sizeof(g_n));
    return ok;
}

const AmWorld *am_world(uint32_t id) {
    for (uint32_t i = 0; i < g_n[0]; i++) if (g_w[i].id == id) return &g_w[i];
    return NULL;
}
const AmPlace *am_land(uint32_t id) {
    for (uint32_t i = 0; i < g_n[1]; i++) if (g_l[i].id == id) return &g_l[i];
    return NULL;
}
const AmPlace *am_area(uint32_t id) {
    for (uint32_t i = 0; i < g_n[2]; i++) if (g_a[i].id == id) return &g_a[i];
    return NULL;
}
int am_land_count(void) { return (int)g_n[1]; }
const AmPlace *am_land_at(int i) { return &g_l[i]; }
int am_node_count(void) { return (int)g_n[3]; }
const AmNode *am_node_at(int i) { return &g_nd[i]; }
const AmPoint *am_points(void) { return g_p; }
int am_mission_plate(uint32_t mission) {
    int lo = 0, hi = (int)g_n[5];   /* van por id */
    while (lo < hi) {
        int mid = (lo + hi) / 2;
        if (g_m[mid].id < mission) lo = mid + 1; else hi = mid;
    }
    return lo < (int)g_n[5] && g_m[lo].id == mission ? g_m[lo].plate : 0;
}
