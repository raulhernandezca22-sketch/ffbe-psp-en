/* Retos: ver spchal.h. */
#include "spchal.h"
#include "challenges.h"
#include "missions.h"

#include <stdlib.h>
#include <string.h>

extern uint32_t g_gil;

#define GROUPS 8
static struct { uint32_t id, kind; char name[32]; } g_groups[GROUPS];
static int g_ngroups, g_nrows;
static SpRow *g_rows;
static uint64_t *g_prog;          /* progress_value(<familia>/<grupo>/<reto>) */
static uint8_t *g_claim;          /* claimed/<grupo>/<reto> */
static uint64_t g_gil_got;        /* archivo TOTAL_GIL_GET */
/* páginas del panel: premios extra («COMPLETED» y «L1»..«L8») con sus nombres y si ya se cobraron */
#define PANELS 8
static struct {
    uint32_t group, schedule, page;
    char desc[64], moogle[64], code[9][96], label[9][5][40];
    uint16_t claimed;             /* bit k = premio extra k cobrado */
} g_panels[PANELS];
static int g_npanels;
static uint32_t g_crafts;         /* TOTAL_CRAFT_ITEM + EQUIP + ABILITY */

int spchal_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t ng = 0, nr = 0;
    int ok = fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FSP3", 4) && fread(&ng, 4, 1, f) == 1 &&
             fread(&nr, 4, 1, f) == 1 && ng <= GROUPS && nr < 4096;
    for (uint32_t g = 0; ok && g < ng; g++)
        ok = fread(&g_groups[g].id, 4, 1, f) == 1 && fread(&g_groups[g].kind, 4, 1, f) == 1 && fread(g_groups[g].name, 32, 1, f) == 1;
    if (ok) {
        g_rows = calloc(nr, sizeof(SpRow));
        g_prog = calloc(nr, sizeof(uint64_t));
        g_claim = calloc(nr, 1);
        ok = g_rows && g_prog && g_claim;
        for (uint32_t i = 0; ok && i < nr; i++) {   /* 792 B en el archivo */
            SpRow *r = &g_rows[i];
            ok = fread(&r->id, 4, 1, f) == 1 && fread(&r->group, 4, 1, f) == 1 && fread(&r->order, 4, 1, f) == 1 &&
                 fread(&r->cond, 2, 1, f) == 1 && fread(&r->chain, 1, 1, f) == 1 && fread(&r->rank, 1, 1, f) == 1 &&
                 fread(&r->max, 8, 1, f) == 1 && fread(r->param, 64, 1, f) == 1 && fread(r->reward, 128, 1, f) == 1 &&
                 fread(r->name, 64, 1, f) == 1 && fread(r->desc, 512, 1, f) == 1;
            r->param[63] = r->reward[127] = r->name[63] = r->desc[511] = 0;
        }
    }
    uint32_t np = 0;
    if (ok && fread(&np, 4, 1, f) == 1)
        for (uint32_t k = 0; k < np && k < PANELS; k++) {
            ok = fread(&g_panels[k].group, 4, 1, f) == 1 && fread(&g_panels[k].schedule, 4, 1, f) == 1 &&
                 fread(&g_panels[k].page, 4, 1, f) == 1 && fread(g_panels[k].desc, 64, 1, f) == 1 &&
                 fread(g_panels[k].moogle, 64, 1, f) == 1 && fread(g_panels[k].code, 96 * 9, 1, f) == 1 &&
                 fread(g_panels[k].label, 40 * 45, 1, f) == 1;
            if (!ok) break;
            g_npanels = (int)k + 1;
        }
    fclose(f);
    if (!ok) { free(g_rows); free(g_prog); free(g_claim); g_rows = NULL; g_prog = NULL; g_claim = NULL; return 0; }
    g_ngroups = (int)ng;
    g_nrows = (int)nr;
    return 1;
}

int spchal_group_count(void) { return g_ngroups; }

static int panel_of(int g) {
    for (int k = 0; k < g_npanels; k++) if (g_panels[k].group == spchal_group_id(g)) return k;
    return -1;
}

/* página del panel (0..) y cuántas tiene su horario; -1 si el grupo no es una página del panel */
int spchal_panel_page(int g, int *pages) {
    int k = panel_of(g);
    if (k < 0) return -1;
    int n = 0;
    for (int j = 0; j < g_npanels; j++) n += g_panels[j].schedule == g_panels[k].schedule;
    if (pages) *pages = n;
    return (int)g_panels[k].page;
}

/* el grupo de la página `page` del mismo horario que `g` (o -1) */
int spchal_panel_sibling(int g, int page) {
    int k = panel_of(g);
    if (k < 0) return -1;
    for (int j = 0; j < g_npanels; j++)
        if (g_panels[j].schedule == g_panels[k].schedule && (int)g_panels[j].page == page)
            for (int h = 0; h < g_ngroups; h++) if (g_groups[h].id == g_panels[j].group) return h;
    return -1;
}

const char *spchal_panel_desc(int g) { int k = panel_of(g); return k < 0 ? "" : g_panels[k].desc; }
const char *spchal_panel_moogle(int g) { int k = panel_of(g); return k < 0 ? "" : g_panels[k].moogle; }
const char *spchal_extra_code(int g, int e) { int k = panel_of(g); return k < 0 || e < 0 || e > 8 ? "" : g_panels[k].code[e]; }
const char *spchal_extra_label(int g, int e, int n) {
    int k = panel_of(g);
    return k < 0 || e < 0 || e > 8 || n < 0 || n > 4 ? "" : g_panels[k].label[e][n];
}
uint32_t spchal_group_id(int g) { return g >= 0 && g < g_ngroups ? g_groups[g].id : 0; }
const char *spchal_group_name(int g) { return g >= 0 && g < g_ngroups ? g_groups[g].name : ""; }
int spchal_group_kind(int g) { return g >= 0 && g < g_ngroups ? (int)g_groups[g].kind : 0; }
const SpRow *spchal_row(int i) { return i >= 0 && i < g_nrows ? &g_rows[i] : NULL; }
int spchal_claimed(int i) { return i >= 0 && i < g_nrows && g_claim[i]; }

int spchal_rows(int g, int *out, int max) {
    int n = 0;
    for (int i = 0; i < g_nrows && n < max; i++) if (g_rows[i].group == spchal_group_id(g)) out[n++] = i;
    return n;
}

/* _quest_matches: sin parámetro o «*» vale cualquiera; si no, el id tiene que estar en la lista «a@b@…» */
static int matches(const SpRow *r, const char *param) {
    if (!r->param[0] || !strcmp(r->param, "*")) return 1;
    if (!param || !param[0]) return 0;
    size_t n = strlen(param);
    for (const char *p = r->param; *p;) {
        const char *e = strchr(p, '@');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len == n && !memcmp(p, param, n)) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

static void bump(int i, uint64_t gain) {
    uint64_t v = g_prog[i] + gain;
    if (g_rows[i].max && v > g_rows[i].max) v = g_rows[i].max;
    g_prog[i] = v;
}

/* score_quest_action(code, amount, param, best) */
void spchal_score(int code, uint64_t amount, const char *param, int best) {
    if (!amount) return;
    for (int i = 0; i < g_nrows; i++) {
        if (g_rows[i].cond != code || !matches(&g_rows[i], param)) continue;
        if (best) { if (amount > g_prog[i]) bump(i, amount - g_prog[i]); }
        else bump(i, amount);
    }
}

/* apply_progress con «equip» (PROGRESS_ACTIONS: 11, 12 y 36 a la vez, uno por petición) y unit_equip: 13 si
 * cambia la materia y queda alguna puesta */
void spchal_equip(int materia_set) {
    spchal_score(11, 1, NULL, 0);
    spchal_score(12, 1, NULL, 0);
    spchal_score(36, 1, NULL, 0);
    if (materia_set) spchal_score(13, 1, NULL, 0);
}

void spchal_craft(int count) { if (count > 0) g_crafts += (uint32_t)count; }

void gil_gain(uint32_t amount) {   /* add_currency('gil') → record_archive TOTAL_GIL_GET */
    g_gil += amount;
    g_gil_got += amount;
}

/* score_completed_quest_mission: 15 / 42 con la misión; 23 / 26 / 27 usos de LB, magia y esper; 20 por elemento;
 * 39 / 50 mayor daño de un turno y 40 daño total (el mejor); cadenas 24 / 25 */
void spchal_mission_clear(uint32_t mission, uint64_t max_turn_damage, uint64_t total_damage) {
    char id[16];
    snprintf(id, sizeof(id), "%u", (unsigned)mission);
    spchal_score(15, 1, id, 0);
    spchal_score(42, 1, id, 0);
    ChTotals t;
    ch_totals(&t);
    spchal_score(23, (uint64_t)t.lb, NULL, 0);
    spchal_score(26, (uint64_t)t.magic, NULL, 0);
    spchal_score(27, (uint64_t)t.esper, NULL, 0);
    for (int e = 1; e <= 8; e++) {
        char el[4];
        snprintf(el, sizeof(el), "%d", e);
        spchal_score(20, (uint64_t)t.elem[e], el, 0);
    }
    spchal_score(39, max_turn_damage, NULL, 1);
    spchal_score(50, max_turn_damage, NULL, 1);
    spchal_score(40, total_damage, NULL, 1);
    for (int i = 0; i < g_nrows; i++) {
        SpRow *r = &g_rows[i];
        if (!r->chain) continue;
        int element = r->chain & 4, scope = r->chain & 3;
        uint64_t turn = (uint64_t)(element ? t.max_elem_chain : t.max_chain);
        uint64_t total = (uint64_t)(element ? t.total_elem_chains : t.total_chains);
        uint64_t amount = scope == 1 ? turn : (turn > total ? turn : total);
        if (scope == 3) bump(i, amount);
        else if (amount > g_prog[i]) bump(i, amount - g_prog[i]);
    }
}

/* player_progress: 7 y 41 salen del archivo (contadores de por vida); 15 / 42 de máximo 1 con una misión ya
 * superada cuentan como hechos */
uint64_t spchal_progress(int i) {
    if (i < 0 || i >= g_nrows) return 0;
    const SpRow *r = &g_rows[i];
    uint64_t v = g_prog[i];
    if (r->cond == 7 && g_crafts > v) v = g_crafts;
    if (r->cond == 41 && g_gil_got > v) v = g_gil_got;
    if ((r->cond == 15 || r->cond == 42) && r->max == 1 && r->param[0] >= '0' && r->param[0] <= '9') {
        int m = missions_index_of((uint32_t)strtoul(r->param, NULL, 10));
        if (m >= 0 && progress_cleared((uint32_t)m)) v = 1;
    }
    return r->max && v > r->max ? r->max : v;
}

/* Lo que la PSP no tiene: amigos (6, 14, 17), invocar unidades (5), fusionar y despertar unidades (28, 29, 38),
 * despertar habilidades (1), arena y coliseo (2, 3, 8). 42 mira un id que no es de ninguna misión (82015101):
 * tampoco avanza en el repo. */
int spchal_possible(int i) {
    const SpRow *r = spchal_row(i);
    if (!r) return 0;
    switch (r->cond) {
    case 1: case 2: case 3: case 5: case 6: case 8: case 14: case 17: case 28: case 29: case 38: return 0;
    case 42: return missions_index_of((uint32_t)strtoul(r->param, NULL, 10)) >= 0;
    default: return 1;
    }
}

/* casilla hecha: el progreso llegó al máximo (ClearFlag; lo mismo mira `panel_extra` del repo).
 * Forzado por la PSP (decidido por el usuario, 27 nov 2026): una casilla que la PSP no puede hacer (amigos, invocar,
 * arena, coliseo, fusión, despertar) cuenta como hecha para las líneas, el tablero y la página, pero su premio no se da */
static int tile_done(int g, int order) {
    for (int i = 0; i < g_nrows; i++)
        if (g_rows[i].group == spchal_group_id(g) && (int)g_rows[i].order == order)
            return !spchal_possible(i) || (g_rows[i].max && spchal_progress(i) >= g_rows[i].max);
    return 0;
}

/* líneas hechas del tablero: 3 filas, 3 columnas y 2 diagonales (DispOrder 1..9) */
int spchal_lines_done(int g) {
    static const uint8_t L[8][3] = {{1, 2, 3}, {4, 5, 6}, {7, 8, 9}, {1, 4, 7}, {2, 5, 8}, {3, 6, 9}, {1, 5, 9}, {3, 5, 7}};
    int n = 0;
    for (int l = 0; l < 8; l++) n += tile_done(g, L[l][0]) && tile_done(g, L[l][1]) && tile_done(g, L[l][2]);
    return n;
}

/* premio extra e (0 «COMPLETED», 1..8 «Lines Completed: e»): 2 cobrado, 1 se puede cobrar, 0 aún no.
 * PANEL_QUEST_LINE_COMPLETE_e del cliente = «Lines Completed: e» (líneas hechas en total) */
int spchal_extra_state(int g, int e) {
    int k = panel_of(g);
    if (k < 0 || e < 0 || e > 8 || !g_panels[k].code[e][0]) return 0;
    if (g_panels[k].claimed & (1u << e)) return 2;
    if (e == 0) {
        for (int o = 1; o <= 9; o++) if (!tile_done(g, o)) return 0;
        return 1;
    }
    return spchal_lines_done(g) >= e;
}

int spchal_extra_claim(int g, int e, void (*grant)(int kind, uint32_t id, uint32_t count)) {
    if (spchal_extra_state(g, e) != 1) return 0;
    int k = panel_of(g);
    for (const char *p = g_panels[k].code[e]; *p;) {
        unsigned a = 0, b = 0, c = 0;
        int n = sscanf(p, "%u:%u:%u", &a, &b, &c);
        if (n == 2) grant((int)a, 0, b);
        else if (n >= 3) grant((int)a, b, c);
        const char *q = strchr(p, ',');
        if (!q) break;
        p = q + 1;
    }
    g_panels[k].claimed |= (uint16_t)(1u << e);
    return 1;
}

/* sgPanelQuestScene::isPageFullyRedeemed: las 9 casillas y los 9 premios extra cobrados */
int spchal_page_redeemed(int g) {
    int k = panel_of(g);
    if (k < 0) return 0;
    for (int i = 0; i < g_nrows; i++) if (g_rows[i].group == g_panels[k].group && !g_claim[i] && spchal_possible(i)) return 0;
    for (int e = 0; e < 9; e++) if (g_panels[k].code[e][0] && !(g_panels[k].claimed & (1u << e))) return 0;
    return 1;
}

int spchal_claimable(int g) {
    int n = 0;
    for (int e = 0; e < 9; e++) n += spchal_extra_state(g, e) == 1;
    for (int i = 0; i < g_nrows; i++)
        if (g_rows[i].group == spchal_group_id(g) && !g_claim[i] && g_rows[i].max && spchal_progress(i) >= g_rows[i].max) n++;
    return n;
}

/* claim_sp_challenge / claim_panel_quest: si está hecho y sin cobrar, da su dX6cor8j (lista «tipo:id:cantidad»
 * separada por comas; «tipo:cantidad» para gil) y lo marca */
int spchal_claim(int i, void (*grant)(int kind, uint32_t id, uint32_t count)) {
    const SpRow *r = spchal_row(i);
    if (!r || g_claim[i] || !r->max || spchal_progress(i) < r->max) return 0;
    for (const char *p = r->reward; *p;) {
        unsigned a = 0, b = 0, c = 0;
        int n = sscanf(p, "%u:%u:%u", &a, &b, &c);
        if (n == 2) grant((int)a, 0, b);
        else if (n >= 3) grant((int)a, b, c);
        const char *e = strchr(p, ',');
        if (!e) break;
        p = e + 1;
    }
    g_claim[i] = 1;
    return 1;
}

void spchal_write(FILE *f) {
    fwrite("SPC1", 4, 1, f);
    uint32_t n = (uint32_t)g_nrows;
    fwrite(&n, 4, 1, f);
    for (int i = 0; i < g_nrows; i++) {
        fwrite(&g_rows[i].id, 4, 1, f);
        fwrite(&g_claim[i], 1, 1, f);
        fwrite(&g_prog[i], 8, 1, f);
    }
    fwrite(&g_gil_got, 8, 1, f);
    fwrite(&g_crafts, 4, 1, f);
    fwrite("PQX1", 4, 1, f);   /* premios extra del panel cobrados */
    uint32_t np = (uint32_t)g_npanels;
    fwrite(&np, 4, 1, f);
    for (int k = 0; k < g_npanels; k++) {
        fwrite(&g_panels[k].group, 4, 1, f);
        fwrite(&g_panels[k].claimed, 2, 1, f);
    }
}

void spchal_read(FILE *f) {
    char magic[4];
    uint32_t n = 0;
    if (g_prog) memset(g_prog, 0, sizeof(uint64_t) * (size_t)g_nrows);
    if (g_claim) memset(g_claim, 0, (size_t)g_nrows);
    g_gil_got = 0;
    g_crafts = 0;
    for (int k = 0; k < g_npanels; k++) g_panels[k].claimed = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "SPC1", 4) || fread(&n, 4, 1, f) != 1) return;
    for (uint32_t k = 0; k < n; k++) {
        uint32_t id;
        uint8_t claim;
        uint64_t prog;
        if (fread(&id, 4, 1, f) != 1 || fread(&claim, 1, 1, f) != 1 || fread(&prog, 8, 1, f) != 1) return;
        for (int i = 0; i < g_nrows; i++)
            if (g_rows[i].id == id) { g_claim[i] = claim; g_prog[i] = prog; }
    }
    if (fread(&g_gil_got, 8, 1, f) != 1) g_gil_got = 0;
    if (fread(&g_crafts, 4, 1, f) != 1) g_crafts = 0;
    char pm[4];
    uint32_t np = 0;
    size_t got = fread(pm, 1, 4, f);
    if (got != 4 || memcmp(pm, "PQX1", 4)) { if (got) fseek(f, -(long)got, SEEK_CUR); return; }
    if (fread(&np, 4, 1, f) != 1) return;
    for (uint32_t j = 0; j < np && j < 64; j++) {
        uint32_t gid;
        uint16_t cl;
        if (fread(&gid, 4, 1, f) != 1 || fread(&cl, 2, 1, f) != 1) return;
        for (int k = 0; k < g_npanels; k++) if (g_panels[k].group == gid) g_panels[k].claimed = cl;
    }
}

/* solo para las compilaciones de prueba: el reto queda hecho */
void spchal_debug_done(int i) { if (i >= 0 && i < g_nrows && g_prog) g_prog[i] = g_rows[i].max; }
