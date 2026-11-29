#include "gates.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id, dungeon, open, hide; } GateMission;
typedef struct { uint32_t id, expr[4]; } GateDungeon;
typedef struct { uint32_t id; uint8_t groups, tile; uint16_t nalias; uint32_t first; } GateArea;

static uint8_t *g_data;
static const GateMission *g_mis;
static const GateDungeon *g_dun, *g_town;
static const uint8_t *g_pool;
static uint32_t g_nmis, g_ndun, g_npool, g_ntown, g_narea, g_nalias;
static GateArea *g_area;
static uint32_t *g_alias;

int gates_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint32_t h[5];
    if (fread(h, 4, 5, f) != 5 || memcmp(h, "FGT3", 4)) { fclose(f); return 0; }
    size_t head = (size_t)h[1] * sizeof(GateMission) + ((size_t)h[2] + h[4]) * sizeof(GateDungeon);
    size_t size = head + h[3];
    g_data = malloc(size);
    if (!g_data || fread(g_data, 1, head, f) != head ||
        fread(&g_narea, 4, 1, f) != 1 || !(g_area = malloc(sizeof(GateArea) * (g_narea + 1))) ||
        fread(g_area, sizeof(GateArea), g_narea, f) != g_narea ||
        fread(&g_nalias, 4, 1, f) != 1 || !(g_alias = malloc(4 * (g_nalias + 1))) ||
        fread(g_alias, 4, g_nalias, f) != g_nalias || fread(g_data + head, 1, h[3], f) != h[3]) {
        free(g_data); free(g_area); free(g_alias); g_data = 0; g_area = 0; g_alias = 0; g_narea = g_nalias = 0;
        fclose(f);
        return 0;
    }
    fclose(f);
    g_nmis = h[1];
    g_ndun = h[2];
    g_npool = h[3];
    g_ntown = h[4];
    g_mis = (const GateMission *)g_data;
    g_dun = (const GateDungeon *)(g_mis + g_nmis);
    g_town = g_dun + g_ndun;
    g_pool = (const uint8_t *)(g_town + g_ntown);
    return 1;
}

/* el interruptor del cliente (0x1d8c2dc): "" falso, "0" verdadero, a|b alguno, a,b todos */
static int eval(uint32_t off, int (*sw)(uint32_t)) {
    if (off + 4 > g_npool) return 0;
    const uint8_t *e = g_pool + off;
    int kind = e[0], n = e[1];
    const uint8_t *ids = e + 4;
    if (kind == 0) return 0;
    if (kind == 1) return 1;
    for (int i = 0; i < n; i++) {
        uint32_t id;
        memcpy(&id, ids + 4 * i, 4);
        int on = sw(id);
        if (kind == 3 && on) return 1;
        if (kind == 2 && !on) return 0;
    }
    return kind == 2;
}

/* mazmorra o pueblo: su interruptor y los de su área, tierra y mundo */
static int chain_open(const GateDungeon *t, uint32_t n, uint32_t id, int (*sw)(uint32_t)) {
    uint32_t lo = 0, hi = n;
    while (lo < hi) { uint32_t k = (lo + hi) / 2; if (t[k].id < id) lo = k + 1; else hi = k; }
    if (lo >= n || t[lo].id != id) return 1;
    for (int i = 0; i < 4; i++) if (!eval(t[lo].expr[i], sw)) return 0;
    return 1;
}

int gate_mission_visible(uint32_t mission_id, int (*sw)(uint32_t)) {
    if (!g_data) return 1;
    uint32_t lo = 0, hi = g_nmis;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_mis[m].id < mission_id) lo = m + 1; else hi = m; }
    if (lo >= g_nmis || g_mis[lo].id != mission_id) return 1;
    const GateMission *m = &g_mis[lo];
    if (m->dungeon & 0x80000000u) return 0;      /* con horario y sin fila de SpDungeonCondMst */
    if (!eval(m->open, sw) || eval(m->hide, sw)) return 0;
    return chain_open(g_dun, g_ndun, m->dungeon, sw);
}

int gate_town_open(uint32_t town_id, int (*sw)(uint32_t)) {
    if (!g_data) return -1;
    return chain_open(g_town, g_ntown, town_id, sw);
}

int gate_area(uint32_t area_id, int *groups, const uint32_t **aliases, int *nalias) {
    uint32_t lo = 0, hi = g_narea;
    while (lo < hi) { uint32_t k = (lo + hi) / 2; if (g_area[k].id < area_id) lo = k + 1; else hi = k; }
    if (lo >= g_narea || g_area[lo].id != area_id) return -1;
    const GateArea *a = &g_area[lo];
    if (groups) *groups = a->groups;
    if (aliases) *aliases = a->first < g_nalias ? g_alias + a->first : g_alias;
    if (nalias) *nalias = a->first + a->nalias <= g_nalias ? a->nalias : 0;
    return a->tile;
}
