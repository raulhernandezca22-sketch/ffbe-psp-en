/* Modos especiales del Vórtice: qué mazmorras son de cada modo (modes.dat, tools/build_modes.py) y el estado
 * que guarda la partida (la expedición RM en curso). */
#include "modes.h"
#include "items.h"

#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t dungeon; uint8_t mode, pad[3]; } ModeRow;
static ModeRow *g_rows;
static uint32_t g_nrows, g_ntower;
static uint32_t *g_tower;
RunState g_rm, g_sv;
typedef struct { uint32_t mission, area, base, schedule; } ParadeRow;
typedef struct { uint32_t schedule, key, points; char text[68]; } ParadeReward;
static ParadeRow *g_par;
static ParadeReward *g_rew;
static uint32_t g_npar, g_nrew;
#define MAX_BEST 1024
#define MAX_CLAIM 2048
static uint32_t g_best_id[MAX_BEST], g_best_score[MAX_BEST], g_nbest;
static uint32_t g_claim[MAX_CLAIM], g_nclaim;

int modes_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t n = 0;
    if (fread(magic, 1, 4, f) == 4 && !memcmp(magic, "FMD1", 4) && fread(&n, 4, 1, f) == 1 && n < 100000) {
        g_rows = (ModeRow *)malloc(n * sizeof(ModeRow) + 1);
        if (g_rows && fread(g_rows, sizeof(ModeRow), n, f) == n) g_nrows = n;
        uint32_t t = 0;
        if (fread(&t, 4, 1, f) == 1 && t < 10000) {
            g_tower = (uint32_t *)malloc(t * 4 + 4);
            if (g_tower && fread(g_tower, 4, t, f) == t) g_ntower = t;
        }
        uint32_t p = 0, r = 0;
        if (fread(&p, 4, 1, f) == 1 && p < 100000) {
            g_par = (ParadeRow *)malloc(p * sizeof(ParadeRow) + 1);
            if (g_par && fread(g_par, sizeof(ParadeRow), p, f) == p) g_npar = p;
            if (fread(&r, 4, 1, f) == 1 && r < 100000) {
                g_rew = (ParadeReward *)malloc(r * sizeof(ParadeReward) + 1);
                if (g_rew && fread(g_rew, sizeof(ParadeReward), r, f) == r) g_nrew = r;
            }
        }
    }
    fclose(f);
    return (int)g_nrows;
}

int modes_of_dungeon(uint32_t dungeon) {
    int lo = 0, hi = (int)g_nrows - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_rows[mid].dungeon == dungeon) return g_rows[mid].mode;
        if (g_rows[mid].dungeon < dungeon) lo = mid + 1; else hi = mid - 1;
    }
    return VM_NORMAL;
}

int modes_tower_count(void) { return (int)g_ntower; }
uint32_t modes_tower_floor(int i) { return i >= 0 && i < (int)g_ntower ? g_tower[i] : 0; }

int modes_parade(uint32_t mission, uint32_t *area, uint32_t *base, uint32_t *schedule) {
    int lo = 0, hi = (int)g_npar - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_par[mid].mission == mission) {
            if (area) *area = g_par[mid].area;
            if (base) *base = g_par[mid].base;
            if (schedule) *schedule = g_par[mid].schedule;
            return 1;
        }
        if (g_par[mid].mission < mission) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

uint32_t modes_parade_best(uint32_t mission) {
    for (uint32_t i = 0; i < g_nbest; i++) if (g_best_id[i] == mission) return g_best_score[i];
    return 0;
}

void modes_parade_set_best(uint32_t mission, uint32_t score) {
    for (uint32_t i = 0; i < g_nbest; i++)
        if (g_best_id[i] == mission) { if (score > g_best_score[i]) g_best_score[i] = score; return; }
    if (g_nbest < MAX_BEST) { g_best_id[g_nbest] = mission; g_best_score[g_nbest++] = score; }
}

uint32_t modes_parade_total(uint32_t area) {
    uint32_t sum = 0;
    for (uint32_t i = 0; i < g_nbest; i++) {
        uint32_t a = 0;
        if (modes_parade(g_best_id[i], &a, NULL, NULL) && a == area) sum += g_best_score[i];
    }
    return sum;
}

int modes_parade_claim(uint32_t schedule, uint32_t total, void (*grant)(const char *text)) {
    int n = 0;
    for (uint32_t i = 0; i < g_nrew; i++) {
        const ParadeReward *r = &g_rew[i];
        if (r->schedule != schedule || r->points > total) continue;
        int have = 0;
        for (uint32_t k = 0; k < g_nclaim && !have; k++) have = g_claim[k] == r->key;
        if (have || g_nclaim >= MAX_CLAIM) continue;
        g_claim[g_nclaim++] = r->key;
        if (grant) grant(r->text);
        n++;
    }
    return n;
}

/* save.dat (FSV versión 10, «FSV:»): 'RUN2' + RunState RM + RunState supervivencia, luego 'PRD1' + mejores de
 * Dark Visions y premios dados */
void modes_write(FILE *f) {
    fwrite("RUN2", 4, 1, f);
    fwrite(&g_rm, sizeof(g_rm), 1, f);
    fwrite(&g_sv, sizeof(g_sv), 1, f);
    fwrite("PRD1", 4, 1, f);
    fwrite(&g_nbest, 4, 1, f);
    for (uint32_t i = 0; i < g_nbest; i++) { fwrite(&g_best_id[i], 4, 1, f); fwrite(&g_best_score[i], 4, 1, f); }
    fwrite(&g_nclaim, 4, 1, f);
    fwrite(g_claim, 4, g_nclaim, f);
}

void modes_read(FILE *f) {
    char magic[4];
    memset(&g_rm, 0, sizeof(g_rm));
    memset(&g_sv, 0, sizeof(g_sv));
    g_nbest = g_nclaim = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "RUN2", 4)) return;
    if (fread(&g_rm, sizeof(g_rm), 1, f) != 1 || fread(&g_sv, sizeof(g_sv), 1, f) != 1) {
        memset(&g_rm, 0, sizeof(g_rm));
        memset(&g_sv, 0, sizeof(g_sv));
        return;
    }
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "PRD1", 4)) return;
    uint32_t n = 0;
    if (fread(&n, 4, 1, f) != 1 || n > MAX_BEST) return;
    for (uint32_t i = 0; i < n; i++) {
        if (fread(&g_best_id[i], 4, 1, f) != 1 || fread(&g_best_score[i], 4, 1, f) != 1) return;
        g_nbest = i + 1;
    }
    if (fread(&n, 4, 1, f) != 1 || n > MAX_CLAIM) return;
    if (fread(g_claim, 4, n, f) == n) g_nclaim = n;
}

/* ---- grupos aparte (special_party '8' y '11') ---- */
#include "espers.h"
extern uint32_t g_party_ids[6];
extern int g_esper_equipped;
typedef struct { uint32_t ids[6]; int32_t esper; uint8_t made, pad[3]; } SpParty;   /* 32 B */
static SpParty g_sp[2];
static uint32_t g_main_ids[6];
static int g_main_esper = -1;
int g_party_kind;

int party_kind_of_dungeon(uint32_t dungeon) {
    /* player_state.battle_party: {'12': '8', '50': '11'} por el modo de la misión */
    int m = modes_of_dungeon(dungeon);
    return m == VM_PARADE || m == VM_RM ? 8 : m == VM_CLASH ? 11 : 0;
}

static SpParty *sp(int kind) { return kind == 8 ? &g_sp[0] : kind == 11 ? &g_sp[1] : NULL; }

static int esper_index(int32_t id) {
    for (int i = 0; i < espers_count(); i++)
        if ((int32_t)esper_at(i)->id == id && esper_obtained(i)) return i;
    return -1;
}

static void sp_store(SpParty *s) {
    memcpy(s->ids, g_party_ids, sizeof(s->ids));
    s->esper = g_esper_equipped >= 0 ? (int32_t)esper_at(g_esper_equipped)->id : -1;
}

void party_switch(int kind) {
    if (kind == g_party_kind) return;
    if (g_party_kind == 0) { memcpy(g_main_ids, g_party_ids, sizeof(g_main_ids)); g_main_esper = g_esper_equipped; }
    else sp_store(sp(g_party_kind));
    if (kind == 0) {
        memcpy(g_party_ids, g_main_ids, sizeof(g_main_ids));
        g_esper_equipped = g_main_esper;
    } else {
        SpParty *s = sp(kind);
        if (!s) return;
        if (!s->made) {   /* special_party: copia de los mazos y del esper del grupo normal */
            memcpy(s->ids, g_main_ids, sizeof(s->ids));
            s->esper = g_main_esper >= 0 ? (int32_t)esper_at(g_main_esper)->id : -1;
            s->made = 1;
        }
        memcpy(g_party_ids, s->ids, sizeof(s->ids));
        g_esper_equipped = esper_index(s->esper);
    }
    g_party_kind = kind;
    items_loadout(kind);   /* equipo propio del grupo aparte (party['loadouts']) */
}

const uint32_t *party_main_ids(void) { return g_party_kind ? g_main_ids : g_party_ids; }

/* la unidad está en algún grupo (el normal o uno aparte): no se puede usar de material, convertir ni vender */
int party_uses(uint32_t id) {
    const uint32_t *main = party_main_ids();
    for (int i = 0; i < 6; i++) if (main[i] == id || g_party_ids[i] == id) return 1;
    for (int k = 0; k < 2; k++)
        for (int i = 0; g_sp[k].made && i < 6; i++) if (g_sp[k].ids[i] == id) return 1;
    return 0;
}

/* tras despertar: la unidad cambia de id en todos los grupos */
void party_replace(uint32_t from, uint32_t to) {
    uint32_t *main = g_party_kind ? g_main_ids : g_party_ids;
    for (int i = 0; i < 6; i++) {
        if (main[i] == from) main[i] = to;
        if (g_party_ids[i] == from) g_party_ids[i] = to;
        for (int k = 0; k < 2; k++) if (g_sp[k].ids[i] == from) g_sp[k].ids[i] = to;
    }
}
int party_main_esper(void) { return g_party_kind ? g_main_esper : g_esper_equipped; }

void party_special_write(FILE *f) {
    if (g_party_kind) sp_store(sp(g_party_kind));
    fwrite("SPT1", 4, 1, f);
    fwrite(g_sp, sizeof(g_sp), 1, f);
}

void party_special_read(FILE *f) {
    char magic[4];
    memset(g_sp, 0, sizeof(g_sp));
    g_party_kind = 0;
    items_loadout(0);
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "SPT1", 4) || fread(g_sp, sizeof(g_sp), 1, f) != 1)
        memset(g_sp, 0, sizeof(g_sp));
}
