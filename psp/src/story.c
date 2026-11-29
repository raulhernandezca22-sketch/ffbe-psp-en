#include "story.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static StoryScene *g_sc;
static uint32_t g_nsc;
typedef struct { uint32_t mission, sw; } Pair;
static Pair *g_by_sw;      /* ordenado por interruptor */
static uint32_t g_npair;

static int cmp_sw(const void *a, const void *b) {
    const Pair *x = a, *y = b;
    return x->sw < y->sw ? -1 : x->sw > y->sw;
}

int story_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t n[2];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "FST1", 4) || fread(n, 4, 2, f) != 2) { fclose(f); return 0; }
    g_sc = malloc(sizeof(StoryScene) * n[0]);
    g_by_sw = malloc(sizeof(Pair) * n[1]);
    if (!g_sc || !g_by_sw || fread(g_sc, sizeof(StoryScene), n[0], f) != n[0] ||
        fread(g_by_sw, sizeof(Pair), n[1], f) != n[1]) {
        free(g_sc); free(g_by_sw); g_sc = 0; g_by_sw = 0; fclose(f); return 0;
    }
    fclose(f);
    g_nsc = n[0];
    g_npair = n[1];
    qsort(g_by_sw, g_npair, sizeof(Pair), cmp_sw);
    return 1;
}

int story_mission_switch(uint32_t sw, int (*cleared)(uint32_t mission_id)) {
    if (!g_npair) return 0;
    uint32_t lo = 0, hi = g_npair;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_by_sw[m].sw < sw) lo = m + 1; else hi = m; }
    for (uint32_t i = lo; i < g_npair && g_by_sw[i].sw == sw; i++)
        if (cleared(g_by_sw[i].mission)) return 1;
    return 0;
}

const StoryScene *story_find(int kind, uint32_t target, int timing, int (*sw)(uint32_t id), void (*set)(uint32_t id)) {
    for (uint32_t i = 0; i < g_nsc; i++) {
        const StoryScene *s = &g_sc[i];
        if (s->kind != kind || s->target != target || s->timing != timing) continue;
        if (s->need && !sw(s->need)) continue;          /* juA0Z4m7: interruptor que pide */
        if (s->sets && sw(s->sets)) continue;           /* dIPkNn61 ya puesto: ya se vio */
        if (s->flags & STORY_NO_SCENE) {                /* el repo no trae la escena: cuenta como vista */
            if (s->sets && set) set(s->sets);
            continue;
        }
        return s;
    }
    return 0;
}

void story_catch_up(int (*cleared)(uint32_t mission_id), int (*sw)(uint32_t id), void (*set)(uint32_t id)) {
    for (int changed = 1, pass = 0; changed && pass < 8; pass++) {
        changed = 0;
        for (uint32_t i = 0; i < g_nsc; i++) {
            const StoryScene *s = &g_sc[i];
            if (!(s->flags & STORY_NO_SCENE) || s->kind != STORY_MISSION || s->timing != 2 || !s->sets) continue;
            if (sw(s->sets) || !cleared(s->target) || (s->need && !sw(s->need))) continue;
            set(s->sets);
            changed = 1;
        }
    }
}
