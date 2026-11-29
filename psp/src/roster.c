#include "roster.h"
#include "vcards.h"
#include "modes.h"
#include "unitup.h"

#include <string.h>

#define ROSTER_MAX 4096
typedef struct { uint32_t id, exp; } Entry;
static Entry g_entries[ROSTER_MAX];
static int g_count;
/* partida nueva como el servidor del repo (player_state.default_state: STARTER_ROSTER, grupo 0 con Lasswell
 * primero y Rain después); 0 = hueco vacío */
uint32_t g_party_ids[PARTY] = {100000202, 100000102, 0, 0, 0, 0};

static Entry *find(uint32_t id, int create) {
    for (int i = 0; i < g_count; i++) if (g_entries[i].id == id) return &g_entries[i];
    if (!create || g_count >= ROSTER_MAX) return NULL;
    g_entries[g_count] = (Entry){id, 0};
    return &g_entries[g_count++];
}

void roster_set_exp(uint32_t id, uint32_t exp) {
    Entry *e = find(id, 1);
    if (e) e->exp = exp;
}

uint32_t roster_exp(uint32_t id) {
    Entry *e = find(id, 0);
    return e ? e->exp : 0;
}

int roster_level(uint32_t id) {
    const UnitGrowth *g = battledata_growth(id);
    if (!g) return 1;
    uint32_t exp = roster_exp(id);
    int level = 1;
    while (level < g->max_level && battledata_exp_for(g->exp_pattern, level + 1) <= exp) level++;
    return level;
}

int roster_add_exp(uint32_t id, uint32_t exp) {
    Entry *e = find(id, 1);
    if (e) {
        const UnitGrowth *g = battledata_growth(id);
        uint32_t cap = g ? battledata_exp_for(g->exp_pattern, g->max_level) : 0xFFFFFFFFu;
        e->exp = e->exp + exp > cap ? cap : e->exp + exp;
    }
    return roster_level(id);
}

int roster_stats(uint32_t id, StatRecord *out) {
    const StatRecord *s = battledata_unit(id);
    if (!s) return 0;
    *out = *s;
    const UnitGrowth *g = battledata_growth(id);
    if (!g) return 1;
    int pct = battledata_curve(g->max_level, g->curve, roster_level(id));
    uint32_t *stat = &out->hp;   /* hp, mp, atk, def, mag, spr son consecutivos */
    for (int i = 0; i < 6; i++) {
        uint32_t lo = g->base[i], hi = stat[i];
        stat[i] = hi > lo ? lo + (uint32_t)((uint64_t)(hi - lo) * (uint32_t)pct / 100) : hi;
    }
    out->level = (uint8_t)roster_level(id);
    {   /* EX de las NV: suma sus estadísticas (player_state.unit_ex_stats) */
        uint32_t add[6] = {0, 0, 0, 0, 0, 0};
        nvex_stats(id, add);
        for (int i = 0; i < 6; i++) stat[i] += add[i];
    }
    {   /* Vision Card: sus estadísticas van en la base (BattleCharacter::getAtk) y sus resistencias en las totales */
        int vs[6], ve[8], va[8];
        if (vc_unit_bonus(id, vs, ve, va)) {
            for (int i = 0; i < 6; i++) stat[i] = (int)stat[i] + vs[i] > 0 ? (uint32_t)((int)stat[i] + vs[i]) : 0;
            for (int i = 0; i < 8; i++) {
                int r = out->resist[i] + ve[i];
                out->resist[i] = (int8_t)(r > 127 ? 127 : r < -128 ? -128 : r);
                int a = out->ailment_resist[i] + va[i];
                out->ailment_resist[i] = (uint8_t)(a > 255 ? 255 : a);
            }
        }
    }
    return 1;
}

void roster_write(FILE *f) {
    fwrite(party_main_ids(), sizeof(g_party_ids), 1, f);   /* el grupo normal aunque haya uno aparte activo */
    uint32_t count = (uint32_t)g_count;
    fwrite(&count, 4, 1, f);
    fwrite(g_entries, sizeof(Entry), (size_t)g_count, f);
}

void roster_read(FILE *f) {
    uint32_t party[PARTY], count = 0;
    if (fread(party, sizeof(party), 1, f) != 1) return;
    int any = 0;
    for (int i = 0; i < PARTY; i++) any |= battledata_unit(party[i]) != NULL;
    for (int i = 0; any && i < PARTY; i++)
        if (!party[i] || battledata_unit(party[i])) g_party_ids[i] = party[i];
    if (fread(&count, 4, 1, f) != 1) return;
    g_count = 0;
    for (uint32_t i = 0; i < count && g_count < ROSTER_MAX; i++) {
        Entry e;
        if (fread(&e, sizeof(e), 1, f) != 1) break;
        g_entries[g_count++] = e;
    }
}

/* ---- Unidades que se tienen (copias). El original guarda una fila por copia (UserUnitInfo con su instancia);
 * en la PSP cada unidad (por su id de rareza) tiene su EXP y equipo y además cuántas copias hay: las copias de
 * más sirven para fusionar o despertar (Forzado por la PSP: las copias extra no se suben de nivel aparte).
 * Partida nueva como `player_state.default_state` del repo: Rain y Lasswell. */
#define OWN_MAX 4096
typedef struct { uint32_t id, count; } Own;
static Own g_own[OWN_MAX] = {{100000202, 1}, {100000102, 1}};
static int g_own_n = 2, g_own_loaded;

int roster_owned(uint32_t id) {
    for (int i = 0; i < g_own_n; i++) if (g_own[i].id == id) return (int)g_own[i].count;
    return 0;
}

void roster_own_add(uint32_t id, int n) {
    for (int i = 0; i < g_own_n; i++)
        if (g_own[i].id == id) {
            int c = (int)g_own[i].count + n;
            if (c <= 0) { g_own[i] = g_own[--g_own_n]; return; }
            g_own[i].count = (uint32_t)c;
            return;
        }
    if (n > 0 && g_own_n < OWN_MAX) g_own[g_own_n++] = (Own){id, (uint32_t)n};
}

int roster_own_count(void) { return g_own_n; }
uint32_t roster_own_at(int i) { return i >= 0 && i < g_own_n ? g_own[i].id : 0; }

void roster_own_write(FILE *f) {
    fwrite("OWN1", 4, 1, f);
    uint32_t n = (uint32_t)g_own_n;
    fwrite(&n, 4, 1, f);
    fwrite(g_own, sizeof(Own), (size_t)g_own_n, f);
}

int roster_own_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4) return 0;
    if (memcmp(m, "OWN1", 4)) { fseek(f, -4, SEEK_CUR); return 0; }
    if (fread(&n, 4, 1, f) != 1) return 0;
    g_own_n = 0;
    for (uint32_t i = 0; i < n; i++) {
        Own o;
        if (fread(&o, sizeof(o), 1, f) != 1) break;
        if (g_own_n < OWN_MAX && o.count) g_own[g_own_n++] = o;
    }
    g_own_loaded = 1;
    return 1;
}

/* partidas de antes de 'OWN1' (cuando todas las unidades estaban a mano): se quedan las del grupo y las que ya
 * tienen EXP, para no perder nada de lo jugado */
int roster_own_migrate(void) {
    if (g_own_loaded) return 0;
    g_own_loaded = 1;
    for (int i = 0; i < PARTY; i++)
        if (g_party_ids[i] && !roster_owned(g_party_ids[i])) roster_own_add(g_party_ids[i], 1);
    for (int i = 0; i < g_count; i++)
        if (g_entries[i].exp && !roster_owned(g_entries[i].id)) roster_own_add(g_entries[i].id, 1);
    return 1;
}
