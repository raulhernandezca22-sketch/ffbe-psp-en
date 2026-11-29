#include "espers.h"
#include "modes.h"

#include <stdlib.h>
#include <string.h>

#include "missions.h"

typedef char check_rank[sizeof(EsperRank) == 60 ? 1 : -1];
typedef char check_esper[sizeof(EsperRecord) == 224 ? 1 : -1];
#define MAX_LEVEL 130
typedef struct { uint16_t max_level, curve; uint8_t pct[MAX_LEVEL + 1]; uint8_t pad[136 - 4 - MAX_LEVEL - 1]; } Curve;
typedef struct { uint16_t pattern, pad; uint32_t exp[MAX_LEVEL + 1]; } ExpTable;

static EsperRecord *g_espers;
static Curve *g_curves;
static ExpTable *g_exps;
static uint32_t g_count, g_curve_count, g_exp_count;

typedef struct { uint32_t id; uint8_t rank, owned, pad[2]; uint32_t exp; } EsperState;   /* 12 B en save.dat */
static EsperState g_state[32];
int g_esper_equipped = -1;

int espers_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    struct { char magic[4]; uint32_t espers, curves, exps; } h;
    int ok = fread(&h, sizeof(h), 1, f) == 1 && memcmp(h.magic, "FES1", 4) == 0 && h.espers <= 32;
    if (ok) {
        g_espers = malloc(h.espers * sizeof(EsperRecord) + 4);
        g_curves = malloc(h.curves * sizeof(Curve) + 4);
        g_exps = malloc(h.exps * sizeof(ExpTable) + 4);
        ok = g_espers && g_curves && g_exps &&
             fread(g_espers, sizeof(EsperRecord), h.espers, f) == h.espers &&
             fread(g_curves, sizeof(Curve), h.curves, f) == h.curves &&
             fread(g_exps, sizeof(ExpTable), h.exps, f) == h.exps;
        if (ok) { g_count = h.espers; g_curve_count = h.curves; g_exp_count = h.exps; }
    }
    fclose(f);
    if (!ok) return 0;
    for (uint32_t i = 0; i < g_count; i++) {
        g_state[i].id = g_espers[i].id;
        g_state[i].rank = 1;
    }
    return 1;
}

int espers_count(void) { return (int)g_count; }
const EsperRecord *esper_at(int i) { return i >= 0 && i < (int)g_count ? &g_espers[i] : NULL; }

int esper_obtained(int i) { return i >= 0 && i < (int)g_count && g_state[i].owned; }

static int cleared_id(uint32_t mission_id) {
    int index = mission_id ? missions_index_of(mission_id) : -1;
    return index >= 0 && progress_cleared((uint32_t)index);
}

int esper_rank(int i) { return i >= 0 && i < (int)g_count ? g_state[i].rank : 1; }
uint32_t esper_exp(int i) { return i >= 0 && i < (int)g_count ? g_state[i].exp : 0; }

static uint32_t exp_for(int pattern, int level) {
    if (level <= 1) return 0;
    if (level > MAX_LEVEL) level = MAX_LEVEL;
    for (uint32_t i = 0; i < g_exp_count; i++)
        if (g_exps[i].pattern == pattern) return g_exps[i].exp[level] ? g_exps[i].exp[level] : 0xFFFFFFFFu;
    return (uint32_t)level * (uint32_t)level * 30;
}

static int curve_pct(int max_level, int curve, int level) {
    if (level >= max_level) return 100;
    for (uint32_t i = 0; i < g_curve_count; i++)
        if (g_curves[i].max_level == max_level && g_curves[i].curve == curve) return g_curves[i].pct[level];
    return max_level > 1 ? (level - 1) * 100 / (max_level - 1) : 100;
}

int esper_level(int i) {
    if (i < 0 || i >= (int)g_count) return 1;
    const EsperRank *r = &g_espers[i].rank[esper_rank(i) - 1];
    int level = 1;
    while (level < r->max_level && exp_for(r->exp_pattern, level + 1) <= g_state[i].exp) level++;
    return level;
}

void esper_stats(int i, uint32_t out[6]) {
    memset(out, 0, sizeof(uint32_t) * 6);
    if (i < 0 || i >= (int)g_count) return;
    const EsperRank *r = &g_espers[i].rank[esper_rank(i) - 1];
    int pct = curve_pct(r->max_level, r->curve, esper_level(i));
    for (int s = 0; s < 6; s++) out[s] = r->lo[s] + (r->hi[s] > r->lo[s] ? (r->hi[s] - r->lo[s]) * (uint32_t)pct / 100 : 0);
}

int esper_max_level(int i) { return i >= 0 && i < (int)g_count ? g_espers[i].rank[esper_rank(i) - 1].max_level : 1; }

int esper_add_exp(int i, uint32_t exp) {
    if (i < 0 || i >= (int)g_count || !g_state[i].owned) return 0;
    int before = esper_level(i);
    EsperState *s = &g_state[i];
    const EsperRank *r = &g_espers[i].rank[esper_rank(i) - 1];
    uint32_t cap = exp_for(r->exp_pattern, r->max_level);
    s->exp = s->exp + exp > cap ? cap : s->exp + exp;
    return esper_level(i) != before;
}

static int rank_exists(int i, int rank) {
    return rank >= 1 && rank <= 3 && rank <= g_espers[i].ranks && g_espers[i].rank[rank - 1].max_level;
}

int espers_on_clear(uint32_t mission_id, int *esper, int *rank) {
    for (uint32_t i = 0; i < g_count; i++) {
        for (int r = 1; r <= 3; r++) {
            if (g_espers[i].unlock_mission[r - 1] != mission_id || !rank_exists((int)i, r)) continue;
            EsperState *s = &g_state[i];
            *esper = (int)i;
            *rank = r;
            if (!s->owned) {
                if (r > 1 && g_espers[i].unlock_mission[0]) return 0;   /* primero hay que obtenerlo */
                s->owned = 1; s->rank = (uint8_t)r; s->exp = 0;         /* llega fresco */
                return 1;
            }
            if (s->rank == r - 1 && esper_level((int)i) >= esper_max_level((int)i)) {
                s->rank = (uint8_t)r; s->exp = 0;                       /* despierta: nivel 1 del rango nuevo */
                return 2;
            }
        }
    }
    return 0;
}

int esper_switch(uint32_t id, int *on) {
    if (id < 82000000u || id > 82099999u || (id % 100 != 0 && id % 100 != 10)) return 0;
    uint32_t eid = id / 1000 % 100;
    int r = (int)(id / 100 % 10), maxed = id % 100 == 10;
    *on = 0;
    for (uint32_t i = 0; i < g_count; i++) {
        if (g_espers[i].id != eid) continue;
        const EsperState *s = &g_state[i];
        if (!s->owned) return 1;
        if (!maxed) *on = s->rank >= r;
        else *on = s->rank > r || (s->rank == r && esper_level((int)i) >= esper_max_level((int)i));
        return 1;
    }
    return 1;
}

int esper_trial_locked(uint32_t mission_id, int *need) {
    for (uint32_t i = 0; i < g_count; i++) {
        for (int r = 2; r <= 3; r++) {
            if (g_espers[i].unlock_mission[r - 1] != mission_id || !rank_exists((int)i, r)) continue;
            const EsperState *s = &g_state[i];
            if (!s->owned) {
                if (!g_espers[i].unlock_mission[0] && r == 2) return -1;   /* Bahamut: la Trial lo da */
                *need = 0;
                return (int)i;
            }
            if (s->rank >= r) return -1;   /* ya despertó: se puede repetir */
            if (s->rank == r - 1 && esper_level((int)i) >= esper_max_level((int)i)) return -1;
            *need = r - 1;
            return (int)i;
        }
    }
    return -1;
}

void espers_write(FILE *f) {
    int main_esper = party_main_esper();   /* el del grupo normal aunque haya uno aparte activo */
    int32_t equipped = main_esper >= 0 ? (int32_t)g_espers[main_esper].id : -1;
    fwrite(&equipped, 4, 1, f);
    fwrite(&g_count, 4, 1, f);
    fwrite(g_state, sizeof(EsperState), g_count, f);
}

void espers_read(FILE *f) {
    int32_t equipped = -1;
    uint32_t n = 0;
    if (fread(&equipped, 4, 1, f) != 1 || fread(&n, 4, 1, f) != 1) return;
    for (uint32_t k = 0; k < n && k < 32; k++) {
        EsperState s;
        if (fread(&s, sizeof(s), 1, f) != 1) break;
        for (uint32_t i = 0; i < g_count; i++)
            if (g_state[i].id == s.id) { g_state[i] = s; if (!g_state[i].rank) g_state[i].rank = 1; }
    }
    /* partidas de antes: quien ya superó la misión que lo da, lo tiene */
    for (uint32_t i = 0; i < g_count; i++) {
        EsperState *s = &g_state[i];
        if (s->owned) continue;
        for (int r = 3; r >= 1 && !s->owned; r--)
            if (rank_exists((int)i, r) && cleared_id(g_espers[i].unlock_mission[r - 1]) &&
                (r == 1 || !g_espers[i].unlock_mission[0])) {
                s->owned = 1;
                if (s->rank < r) { s->rank = (uint8_t)r; s->exp = 0; }
            }
        if (!s->owned) { s->rank = 1; s->exp = 0; }
    }
    g_esper_equipped = -1;
    for (uint32_t i = 0; i < g_count; i++)
        if ((int32_t)g_espers[i].id == equipped && g_state[i].owned) g_esper_equipped = (int)i;
}
