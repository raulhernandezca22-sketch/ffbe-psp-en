/* Barra de moral, como MoraleBarManager (0x2396f30…) y sus tablas de reglas. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "morale.h"

typedef struct { uint32_t id; uint16_t cd; uint8_t player, pad; int32_t thr; } SkillRow;   /* 12 B */
typedef struct {
    uint32_t id;
    int32_t max, start;
    uint16_t first, count;
    int16_t up[8], down[8];   /* «a:b» de ATK, DEF, MAG, SPR */
    int32_t thr;
    uint8_t up_side, down_side, nskill, pad;
    SkillRow skill[6];
} MissionRow;   /* 128 B */
typedef struct { uint8_t type, side, n, zero; int32_t value; int32_t list[10]; } RuleRow;   /* 48 B */

static MissionRow *g_mis;
static RuleRow *g_rules;
static uint32_t g_nmis, g_nrules;
static const MissionRow *g_cur;
static int g_value, g_disp, g_flag;
static int g_rest[6];
static struct { int buff; const void *unit; } g_log[64];
static int g_nlog;

int morale_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t n = 0, r = 0;
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FMR1", 4) && fread(&n, 4, 1, f) == 1 && fread(&r, 4, 1, f) == 1 &&
        n < 10000 && r < 100000) {
        g_mis = malloc(n * sizeof(MissionRow) + 4);
        g_rules = malloc(r * sizeof(RuleRow) + 4);
        if (g_mis && g_rules && fread(g_mis, sizeof(MissionRow), n, f) == n && fread(g_rules, sizeof(RuleRow), r, f) == r) {
            g_nmis = n;
            g_nrules = r;
        }
    }
    fclose(f);
    return g_nmis > 0;
}

int morale_start(uint32_t mission) {
    g_cur = NULL;
    g_nlog = 0;
    g_flag = 0;
    int lo = 0, hi = (int)g_nmis - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_mis[mid].id == mission) { g_cur = &g_mis[mid]; break; }
        if (g_mis[mid].id < mission) lo = mid + 1; else hi = mid - 1;
    }
    if (!g_cur) return 0;
    /* initMission: máximo / 2 + MoraleBeforeBattleRuleMstList::getBonus, tope el máximo */
    g_value = g_cur->max / 2 + g_cur->start;
    if (g_value > g_cur->max) g_value = g_cur->max;
    g_disp = g_value;
    for (int i = 0; i < 6; i++) g_rest[i] = g_cur->skill[i].cd;   /* +8 = enfriamiento al empezar */
#ifdef TEST_MORALE   /* prueba: moral al 95 % y las habilidades listas */
    g_value = g_disp = g_cur->max * 95 / 100;
    for (int i = 0; i < 6; i++) g_rest[i] = 0;
#endif
    return 1;
}

int morale_on(void) { return g_cur != NULL; }
int morale_value(void) { return g_value; }
int morale_disp(void) { return g_disp; }
int morale_max(void) { return g_cur ? g_cur->max : 0; }

void morale_add(int v) {
    if (!g_cur) return;
    g_value += v;
    if (g_value > g_cur->max) g_value = g_cur->max;
    if (g_value < 0) g_value = 0;
}
void morale_sub(int v) { morale_add(-v); }

int morale_rule(int type, int param, int side) {
    if (!g_cur) return 0;
    int need = type >= 1 && type <= 6 && ((0x27 >> (type - 1)) & 1);     /* tipos 1, 2, 3, 6 miran el valor */
    int strict = type < 1 || type > 6 || ((0x1f >> (type - 1)) & 1);    /* 1..5 (y > 6): tiene que estar */
    for (int i = 0; i < g_cur->count; i++) {
        const RuleRow *r = &g_rules[g_cur->first + i];
        if (r->type != type || (r->side && r->side != side)) continue;
        if (!need) return r->value;
        int found = 0;
        for (int k = 0; k < r->n; k++) if (r->list[k] == param) found = 1;
        if (found || (!strict && r->zero)) return r->value;   /* sin tener que estar: la lista «0» vale para todo */
    }
    return 0;
}

int morale_buff_logged(int buff, const void *unit) {
    for (int i = 0; i < g_nlog; i++) if (g_log[i].buff == buff && g_log[i].unit == unit) return 1;
    if (g_nlog < 64) { g_log[g_nlog].buff = buff; g_log[g_nlog].unit = unit; g_nlog++; }
    return 0;
}

void morale_turn_begin(int turn) {
    if (!g_cur) return;
    g_nlog = 0;                 /* +0x60 = +0x58: el registro de buffs se vacía en cada cambio de turno */
    if (turn == 2) { g_disp = g_value; g_flag = 1; }
}

void morale_turn_end(void) {
    if (!g_cur || !g_flag) return;
    /* updateSkillTurn(true): baja un turno a las que pasan su umbral (del grupo: umbral < moral; enemigo: >) */
    for (int i = 0; i < g_cur->nskill; i++) {
        const SkillRow *s = &g_cur->skill[i];
        int past = s->player ? s->thr < g_disp : s->thr > g_disp;
        if (g_rest[i] >= 1 && past) g_rest[i]--;
    }
    g_flag = 0;
}

int morale_skill_count(void) { return g_cur ? g_cur->nskill : 0; }

void morale_skill(int i, uint32_t *id, int *cd, int *rest, int *thr, int *player) {
    const SkillRow *s = &g_cur->skill[i];
    if (id) *id = s->id;
    if (cd) *cd = s->cd;
    if (rest) *rest = g_rest[i];
    if (thr) *thr = s->thr;
    if (player) *player = s->player;
}

int morale_skill_ready(int i) {
    if (!g_cur || i < 0 || i >= g_cur->nskill || g_rest[i]) return 0;
    const SkillRow *s = &g_cur->skill[i];
    return s->player ? g_disp >= s->thr : g_disp <= s->thr;
}

void morale_skill_used(int i) { if (g_cur && i >= 0 && i < g_cur->nskill) g_rest[i] = g_cur->skill[i].cd; }

int morale_next_enemy_skill(void) {
    for (int i = 0; g_cur && i < g_cur->nskill; i++)
        if (!g_cur->skill[i].player && morale_skill_ready(i)) return i;
    return -1;
}

/* % de 0..200 (100 = mitad) de la moral que se ve */
static int moral_pct(void) { return g_cur && g_cur->max ? (int)((float)g_disp * 200.0f / (float)g_cur->max) : 0; }

/* MoraleBonusRuleMst::getBuffPer(tipo, %, del grupo, subida) */
static int buff_per(int stat, int pct, int player, int up) {
    int side = up ? g_cur->up_side : g_cur->down_side;
    if ((side == 1 && !player) || (side == 2 && player)) return 0;
    int diff = (player ^ up) ? 100 - pct : pct - 100;
    diff -= g_cur->thr;
    if (diff < 1) return 0;
    const int16_t *r = up ? g_cur->up : g_cur->down;
    if (!r[stat * 2] || !r[stat * 2 + 1]) return 0;
    return diff / r[stat * 2] * r[stat * 2 + 1];
}

int morale_buff_per(int stat, int player) {
    if (!g_cur || stat < 0 || stat > 3) return 0;
    int pct = moral_pct();
    return buff_per(stat, pct, player, 1) - buff_per(stat, pct, player, 0);
}

int morale_scale(int player, int step, int cap, int mode) {
    if (!g_cur) return 0;
    int pct = player ? moral_pct() : 200 - moral_pct();
    int v = mode == 2 ? 100 - pct : mode == 1 ? pct - 100 : mode == 0 ? abs(pct - 100) : 0;
    if (step < 1) return 0;
    if (v > cap) v = cap;
    if (v < 0) v = 0;
    return v / step;
}
