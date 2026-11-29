/* Mapa de World of Visions: ver rmmap.h. */
#include "rmmap.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static RmDungeon *g_d;
static RmPos *g_m;
static uint32_t g_nd, g_nm;

int rmmap_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    int ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FRM1", 4) && fread(&g_nd, 4, 1, f) == 1 &&
             fread(&g_nm, 4, 1, f) == 1 && g_nd < 4096 && g_nm < 65536;
    if (ok) {
        g_d = calloc(g_nd ? g_nd : 1, sizeof(RmDungeon));
        g_m = calloc(g_nm ? g_nm : 1, sizeof(RmPos));
        ok = g_d && g_m && fread(g_d, sizeof(RmDungeon), g_nd, f) == g_nd && fread(g_m, sizeof(RmPos), g_nm, f) == g_nm;
    }
    fclose(f);
    if (!ok) { free(g_d); free(g_m); g_d = NULL; g_m = NULL; g_nd = g_nm = 0; }
    return ok;
}

const RmDungeon *rmmap_dungeon(uint32_t id) {
    for (uint32_t i = 0; i < g_nd; i++) if (g_d[i].id == id) return &g_d[i];
    return NULL;
}

const RmPos *rmmap_mission(uint32_t mission) {
    for (uint32_t i = 0; i < g_nm; i++) if (g_m[i].mission == mission) return &g_m[i];
    return NULL;
}
