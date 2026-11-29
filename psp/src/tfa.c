/* Clash of Wills (TFA). Reglas:
 *  - exvius_fortuna.py del repo: temporadas por mazmorra (una partida aparte en cada una), Fortuna (draw: 3 premios
 *    distintos de la tabla de la misión al azar por peso, cantidad × premio de los gambits / 1000), premios de cada
 *    nivel superado (clash_level_rewards.json; se dan directo y llega un aviso al buzón), puntuación
 *    (misión × 10000 + mín(30000, daño máximo de un turno / 100000) + 10000 sin caídos, × puntuación / 1000) y
 *    nivel superado (RdD05iaE) → nivel máximo elegible CTnSr2yb = mín(99, superado + 1).
 *  - exvius_actions_modes.tfa_start: nivel del jefe entre (misión − 1) × 20 (1 en la primera) y misión × 20 − 1;
 *    tfa_fix: elegir un candidato (a un hueco libre o en lugar de uno) y «Collect» con todo lo de los huecos.
 *  - battle_content.event_encounter: cada parte con nivel de referencia > 1 se escala al nivel elegido
 *    (HP × L² / ref², ATK/DEF/MAG/SPR × L / ref, mínimo 1).
 *  - Cliente (EventGambitInfoList): puntos máximos = Σ nivel EX de las NV del grupo (getMaxPointsAllowed →
 *    UnitInfoBase::getNvExLv); estadísticas: total × máx(0, 100 + Σ valores) / 100 (getTotalStatsChangePercent-
 *    Modifier en getTotalAtk/Def/Intl/Mnd/MaxHp/MaxMp); resistencias de elemento y estado: + Σ; curación
 *    (getTotalHealingEffectPercentModifier en decHp); tope de la cadena (getChainCapPercent).
 *  Los tipos 7 (IA y habilidades) y 8 (guion de batalla) solo los aplicaba el servidor original: el del repo los
 *  valida y los cuenta para la puntuación, pero no cambia la pelea, y la PSP hace lo mismo. */
#include "tfa.h"
#include "mail.h"
#include <stdlib.h>
#include <string.h>

#define MAX_SEASONS 40
#define MAX_SEL 16
#define QUEUE 4

typedef struct { uint32_t area, dungeon, season, mission[5]; char name[48]; } Season;
typedef struct { uint32_t season, gambit; uint8_t min_tier, pad[3]; } Avail;
typedef struct { uint8_t tier, rare; uint16_t kind; uint32_t id, count, weight; char name[40]; } Fortune;
typedef struct { uint8_t season, level, emblems, pad; uint16_t kind, pad2; uint32_t id, count; } LevelRow;
typedef struct {
    uint8_t best_level, rewarded, ncand, nslots, nqueue, claimed, pad[2];
    uint32_t best_score;
    TfaItem cand[3], slot[4];
    TfaItem queue[QUEUE][3];
    uint8_t qn[QUEUE], pad2[4];
} State;

static uint8_t *g_blob;
static const Season *g_season;
static const TfaGambit *g_gambit;
static const Avail *g_avail;
static const Fortune *g_fortune;
static const LevelRow *g_lv;
static uint32_t g_ns, g_ng, g_na, g_nf, g_nl, g_cap = 4;
static State g_st[MAX_SEASONS];

static uint32_t g_prep_mission;          /* la que se preparó (nivel y gambits) */
static int g_prep_level;
static uint32_t g_sel[MAX_SEL];
static int g_nsel;
static int g_cur_level;                  /* de la pelea en curso */
static const TfaGambit *g_cur[MAX_SEL];
static int g_ncur;

int tfa_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    free(g_blob);
    g_blob = malloc((size_t)n);
    if (!g_blob || fread(g_blob, 1, (size_t)n, f) != (size_t)n || memcmp(g_blob, "FTF1", 4)) {
        fclose(f);
        free(g_blob);
        g_blob = NULL;
        g_ns = 0;
        return 0;
    }
    fclose(f);
    const uint32_t *h = (const uint32_t *)(g_blob + 4);
    g_ns = h[0]; g_ng = h[1]; g_na = h[2]; g_nf = h[3]; g_nl = h[4]; g_cap = h[5];
    if (g_ns > MAX_SEASONS) g_ns = MAX_SEASONS;
    uint8_t *p = g_blob + 28;
    g_season = (const Season *)p;   p += h[0] * sizeof(Season);
    g_gambit = (const TfaGambit *)p; p += g_ng * sizeof(TfaGambit);
    g_avail = (const Avail *)p;     p += g_na * sizeof(Avail);
    g_fortune = (const Fortune *)p; p += g_nf * sizeof(Fortune);
    g_lv = (const LevelRow *)p;
    return (int)g_ns;
}

int tfa_seasons(void) { return (int)g_ns; }

int tfa_season_of_mission(uint32_t mission, int *tier) {
    for (uint32_t s = 0; s < g_ns; s++)
        for (int t = 0; t < 5; t++)
            if (g_season[s].mission[t] == mission) { if (tier) *tier = t + 1; return (int)s; }
    return -1;
}

const char *tfa_season_name(int s) { return s >= 0 && (uint32_t)s < g_ns ? g_season[s].name : ""; }
int tfa_max_level(int s) {
#ifdef TEST_TFA_POINTS   /* prueba: todos los niveles a la vista */
    return 99;
#endif
    int b = g_st[s].best_level + 1;
    return b > 99 ? 99 : b;
}
int tfa_best_level(int s) { return g_st[s].best_level; }
uint32_t tfa_best_score(int s) { return g_st[s].best_score; }
void tfa_tier_range(int tier, int *lo, int *hi) { *lo = tier == 1 ? 1 : (tier - 1) * 20; *hi = tier * 20 - 1; }

static const TfaGambit *gambit(uint32_t id) {
    for (uint32_t i = 0; i < g_ng; i++) if (g_gambit[i].id == id) return &g_gambit[i];
    return NULL;
}

/* exvius_fortuna.gambit_bonuses: los de la temporada con nivel de misión mínimo ≤ el de la misión */
int tfa_gambits_for(int s, int tier, const TfaGambit **out, int max) {
    int n = 0;
    if (s < 0 || (uint32_t)s >= g_ns) return 0;
    for (uint32_t i = 0; i < g_na && n < max; i++) {
        if (g_avail[i].season != g_season[s].season || g_avail[i].min_tier > tier) continue;
        const TfaGambit *g = gambit(g_avail[i].gambit);
        int dup = 0;
        for (int k = 0; k < n; k++) if (out[k] == g) dup = 1;
        if (g && !dup) out[n++] = g;
    }
    return n;
}

void tfa_prepare(uint32_t mission, int level) {
    if (mission != g_prep_mission) g_nsel = 0;
    g_prep_mission = mission;
    g_prep_level = level;
}
int tfa_level(void) { return g_cur_level; }
int tfa_selected(uint32_t id) { for (int i = 0; i < g_nsel; i++) if (g_sel[i] == id) return 1; return 0; }
int tfa_points_used(void) {
    int n = 0;
    for (int i = 0; i < g_nsel; i++) { const TfaGambit *g = gambit(g_sel[i]); if (g) n += g->cost; }
    return n;
}
int tfa_toggle(uint32_t id, int max_points) {
    for (int i = 0; i < g_nsel; i++)
        if (g_sel[i] == id) { g_sel[i] = g_sel[--g_nsel]; return 1; }
    const TfaGambit *g = gambit(id);
    if (!g || g_nsel >= MAX_SEL || tfa_points_used() + g->cost > max_points) return 0;
    g_sel[g_nsel++] = id;
    return 1;
}
static uint32_t bonus_of(const TfaGambit *const *list, int n, int drop) {
    uint32_t v = 1000;
    for (int i = 0; i < n; i++) v += 10u * (drop ? list[i]->drop : list[i]->score);
    return v;
}
uint32_t tfa_score_bonus(void) {
    const TfaGambit *l[MAX_SEL]; int n = 0;
    for (int i = 0; i < g_nsel; i++) if ((l[n] = gambit(g_sel[i]))) n++;
    return bonus_of(l, n, 0);
}
uint32_t tfa_drop_bonus(void) {
    const TfaGambit *l[MAX_SEL]; int n = 0;
    for (int i = 0; i < g_nsel; i++) if ((l[n] = gambit(g_sel[i]))) n++;
    return bonus_of(l, n, 1);
}

void tfa_begin(uint32_t mission) {
    int tier, s = tfa_season_of_mission(mission, &tier);
    g_ncur = 0;
    g_cur_level = 0;
    if (s < 0) return;
    int lo, hi;
    tfa_tier_range(tier, &lo, &hi);
    if (mission == g_prep_mission && g_prep_level >= lo && g_prep_level <= hi) {
        g_cur_level = g_prep_level;
        for (int i = 0; i < g_nsel; i++) if ((g_cur[g_ncur] = gambit(g_sel[i]))) g_ncur++;
    } else {
        g_cur_level = lo;            /* clash_scale.minimum: el servidor sin un nivel elegido */
    }
}

static int sum_of(int type, int side, int index) {
    int v = 0;
    for (int i = 0; i < g_ncur; i++)
        if (g_cur[i]->type == type && g_cur[i]->side == side && index >= 0 && index < 8) v += g_cur[i]->val[index];
    return v;
}
float tfa_stat_mul(int side, int stat) {
    if (!g_ncur) return 1.0f;
    int v = 100 + sum_of(1, side, stat);
    return v < 0 ? 0.0f : (float)v / 100.0f;
}
int tfa_elem_add(int side, int elem) { return g_ncur ? sum_of(2, side, elem) : 0; }
int tfa_ail_add(int side, int ail) { return g_ncur ? sum_of(3, side, ail) : 0; }
float tfa_heal_mul(int side) {
    if (!g_ncur) return 1.0f;
    int v = 100 + sum_of(5, side, 0);
    return v < 0 ? 0.0f : (float)v / 100.0f;
}
int tfa_chain_cap(void) {
    int cap = 0;
    for (int i = 0; i < g_ncur; i++)
        if (g_cur[i]->type == 4 && (!cap || g_cur[i]->val[0] < cap)) cap = g_cur[i]->val[0];
    return cap;
}

void tfa_scale(uint32_t *hp, uint32_t *atk, uint32_t *def, uint32_t *mag, uint32_t *spr, uint8_t *level) {
    if (!g_cur_level) return;
    uint32_t ref = *level, L = (uint32_t)g_cur_level;
    if (ref > 1) {
        uint64_t h = (uint64_t)*hp * L * L / ((uint64_t)ref * ref);
        *hp = h < 1 ? 1 : (uint32_t)h;
        uint32_t *v[4] = { atk, def, mag, spr };
        for (int i = 0; i < 4; i++) { uint64_t x = (uint64_t)*v[i] * L / ref; *v[i] = x < 1 ? 1 : (uint32_t)x; }
    }
    *level = (uint8_t)L;
}

/* exvius_fortuna.draw: 3 distintos por peso, cantidad × premio / 1000 (mín. 1) */
static int draw(int tier, uint32_t mult, TfaItem out[3]) {
    const Fortune *pool[16];
    int n = 0;
    for (uint32_t i = 0; i < g_nf && n < 16; i++) if (g_fortune[i].tier == tier) pool[n++] = &g_fortune[i];
    int got = 0;
    while (got < 3 && n > 0) {
        uint32_t total = 0;
        for (int i = 0; i < n; i++) total += pool[i]->weight;
        if (!total) break;
        uint32_t r = (uint32_t)(((uint64_t)(unsigned)rand() << 16 ^ (unsigned)rand()) % total);
        for (int i = 0; i < n; i++) {
            if (r < pool[i]->weight) {
                uint64_t c = (uint64_t)pool[i]->count * mult / 1000;
                out[got].kind = pool[i]->kind;
                out[got].rare = pool[i]->rare;
                out[got].pad = 0;
                out[got].id = pool[i]->id;
                out[got].count = c < 1 ? 1 : (uint32_t)c;
                got++;
                pool[i] = pool[--n];
                break;
            }
            r -= pool[i]->weight;
        }
    }
    return got;
}

int tfa_complete(uint32_t mission, uint64_t max_turn_damage, int deaths, TfaGrant grant, TfaResult *out) {
    int tier, s = tfa_season_of_mission(mission, &tier);
    if (s < 0) return 0;
    State *st = &g_st[s];
    if (st->claimed) { st->nslots = 0; st->claimed = 0; st->nqueue = 0; }
    const TfaGambit *l[MAX_SEL];
    for (int i = 0; i < g_ncur; i++) l[i] = g_cur[i];
    uint32_t score_bonus = bonus_of(l, g_ncur, 0), drop_bonus = bonus_of(l, g_ncur, 1);
    if (st->ncand) {                     /* candidatos sin elegir: el nuevo lote espera en la cola */
        if (st->nqueue < QUEUE) { st->qn[st->nqueue] = (uint8_t)draw(tier, drop_bonus, st->queue[st->nqueue]); st->nqueue++; }
    } else {
        st->ncand = (uint8_t)draw(tier, drop_bonus, st->cand);
    }
    int level = g_cur_level ? g_cur_level : (tier == 1 ? 1 : (tier - 1) * 20);
    int prev = st->rewarded, items = 0;
    for (int lv = prev + 1; lv <= level; lv++)
        for (uint32_t i = 0; i < g_nl; i++)
            if (g_lv[i].season == s && g_lv[i].level == lv && g_lv[i].kind) {
                grant(g_lv[i].kind, g_lv[i].id, (int)g_lv[i].count);
                items++;
            }
    if (level > prev) {
        st->rewarded = (uint8_t)level;
        char title[44];
        snprintf(title, sizeof(title), "%.24s: Level Rewards", g_season[s].name);
        mail_deliver(0x71000000u + (uint32_t)s * 128u + (uint32_t)level, title, 0, NULL, NULL, NULL);
    }
    if (level > st->best_level) st->best_level = (uint8_t)level;
    uint64_t dmg = max_turn_damage / 100000;
    uint32_t score = (uint32_t)tier * 10000u + (uint32_t)(dmg < 30000 ? dmg : 30000) + (deaths == 0 ? 10000u : 0u);
    score = (uint32_t)((uint64_t)score * score_bonus / 1000);
    if (out) {
        out->score = score;
        out->best = st->best_score;
        out->new_best = score > st->best_score;
        out->level = level;
        out->prev_level = prev;
        out->n_level_items = items;
    }
    if (score > st->best_score) st->best_score = score;
    if (out) out->best = st->best_score;
    return 1;
}

int tfa_capacity(void) { return (int)g_cap; }
int tfa_candidates(int s, TfaItem out[3]) { memcpy(out, g_st[s].cand, sizeof(g_st[s].cand)); return g_st[s].ncand; }
int tfa_slots(int s, TfaItem out[4]) { memcpy(out, g_st[s].slot, sizeof(g_st[s].slot)); return g_st[s].claimed ? 0 : g_st[s].nslots; }

static void next_batch(State *st) {
    st->ncand = 0;
    if (st->nqueue) {
        memcpy(st->cand, st->queue[0], sizeof(st->cand));
        st->ncand = st->qn[0];
        memmove(st->queue[0], st->queue[1], sizeof(st->queue[0]) * (QUEUE - 1));
        memmove(st->qn, st->qn + 1, QUEUE - 1);
        st->nqueue--;
    }
}

int tfa_pick(int s, int c, int replace) {
    State *st = &g_st[s];
    if (c < 0 || c >= st->ncand) return 0;
    if (replace < 0) {
        if (st->nslots >= g_cap || st->nslots >= 4) return 0;   /* lleno: hay que cambiar uno */
        st->slot[st->nslots++] = st->cand[c];
    } else {
        if (replace >= st->nslots) return 0;
        st->slot[replace] = st->cand[c];
    }
    next_batch(st);
    return 1;
}

/* tfa_fix con la elección vacía: da lo de los huecos y termina (los candidatos sin elegir se pierden) */
int tfa_collect(int s, TfaGrant grant) {
    State *st = &g_st[s];
    if (st->claimed || !st->nslots) return 0;
    for (int i = 0; i < st->nslots; i++) grant(st->slot[i].kind, st->slot[i].id, (int)st->slot[i].count);
    int n = st->nslots;
    st->claimed = 1;
    st->ncand = 0;
    st->nqueue = 0;
    return n;
}

int tfa_any_pending(void) {
    for (uint32_t s = 0; s < g_ns; s++) if (g_st[s].ncand) return (int)s;
    return -1;
}

const char *tfa_item_name(const TfaItem *it, char *buf, int size, const char *(*namer)(int, uint32_t)) {
    for (uint32_t i = 0; i < g_nf; i++)
        if (g_fortune[i].kind == it->kind && g_fortune[i].id == it->id) {
            snprintf(buf, (size_t)size, "%.30s x%u", g_fortune[i].name, (unsigned)it->count);
            char *p = strstr(buf, " (");          /* «EX Coin (1000) x1000»: el nombre trae la cantidad base */
            if (p) { char *q = strchr(p, ')'); if (q) memmove(p, q + 1, strlen(q + 1) + 1); }
            return buf;
        }
    snprintf(buf, (size_t)size, "%.24s x%u", namer ? namer(it->kind, it->id) : "?", (unsigned)it->count);
    return buf;
}

void tfa_write(FILE *f) {
    uint32_t n = g_ns;
    fwrite("TFA1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    fwrite(g_st, sizeof(State), n, f);
}
void tfa_read(FILE *f) {
    char tag[4];
    uint32_t n = 0;
    memset(g_st, 0, sizeof(g_st));
    long at = ftell(f);
    if (fread(tag, 1, 4, f) != 4 || memcmp(tag, "TFA1", 4) || fread(&n, 4, 1, f) != 1 || n > MAX_SEASONS) {
        fseek(f, at, SEEK_SET);
        return;
    }
    if (fread(g_st, sizeof(State), n, f) != n) memset(g_st, 0, sizeof(g_st));
}
