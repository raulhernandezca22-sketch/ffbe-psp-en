/* Desafíos de las misiones: challenges.dat (tools/build_challenges.py) y el registro de la pelea.
 *
 * El cliente (MissionChallengeLog, 0x1b18bb4…) solo anota lo que pasa —objetos, magias, habilidades, LB y espers
 * usados (addUse*Log), caídos (addUnitDeadLog), ataques de elemento (addElemAttackLog, addWeaknessElemAttackLog), a
 * quién se derrotó, qué parte y con qué (addKoLog), turnos de cada pelea (addBattleClearLog), monstruos vistos y
 * derrotados con su tiempo (addMonsterFoundLog / addMonsterKillLog), puntos de cosecha (addHarvestLog), tiempo de la
 * misión (BattleState +0x13c)— y el servidor decide. Las reglas son las del repo
 * (source/server/exvius_challenges.py, _evaluate): 0/2/3 objetos, 7/8 magias, 21/22 habilidades, 30 espers, 17/20/29
 * ninguno, 4/15/18/23/32/63/65/67 derrotar a monstruo + parte con objeto / magia / habilidad / esper / LB (y la
 * habilidad, el esper o el LB concretos), 12 sin magia de atributo yjY4GK3X = p0, 14 sin magia de tipo 6X0fxsdw = p0,
 * 26 / 59 daño del elemento (≥ 1 / ≥ p1 + 1), 35 grupo ≤ p0, 36 la unidad (el mismo id salvo la última cifra),
 * 45 / 49 / 102 ≥ p0 + 1, 50 ≤ p0, 69 el id p0 en el canal «special» de habilidades, 71 sin la acción p0 (51 = huir),
 * 76 / 77 turnos de la pelea del grupo ≥ p1 + 1 / ≤ p1, 122 / 132 cadena y cadenas elementales de un turno ≥ p0 + 1,
 * 170 / 171 / 173 todas las unidades en alguna de las categorías (UnitMst GPUkhv72), 172 al menos p0 de la categoría
 * p1, 1000 misión en ≤ p0 s, 1001 / 1002 ver / derrotar al monstruo p2 en ≤ p0 s, 1003 cosechas en ≤ p0 s ≥ p1.
 * Los que no están en ese archivo salen de su texto: 68 superar, 38 sin continuar, 33 sin caídos, 1 sin objetos,
 * 40 objetos ≤ p0, 5 / 6 magia, 13 magia del tipo p0, 41 magias ≥ p0 + 1, 16 LB, 28 esper, 34 grupo ≥ p0 + 1,
 * 73 turnos ≤ p0, 75 la oleada p0 en ≤ p1 turnos.
 * Diferencias forzadas: el grupo de batalla de las filas de addKoLog no se compara (la PSP no lo guarda; basta
 * monstruo + parte), y el 76 / 77 se busca por el primer monstruo del grupo. Las cosechas (1003 y los 69 de
 * cosecha) no se cumplen: su contenido viene de HarvestDetailInfoList, que manda el servidor y el repo no da (allí
 * tampoco se cumplen). Los 69 de 2001..2081 («Set up a tent», «Reach the goal», «Answer all questions»…) miran ids
 * del canal de habilidades que ninguna habilidad usa: tampoco se cumplen en el repo. */
#include "challenges.h"

#include <pspkernel.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id, first, count; } ChIndex;
static char g_path[300];
static ChIndex *g_index;
static uint32_t g_nmis, g_nch, g_nheal, *g_heal;
typedef struct { uint32_t id, first, count; } UnitCats;
static UnitCats *g_ucat;
static uint32_t g_nucat, g_npool, *g_pool, g_nnocont, *g_nocont;
static uint8_t *g_bits;
static long g_rec_base;

#define REC_SIZE 164

int challenges_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t h[6];
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "FCH2", 4) || fread(h, 4, 6, f) != 6) { fclose(f); return 0; }
    g_nmis = h[0]; g_nch = h[1]; g_nheal = h[2]; g_nucat = h[3]; g_npool = h[4]; g_nnocont = h[5];
    g_index = (ChIndex *)malloc(g_nmis * sizeof(ChIndex));
    g_heal = (uint32_t *)malloc((g_nheal ? g_nheal : 1) * 4);
    g_bits = (uint8_t *)calloc((g_nch + 7) / 8, 1);
    if (!g_index || !g_heal || !g_bits || fread(g_index, sizeof(ChIndex), g_nmis, f) != g_nmis) { fclose(f); g_nmis = 0; return 0; }
    g_rec_base = 28 + (long)g_nmis * 12;
    fseek(f, g_rec_base + (long)g_nch * REC_SIZE, SEEK_SET);
    if (fread(g_heal, 4, g_nheal, f) != g_nheal) g_nheal = 0;
    g_ucat = (UnitCats *)malloc((g_nucat ? g_nucat : 1) * sizeof(UnitCats));
    g_pool = (uint32_t *)malloc((g_npool ? g_npool : 1) * 4);
    g_nocont = (uint32_t *)malloc((g_nnocont ? g_nnocont : 1) * 4);
    if (!g_ucat || !g_pool || !g_nocont || fread(g_ucat, sizeof(UnitCats), g_nucat, f) != g_nucat ||
        fread(g_pool, 4, g_npool, f) != g_npool) g_nucat = g_npool = 0;
    if (!g_nocont || fread(g_nocont, 4, g_nnocont, f) != g_nnocont) g_nnocont = 0;
    fclose(f);
    snprintf(g_path, sizeof(g_path), "%s", path);
    return 1;
}

int challenges_of(uint32_t mission, Challenge *out, int max) {
    int lo = 0, hi = (int)g_nmis - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_index[mid].id == mission) {
            FILE *f = fopen(g_path, "rb");
            if (!f) return 0;
            int n = (int)g_index[mid].count < max ? (int)g_index[mid].count : max;
            fseek(f, g_rec_base + (long)g_index[mid].first * REC_SIZE, SEEK_SET);
            int got = 0;
            for (; got < n; got++) {
                if (fread(&out[got], REC_SIZE, 1, f) != 1) break;
                out[got].index = (int)g_index[mid].first + got;
            }
            fclose(f);
            return got;
        }
        if (g_index[mid].id < mission) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

static int find_u32(const uint32_t *a, uint32_t n, uint32_t v) {
    int lo = 0, hi = (int)n - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (a[m] == v) return m;
        if (a[m] < v) lo = m + 1; else hi = m - 1;
    }
    return -1;
}

/* MissionMst ContinuePermit (fV4Jn13q[1]) */
int challenges_can_continue(uint32_t mission) { return find_u32(g_nocont, g_nnocont, mission) < 0; }

/* UnitMst GPUkhv72: ¿la unidad está en la categoría cat? */
static int unit_in_cat(uint32_t unit, uint32_t cat) {
    int lo = 0, hi = (int)g_nucat - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (g_ucat[m].id == unit) {
            for (uint32_t k = 0; k < g_ucat[m].count; k++) if (g_pool[g_ucat[m].first + k] == cat) return 1;
            return 0;
        }
        if (g_ucat[m].id < unit) lo = m + 1; else hi = m - 1;
    }
    return 0;
}

int challenge_cleared(int index) {
    return g_bits && index >= 0 && (uint32_t)index < g_nch && (g_bits[index >> 3] >> (index & 7) & 1);
}

void challenges_write(FILE *f) {
    fwrite("CHL1", 4, 1, f);
    fwrite(&g_nch, 4, 1, f);
    if (g_bits) fwrite(g_bits, 1, (g_nch + 7) / 8, f);
}

void challenges_read(FILE *f) {
    char magic[4];
    uint32_t n = 0;
    if (g_bits) memset(g_bits, 0, (g_nch + 7) / 8);
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "CHL1", 4) || fread(&n, 4, 1, f) != 1) return;
    uint32_t bytes = (n + 7) / 8, keep = (g_nch + 7) / 8 < bytes ? (g_nch + 7) / 8 : bytes;
    if (g_bits && keep && fread(g_bits, 1, keep, f) != keep) memset(g_bits, 0, (g_nch + 7) / 8);
}

/* ---- registro de la pelea */
#define LIST 48
typedef struct { uint32_t monster, skill, esper; uint8_t kind, part; uint16_t secs; } Kill;
static struct {
    int items, magic, lb, esper, ability, ko, escape, heal_magic, weak, cont;
    uint64_t t0;                              /* reloj de la misión (BattleState +0x13c) */
    struct { uint32_t monster; uint16_t secs; } found[LIST]; int nfound;   /* addMonsterFoundLog */
    uint8_t magic_types;
    int elem[9];
    int max_chain, elem_chains, max_elem_chains, total_chains, total_elem_chains;
    uint32_t used[LIST]; int nused;           /* habilidades, magias y objetos usados (ids) */
    uint32_t espers[8]; int nesp;
    Kill kill[LIST]; int nkill;
    int wave_turns[16];
    uint32_t wave_mon[16][6]; uint8_t nwm[16];
} L;

static void add_used(uint32_t id) {
    for (int i = 0; i < L.nused; i++) if (L.used[i] == id) return;
    if (L.nused < LIST) L.used[L.nused++] = id;
}
static int was_used(uint32_t id) { for (int i = 0; i < L.nused; i++) if (L.used[i] == id) return 1; return 0; }

static int is_heal(uint32_t id) {
    int lo = 0, hi = (int)g_nheal - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2;
        if (g_heal[m] == id) return 1;
        if (g_heal[m] < id) lo = m + 1; else hi = m - 1;
    }
    return 0;
}

static int secs_now(void) { return (int)((sceKernelGetSystemTimeWide() - L.t0) / 1000000u); }

void ch_reset(void) { memset(&L, 0, sizeof(L)); L.t0 = sceKernelGetSystemTimeWide(); }
void ch_continue(void) { L.cont++; }

void ch_found(uint32_t monster) {
    for (int i = 0; i < L.nfound; i++) if (L.found[i].monster == monster) return;
    if (L.nfound < LIST) { L.found[L.nfound].monster = monster; L.found[L.nfound++].secs = (uint16_t)secs_now(); }
}

void ch_action(int kind, uint32_t skill, int magic_type, uint32_t esper_id) {
    switch (kind) {
    case CH_MAGIC:
        L.magic++;
        if (magic_type > 0 && magic_type < 8) L.magic_types |= (uint8_t)(1 << magic_type);
        if (is_heal(skill)) L.heal_magic++;
        add_used(skill);
        break;
    case CH_ABILITY: L.ability++; add_used(skill); break;
    case CH_LB: L.lb++; add_used(skill); break;
    case CH_ESPER:
        L.esper++;
        if (L.nesp < 8) L.espers[L.nesp++] = esper_id;
        break;
    default: break;
    }
}

void ch_item(uint32_t item) { L.items++; add_used(item); }
void ch_ally_ko(void) { L.ko++; }
void ch_escape(void) { L.escape++; }
void ch_turn(void) { L.elem_chains = 0; }

void ch_hit(int elements, int weak) {
    for (int e = 0; e < 8; e++) if (elements >> e & 1) L.elem[e + 1]++;
    if (weak && elements) L.weak++;
}

void ch_chain(int chain, int elem_chain) {
    if (chain > L.max_chain) L.max_chain = chain;
    if (chain >= 2) L.total_chains++;
    if (elem_chain) L.total_elem_chains++;
    if (elem_chain && ++L.elem_chains > L.max_elem_chains) L.max_elem_chains = L.elem_chains;
}

void ch_kill(uint32_t monster, int part, int kind, uint32_t skill, uint32_t esper_id) {
    if (L.nkill < LIST) L.kill[L.nkill++] = (Kill){monster, skill, esper_id, (uint8_t)kind, (uint8_t)part, (uint16_t)secs_now()};
}

void ch_wave(int wave, int turns) { if (wave >= 0 && wave < 16) L.wave_turns[wave] = turns; }

void ch_wave_monster(int wave, uint32_t monster) {
    if (wave < 0 || wave >= 16) return;
    for (int i = 0; i < L.nwm[wave]; i++) if (L.wave_mon[wave][i] == monster) return;
    if (L.nwm[wave] < 6) L.wave_mon[wave][L.nwm[wave]++] = monster;
}

/* exvius_challenges._finish: fila de addKoLog «grupo@monstruo:parte@tipo:acción» con el mismo monstruo y parte (el
 * grupo de batalla no se compara: la PSP no lo guarda) y el mismo tipo; con 4 parámetros, también la acción */
static int killed_with(uint32_t monster, int part, int kind, uint32_t action) {
    for (int i = 0; i < L.nkill; i++) {
        const Kill *k = &L.kill[i];
        if (k->monster != monster || k->kind != kind || k->part != (part > 0 ? part : 1)) continue;
        if (action && (kind == CH_ESPER ? k->esper : k->skill) != action) continue;
        return 1;
    }
    return 0;
}

static int check(const Challenge *c, int i, const uint32_t party[6], int total_turns) {
    const int32_t *p = c->cond[i].p;
    int size = 0;
    for (int k = 0; k < 6; k++) size += party[k] != 0;
    switch (c->cond[i].type) {
    case 68: return 1;
    case 38: return L.cont == 0;                 /* sin continuar (MissionReStartRequest) */
    case 33: return L.ko == 0;
    case 0: return L.items > 0;
    case 1: return L.items == 0;
    case 2: return was_used((uint32_t)p[0]);
    case 3: return !was_used((uint32_t)p[0]);
    case 40: return L.items <= p[0];
    case 5: return L.magic > 0;
    case 6: return L.magic == 0;
    case 7: return was_used((uint32_t)p[0]);
    case 8: return !was_used((uint32_t)p[0]);
    case 12: return L.heal_magic == 0;           /* yjY4GK3X (solo se usa 12:3) */
    case 13: return p[0] > 0 && p[0] < 8 && (L.magic_types >> p[0] & 1);
    case 14: return !(p[0] > 0 && p[0] < 8 && (L.magic_types >> p[0] & 1));   /* 6X0fxsdw */
    case 41: return L.magic > p[0];
    case 16: return L.lb > 0;
    case 17: return L.lb == 0;
    case 49: return L.lb > p[0];
    case 50: return L.lb <= p[0];
    case 20: return L.ability == 0;
    case 21: case 69: return was_used((uint32_t)p[0]);   /* 69: el canal «special» del registro */
    case 22: return !was_used((uint32_t)p[0]);
    case 28: return L.esper > 0;
    case 29: return L.esper == 0;
    case 30: for (int k = 0; k < L.nesp; k++) if ((int32_t)L.espers[k] == p[0]) return 1; return 0;
    case 45: return L.esper > p[0];
    case 26: return p[0] >= 1 && p[0] <= 8 && L.elem[p[0]] > 0;
    case 59: return p[0] >= 1 && p[0] <= 8 && L.elem[p[0]] > p[1];
    case 102: return L.weak > p[0];
    case 122: return L.max_chain > p[0];
    case 132: return L.max_elem_chains > p[0];
    case 34: return size > p[0];
    case 35: return size <= p[0];
    /* el mismo id o el mismo salvo la última cifra (la rareza) */
    case 36: for (int k = 0; k < 6; k++) if (party[k] && party[k] / 10 == (uint32_t)p[0] / 10) return 1; return 0;
    case 73: return total_turns <= p[0];
    case 75: return p[0] >= 1 && p[0] <= 16 && L.wave_turns[p[0] - 1] > 0 && L.wave_turns[p[0] - 1] <= p[1];
    case 76: case 77: {   /* turnos de la pelea de ese grupo: 76 ≥ p1 + 1, 77 ≤ p1 */
        int seen = 0;
        for (int w = 0; w < 16; w++)
            for (int k = 0; k < L.nwm[w]; k++)
                if (L.wave_mon[w][k] == (uint32_t)p[0]) {
                    if (c->cond[i].type == 77 ? L.wave_turns[w] > p[1] : L.wave_turns[w] < p[1] + 1) return 0;
                    seen = 1;
                }
        return seen;
    }
    case 71: return p[0] != 51 || L.escape == 0;
    case 4: return killed_with((uint32_t)p[1], p[2], CH_ITEM, 0);
    case 15: return killed_with((uint32_t)p[1], p[2], CH_MAGIC, 0);
    case 18: return killed_with((uint32_t)p[1], p[2], CH_LB, 0);
    case 23: return killed_with((uint32_t)p[1], p[2], CH_ABILITY, 0);
    case 32: return killed_with((uint32_t)p[1], p[2], CH_ESPER, 0);
    case 63: return killed_with((uint32_t)p[1], p[2], CH_ABILITY, (uint32_t)p[3]);
    case 65: return killed_with((uint32_t)p[1], p[2], CH_ESPER, (uint32_t)p[3]);
    case 67: return killed_with((uint32_t)p[1], p[2], CH_LB, (uint32_t)p[3]);
    case 170: case 171: case 173: {   /* todas las unidades del grupo en (alguna de) las categorías */
        int n = c->cond[i].nparam < 4 ? c->cond[i].nparam : 4;
        if (!size || !n) return 0;
        for (int k = 0; k < 6; k++) {
            if (!party[k]) continue;
            int ok = 0;
            for (int j = 0; j < n && !ok; j++) ok = unit_in_cat(party[k], (uint32_t)p[j]);
            if (!ok) return 0;
        }
        return 1;
    }
    case 172: {   /* al menos p0 unidades de la categoría p1 */
        int n = 0;
        for (int k = 0; k < 6; k++) n += party[k] && unit_in_cat(party[k], (uint32_t)p[1]);
        return n >= p[0];
    }
    case 1000: return secs_now() <= p[0];      /* misión superada en ≤ p0 s (BattleState +0x13c / 1000) */
    case 1001:                                 /* encontrar al monstruo p2 en ≤ p0 s */
        for (int k = 0; k < L.nfound; k++) if (L.found[k].monster == (uint32_t)p[2] && L.found[k].secs <= p[0]) return 1;
        return 0;
    case 1002:                                 /* derrotarlo en ≤ p0 s */
        for (int k = 0; k < L.nkill; k++) if (L.kill[k].monster == (uint32_t)p[2] && L.kill[k].secs <= p[0]) return 1;
        return 0;
    default: return 0;   /* 1003: puntos de cosecha (HarvestDetailInfoList, que el servidor del repo no da) */
    }
}

int ch_eval(uint32_t mission, const uint32_t party[6], int total_turns, Challenge *out, uint8_t *done,
            uint8_t *was_cleared, void (*grant)(int kind, uint32_t id, uint32_t count)) {
    int n = challenges_of(mission, out, CH_MAX);
    for (int i = 0; i < n; i++) {
        Challenge *c = &out[i];
        was_cleared[i] = (uint8_t)challenge_cleared(c->index);
        done[i] = 0;
        if (was_cleared[i]) continue;
        int ok = c->ncond > 0;
        for (int k = 0; k < c->ncond && ok; k++) ok = check(c, k, party, total_turns);
        if (!ok) continue;
        done[i] = 1;
        g_bits[c->index >> 3] |= (uint8_t)(1 << (c->index & 7));
        if (grant && c->reward_count) grant(c->reward_kind, c->reward_id, c->reward_count);
    }
    return n;
}

void ch_totals(ChTotals *o) {
    o->lb = L.lb; o->esper = L.esper; o->magic = L.magic;
    o->max_chain = L.max_chain; o->max_elem_chain = L.max_elem_chains;
    o->total_chains = L.total_chains; o->total_elem_chains = L.total_elem_chains;
    for (int e = 0; e < 9; e++) o->elem[e] = L.elem[e];
}
