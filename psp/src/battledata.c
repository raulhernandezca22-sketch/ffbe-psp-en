#include "battledata.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef char check_actor[sizeof(StatRecord) == 272 ? 1 : -1];
typedef char check_skill[sizeof(SkillRecord) == 160 ? 1 : -1];
typedef char check_effect[sizeof(EffectRecord) == 24 ? 1 : -1];
typedef char check_growth[sizeof(UnitGrowth) == 32 ? 1 : -1];
#define MAX_LEVEL 130
typedef struct { uint16_t max_level, curve; uint8_t pct[MAX_LEVEL + 1]; uint8_t pad[136 - 4 - MAX_LEVEL - 1]; } Curve;
typedef struct { uint16_t pattern, pad; uint32_t exp[MAX_LEVEL + 1]; } ExpTable;
typedef char check_curve[sizeof(Curve) == 136 ? 1 : -1];
typedef char check_exp[sizeof(ExpTable) == 528 ? 1 : -1];
static UnitGrowth *g_growth;
static Curve *g_curves;
static ExpTable *g_exp;
static uint32_t g_curve_count, g_exp_count;

/* Unidades y habilidades viven en memoria; los monstruos (más de 16 000, 4 MB) se leen del
 * archivo al pedirlos, con un índice de ids en memoria y un pequeño anillo de registros. */
static StatRecord *g_units;
static SkillRecord *g_skills;
static EffectRecord *g_effects;
static uint32_t g_effect_count;
static uint32_t *g_monster_ids;
static uint32_t g_unit_count, g_monster_count, g_skill_count;
static FILE *g_file;
static long g_monster_offset;
static PartRecord *g_parts;
static BreakRecord *g_breaks;
static uint32_t g_break_count;
static uint32_t *g_steal_gil;   /* pares (registro, gil robable), ordenados por registro */
static uint32_t g_steal_count;
typedef struct { uint32_t record; int16_t r[4]; } TouchRecord;   /* MonsterPartsMst TouchRect (7KYufEd5) */
static TouchRecord *g_touch;
static uint32_t g_touch_count;
static uint32_t g_part_count;
#define RING 16
static StatRecord g_ring[RING];
static int g_ring_next;

int battledata_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    struct { char magic[4]; uint32_t units, monsters, skills, effects, curves, exps, pad; } header;
    int ok = fread(&header, sizeof(header), 1, f) == 1 && memcmp(header.magic, "FBD7", 4) == 0;
    if (ok) {
        g_units = malloc(header.units * sizeof(StatRecord));
        g_skills = malloc(header.skills * sizeof(SkillRecord));
        g_monster_ids = malloc(header.monsters * sizeof(uint32_t) + 4);
        g_effects = malloc(header.effects * sizeof(EffectRecord) + 4);
        ok = g_units && g_skills && g_monster_ids &&
             fread(g_units, sizeof(StatRecord), header.units, f) == header.units;
        g_monster_offset = ftell(f);
        /* índice de monstruos: leer por bloques y quedarse solo con el id */
        static StatRecord chunk[128];
        for (uint32_t i = 0; ok && i < header.monsters;) {
            uint32_t n = header.monsters - i > 128 ? 128 : header.monsters - i;
            ok = fread(chunk, sizeof(StatRecord), n, f) == n;
            for (uint32_t j = 0; ok && j < n; j++) g_monster_ids[i + j] = chunk[j].id;
            i += n;
        }
        ok = ok && fread(g_skills, sizeof(SkillRecord), header.skills, f) == header.skills;
        ok = ok && g_effects && fread(g_effects, sizeof(EffectRecord), header.effects, f) == header.effects;
        g_effect_count = header.effects;
        g_growth = malloc(header.units * sizeof(UnitGrowth) + 4);
        g_curves = malloc(header.curves * sizeof(Curve) + 4);
        g_exp = malloc(header.exps * sizeof(ExpTable) + 4);
        ok = ok && g_growth && g_curves && g_exp &&
             fread(g_growth, sizeof(UnitGrowth), header.units, f) == header.units &&
             fread(g_curves, sizeof(Curve), header.curves, f) == header.curves &&
             fread(g_exp, sizeof(ExpTable), header.exps, f) == header.exps;
        g_parts = malloc(header.pad * sizeof(PartRecord) + 4);
        ok = ok && g_parts && fread(g_parts, sizeof(PartRecord), header.pad, f) == header.pad;
        g_part_count = header.pad;
        uint32_t nb = 0;   /* tabla de ruptura (opcional, al final) */
        if (ok && fread(&nb, 4, 1, f) == 1 && nb < 100000) {
            g_breaks = malloc(nb * sizeof(BreakRecord) + 4);
            if (g_breaks && fread(g_breaks, sizeof(BreakRecord), nb, f) == nb) g_break_count = nb;
            uint32_t ns = 0;   /* gil robable (76), después de la ruptura */
            if (fread(&ns, 4, 1, f) == 1 && ns < 100000) {
                g_steal_gil = malloc(ns * 8 + 4);
                if (g_steal_gil && fread(g_steal_gil, 8, ns, f) == ns) g_steal_count = ns;
                uint32_t nt = 0;
                if (fread(&nt, 4, 1, f) == 1 && nt < 200000) {
                    g_touch = malloc(nt * sizeof(TouchRecord) + 4);
                    if (g_touch && fread(g_touch, sizeof(TouchRecord), nt, f) == nt) g_touch_count = nt;
                }
            }
        }
        g_curve_count = header.curves;
        g_exp_count = header.exps;
        if (ok) {
            g_unit_count = header.units;
            g_monster_count = header.monsters;
            g_skill_count = header.skills;
        }
    }
    if (ok) g_file = f; else fclose(f);
    return ok;
}

#define SEARCH(table, count, key)                                    \
    do {                                                             \
        int lo = 0, hi = (int)(count) - 1;                           \
        while (lo <= hi) {                                           \
            int mid = (lo + hi) / 2;                                 \
            if ((table)[mid].id == (key)) return &(table)[mid];      \
            if ((table)[mid].id < (key)) lo = mid + 1; else hi = mid - 1; \
        }                                                            \
        return NULL;                                                 \
    } while (0)

const StatRecord *battledata_unit(uint32_t id) { if (!g_units) return NULL; SEARCH(g_units, g_unit_count, id); }
const SkillRecord *battledata_skill(uint32_t id) { if (!g_skills || !id) return NULL; SEARCH(g_skills, g_skill_count, id); }

const StatRecord *battledata_monster(uint32_t id) {
    if (!g_file) return NULL;
    int lo = 0, hi = (int)g_monster_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_monster_ids[mid] == id) {
            StatRecord *out = &g_ring[g_ring_next];
            g_ring_next = (g_ring_next + 1) % RING;
            if (fseek(g_file, g_monster_offset + (long)mid * (long)sizeof(StatRecord), SEEK_SET) != 0 ||
                fread(out, sizeof(StatRecord), 1, g_file) != 1)
                return NULL;
            return out;
        }
        if (g_monster_ids[mid] < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

uint32_t battledata_steal_gil(uint32_t record) {
    int lo = 0, hi = (int)g_steal_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_steal_gil[mid * 2] == record) return g_steal_gil[mid * 2 + 1];
        if (g_steal_gil[mid * 2] < record) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

int battledata_touch(uint32_t record, int16_t out[4]) {
    int lo = 0, hi = (int)g_touch_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_touch[mid].record == record) { memcpy(out, g_touch[mid].r, 8); return 1; }
        if (g_touch[mid].record < record) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

const BreakRecord *battledata_break(uint32_t record) {
    int lo = 0, hi = (int)g_break_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_breaks[mid].record == record) return &g_breaks[mid];
        if (g_breaks[mid].record < record) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

int battledata_parts(uint32_t id, const PartRecord **first) {
    for (uint32_t i = 0; i < g_part_count; i++) {
        if (g_parts[i].monster != id) continue;
        uint32_t n = 0;
        while (i + n < g_part_count && g_parts[i + n].monster == id) n++;
        *first = &g_parts[i];
        return (int)n;
    }
    return 0;
}

const EffectRecord *battledata_effect(const SkillRecord *skill, int index) {
    if (!skill || index < 0 || index >= skill->effect_count) return NULL;
    uint32_t i = skill->first_effect + (uint32_t)index;
    return i < g_effect_count ? &g_effects[i] : NULL;
}

int battledata_unit_count(void) { return (int)g_unit_count; }
const StatRecord *battledata_unit_at(int index) {
    return g_units && index >= 0 && index < (int)g_unit_count ? &g_units[index] : NULL;
}

const UnitGrowth *battledata_growth(uint32_t id) {
    const StatRecord *u = battledata_unit(id);
    return u && g_growth ? &g_growth[u - g_units] : NULL;
}

int battledata_curve(int max_level, int curve, int level) {
    if (level >= max_level) return 100;
    if (level < 1) level = 1;
    for (uint32_t i = 0; i < g_curve_count; i++)
        if (g_curves[i].max_level == max_level && g_curves[i].curve == curve) return g_curves[i].pct[level];
    return max_level > 1 ? (level - 1) * 100 / (max_level - 1) : 100;   /* sin curva: lineal */
}

uint32_t battledata_exp_for(int pattern, int level) {
    if (level <= 1) return 0;
    if (level > MAX_LEVEL) level = MAX_LEVEL;
    for (uint32_t i = 0; i < g_exp_count; i++)
        if (g_exp[i].pattern == pattern) return g_exp[i].exp[level] ? g_exp[i].exp[level] : 0xFFFFFFFFu;
    return (uint32_t)level * (uint32_t)level * 20;
}
