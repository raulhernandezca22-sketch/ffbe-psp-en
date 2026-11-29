/* Expediciones: reglas de exvius_actions_expedition.py del repo y del cliente (sgExpdMst). Ver expedition.h y
 * docs-analisis.md, «Expediciones». */
#include <stdlib.h>
#include <string.h>
#include <psprtc.h>
#include "expedition.h"
#include "items.h"

_Static_assert(sizeof(ExpdMst) == 208, "ExpdMst");

typedef struct __attribute__((packed)) { uint32_t id, title, series; uint8_t base, magic[4], pad[3]; } ExpdUnit;
typedef struct __attribute__((packed)) { uint32_t cat; uint16_t n, pad; uint32_t items[12]; } ExpdPool;
typedef struct __attribute__((packed)) { uint16_t id, points; ExMat rew[4]; } ExpdMile;

static ExpdMst *g_mst;
static ExpdDiff *g_diff;
static ExpdUnit *g_unit;
static ExpdPool *g_pool;
static ExpdMile *g_mile;
static uint32_t g_n, g_nd, g_nu, g_np, g_nm, g_const[10];

static const uint16_t TUTORIAL[3] = {1, 2, 3};   /* expeditions.json tutorial_chain */
#define TM_ID 102                                /* «TM Expedition» (Moogle Cave, tipo 3) */

static struct {
    ExQuest q[EX_SLOTS];
    uint8_t nq, unlocked, normal_started, tm_seeded;
    uint32_t next_free;
    uint16_t cursor, pad;
    uint32_t completed[4];        /* bit por id (1..127) */
    uint32_t att_day;
    uint8_t att_count, pad2[3];
    uint32_t week, points;
    uint8_t claimed, pad3[3];
} S;

int expedition_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char m[4];
    uint32_t h[6];
    int ok = fread(m, 1, 4, f) == 4 && !memcmp(m, "FEX1", 4) && fread(h, 4, 6, f) == 6 && fread(g_const, 4, 10, f) == 10;
    if (ok) {
        g_n = h[0]; g_nd = h[1]; g_nu = h[2]; g_np = h[3]; g_nm = h[4];
        g_mst = malloc(sizeof(ExpdMst) * g_n);
        g_diff = malloc(sizeof(ExpdDiff) * g_nd);
        g_unit = malloc(sizeof(ExpdUnit) * g_nu);
        g_pool = malloc(sizeof(ExpdPool) * (g_np + 1));
        g_mile = malloc(sizeof(ExpdMile) * (g_nm + 1));
        ok = g_mst && g_diff && g_unit && g_pool && g_mile &&
             fread(g_mst, sizeof(ExpdMst), g_n, f) == g_n && fread(g_diff, sizeof(ExpdDiff), g_nd, f) == g_nd &&
             fread(g_unit, sizeof(ExpdUnit), g_nu, f) == g_nu && fread(g_pool, sizeof(ExpdPool), g_np, f) == g_np &&
             fread(g_mile, sizeof(ExpdMile), g_nm, f) == g_nm;
    }
    fclose(f);
    if (!ok) g_n = 0;
    return ok;
}

int expd_count(void) { return (int)g_n; }
uint32_t expd_const(int i) { return i >= 0 && i < 10 ? g_const[i] : 0; }
const ExpdMst *expd_mst(uint16_t id) {
    for (uint32_t i = 0; i < g_n; i++) if (g_mst[i].id == id) return &g_mst[i];
    return NULL;
}
const ExpdDiff *expd_diff(int id) {
    for (uint32_t i = 0; i < g_nd; i++) if (g_diff[i].id == id) return &g_diff[i];
    return NULL;
}
static const ExpdUnit *unit_row(uint32_t id) {
    int lo = 0, hi = (int)g_nu - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_unit[mid].id == id) return &g_unit[mid];
        if (g_unit[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* segundos desde 1970 (UTC): sceRtcGetCurrentTick cuenta microsegundos desde el año 1 */
uint32_t expd_now(void) {
    u64 tick;
    if (sceRtcGetCurrentTick(&tick) < 0) return 0;
    return (uint32_t)(tick / 1000000ULL - 62135596800ULL);
}
/* el día y la semana del repo: cambian a las 04:00 UTC (la semana, el jueves) */
static uint32_t day_of(uint32_t t) { return (t - 14400) / 86400; }
static uint32_t week_of(uint32_t t) { return (t - 14400) / 604800; }

static int done(uint16_t id) { return id < 128 && (S.completed[id / 32] >> (id % 32)) & 1; }
static void set_done(uint16_t id) { if (id < 128) S.completed[id / 32] |= 1u << (id % 32); }
static int is_tutorial(uint16_t id) { return id == TUTORIAL[0] || id == TUTORIAL[1] || id == TUTORIAL[2]; }

static ExQuest *add_quest(uint16_t mst) {
    if (S.nq >= EX_SLOTS) return NULL;
    ExQuest *q = &S.q[S.nq++];
    memset(q, 0, sizeof(*q));
    q->mst = mst;
    q->status = 1;
    return q;
}
static void drop_quest(int i) {
    if (i < 0 || i >= S.nq) return;
    memmove(&S.q[i], &S.q[i + 1], sizeof(ExQuest) * (size_t)(S.nq - i - 1));
    S.nq--;
}

int expd_unlocked(void) { return S.unlocked; }
int expd_quest_count(void) { return S.nq; }
ExQuest *expd_quest(int i) { return i >= 0 && i < S.nq ? &S.q[i] : NULL; }
uint32_t expd_next_free(void) { return S.next_free; }

static void new_offers(void);

int expd_tick(int rank) {
    (void)rank;
    uint32_t now = expd_now();
    if (week_of(now) != S.week) { S.week = week_of(now); S.points = 0; S.claimed = 0; }
    if (day_of(now) != S.att_day) { S.att_day = day_of(now); S.att_count = 0; }
    int just = 0;
    if (!S.unlocked && done(TUTORIAL[2])) { S.unlocked = 1; just = 1; }
    if (!S.unlocked) {
        /* expedition_info: sin nada a la vista, la primera del tutorial que falte */
        if (!S.nq) {
            uint16_t id = TUTORIAL[2];
            for (int i = 0; i < 3; i++) if (!done(TUTORIAL[i])) { id = TUTORIAL[i]; break; }
            add_quest(id);
        }
        return just;
    }
    if (!S.tm_seeded && expd_mst(TM_ID)) {   /* la TM está siempre (ver docs: decisión de la PSP) */
        S.tm_seeded = 1;
        add_quest(TM_ID);
    }
    if (!S.normal_started) {   /* el primer catálogo normal es aparte de las del tutorial */
        S.normal_started = 1;
        S.next_free = 0;
    }
    int normal = 0;
    for (int i = 0; i < S.nq; i++) if (S.q[i].mst != TM_ID && !is_tutorial(S.q[i].mst)) normal++;
    if (!normal && S.next_free <= now) {   /* sin ofertas y con el refresco gratis disponible */
        new_offers();
        S.next_free = now + 24 * 3600;
    }
    return just;
}

/* expedition_refresh: se quedan las que van en camino y la TM; entran EXPEDITION_MAX_AVAILABLE del cursor
 * (ids que no son del tutorial ni la TM, en orden) */
static void new_offers(void) {
    for (int i = S.nq - 1; i >= 0; i--)
        if (S.q[i].status != 2 && S.q[i].mst != TM_ID) drop_quest(i);
    uint16_t ids[128];
    int n = 0;
    for (uint32_t i = 0; i < g_n && n < 128; i++)
        if (!is_tutorial(g_mst[i].id) && g_mst[i].id != TM_ID && !g_mst[i].attempts) ids[n++] = g_mst[i].id;
    if (!n) return;
    int avail = (int)g_const[2];
    for (int i = 0; i < avail && i < n; i++) add_quest(ids[(S.cursor + i) % n]);
    S.cursor = (uint16_t)((S.cursor + avail) % n);
}

const char *expd_refresh(int pay, const ExpdHooks *h) {
    if (!S.unlocked) return "Finish the first expeditions";
    uint32_t now = expd_now();
    if (pay == 0) {
        if (now < S.next_free) return "The free refresh isn't ready";
    } else if (pay == 1) {
        if (h->have(50, 1) < (int)g_const[4]) return "Not enough lapis";
        h->spend(50, 1, (int)g_const[4]);
    } else {
        if (h->have(23, g_const[5]) < 1) return "No Expedition Refresh ticket";
        h->spend(23, g_const[5], 1);
    }
    new_offers();
    if (pay == 0) S.next_free = now + 24 * 3600;   /* AUTHORED_REFRESH_SECONDS */
    return NULL;
}

int expd_attempts_left(const ExpdMst *m) {
    if (!m || !m->attempts) return -1;
    uint32_t now = expd_now();
    int used = day_of(now) == S.att_day ? S.att_count : 0;
    return m->attempts > used ? m->attempts - used : 0;
}

int expd_busy(uint32_t unit) {
    int n = 0;
    for (int i = 0; i < S.nq; i++)
        if (S.q[i].status == 2)
            for (int k = 0; k < S.q[i].nunits; k++) n += S.q[i].units[k] == unit;
    return n;
}
int expd_ongoing(void) {
    int n = 0;
    for (int i = 0; i < S.nq; i++) n += S.q[i].status == 2;
    return n;
}

int expd_unit_bonus(const ExpdMst *m, uint32_t unit) {
    const ExpdUnit *u = unit_row(unit);
    int b = 0;
    for (int i = 0; i < m->nbonus && i < 4; i++) {
        const ExBonus *x = &m->bonus[i];
        int ok = 0;
        if (x->type == 0) {   /* puede llevar esa categoría de equipo */
            uint32_t mask[2];
            ok = x->a < 64 && items_unit_types(unit, mask) && ((mask[x->a / 32] >> (x->a % 32)) & 1);
        } else if (x->type >= 1 && x->type <= 4) ok = u && u->magic[x->type - 1] >= x->a;
        else if (x->type == 5) ok = u && u->title == x->a;
        if (ok) b += x->bonus;
    }
    return b;
}

float expd_unit_rate(const ExpdMst *m, uint32_t unit, const uint32_t stats[6]) {
    if (!m || !m->challenge) return 0;
    float sum = 0;
    for (int i = 0; i < 6; i++) sum += (float)((int64_t)stats[i] * m->w[i]);
    float r = sum / (float)m->challenge + (float)expd_unit_bonus(m, unit);
    if (r > (float)m->maxc) r = (float)m->maxc;
    return r;
}

int expd_rate(const ExpdMst *m, const float *unit_rates, int n, int cons) {
    if (!m) return 0;
    if (m->type == 3) return 100;
    int r = 0;
    for (int i = 0; i < n; i++) r += (int)unit_rates[i];
    if (cons) r += m->cons_bonus;
    return r > 100 ? 100 : r;
}

const char *expd_start_block(int slot, const uint32_t *units, int n, int cons, const ExpdHooks *h, uint32_t gil) {
    ExQuest *q = expd_quest(slot);
    const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
    const ExpdDiff *d = m ? expd_diff(m->diff) : NULL;
    if (!q || !m || !d || q->status != 1) return "Not available";
    if (n < 1) return "Choose at least one unit";
    if (n > m->units) return "Too many units";
    if (expd_ongoing() >= (int)g_const[3]) return "Too many expeditions ongoing";
    if (expd_attempts_left(m) == 0) return "No attempts left today";
    for (int i = 0; i < n; i++) {
        for (int k = 0; k < i; k++) if (units[k] == units[i]) return "Same unit twice";
        if (h->owned(units[i]) - expd_busy(units[i]) < 1) return "Unit in expedition";
    }
    if (m->required) {   /* la unidad requerida (por su serie) */
        int has = 0;
        for (int i = 0; i < n; i++) {
            const ExpdUnit *u = unit_row(units[i]);
            has |= u && u->series == m->required;
        }
        if (!has) return "Required unit missing";
    }
    if (gil < m->gil) return "Not enough gil";
    if (cons && m->cons_id && h->have(m->cons_kind, m->cons_id) < m->cons_count) return "Not enough items";
    return NULL;
}

const char *expd_start(int slot, const uint32_t *units, int n, int cons, int rate, const ExpdHooks *h) {
    ExQuest *q = expd_quest(slot);
    const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
    const char *why = expd_start_block(slot, units, n, cons, h, (uint32_t)h->have(30, 0));
    if (why) return why;
    const ExpdDiff *d = expd_diff(m->diff);
    h->spend(30, 0, (int)m->gil);
    if (cons && m->cons_id) h->spend(m->cons_kind, m->cons_id, m->cons_count);
    if (m->attempts) {
        uint32_t now = expd_now();
        if (day_of(now) != S.att_day) { S.att_day = day_of(now); S.att_count = 0; }
        S.att_count++;
    }
    uint32_t now = expd_now();
    q->status = 2;
    q->start = now;
    q->end = now + d->duration;
#ifdef TEST_EXPD   /* prueba: 360 veces más rápido (la TM en 40 s) */
    q->end = now + d->duration / 360 + 1;
#endif
    q->rate = (uint8_t)rate;
    q->cons = cons && m->cons_id;
    q->nunits = (uint8_t)n;
    for (int i = 0; i < EX_UNITS; i++) q->units[i] = i < n ? units[i] : 0;
    return NULL;
}

const char *expd_accelerate(int slot, int n, const ExpdHooks *h) {
    ExQuest *q = expd_quest(slot);
    const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
    if (!q || !m || q->status != 2) return "Not travelling";
    if (m->trust[0] || m->type == 3) return "This expedition can't be accelerated";   /* Moogle Cave */
    uint32_t now = expd_now();
    if (q->end <= now) return "Already complete";
    uint32_t step = g_const[1], left = q->end - now;
    if (n < 1 || (uint32_t)n > (left + step - 1) / step) n = (int)((left + step - 1) / step);
    if (h->have(23, g_const[0]) < n) return "No Expedition Accelerator";
    h->spend(23, g_const[0], n);
    q->end = left > (uint32_t)n * step ? q->end - (uint32_t)n * step : now;
    return NULL;
}

void expd_recall(int slot) {   /* expedition_recall: se quita sin devolver nada */
    ExQuest *q = expd_quest(slot);
    if (q && q->status == 2) drop_quest(slot);
}

static int pool_pick(uint32_t cat, uint32_t *out) {
    for (uint32_t i = 0; i < g_np; i++)
        if (g_pool[i].cat == cat && g_pool[i].n) { *out = g_pool[i].items[rand() % g_pool[i].n]; return 1; }
    return 0;
}

/* _expedition_rewards: las categorías de muestra salen como objetos al azar de su bolsa, de uno en uno */
static void add_rewards(ExpdResult *r, const ExMat *src, int n, int bonus, int mult) {
    for (int i = 0; i < n; i++) {
        uint32_t pick;
        if (src[i].kind == 20 && pool_pick(src[i].id, &pick)) {
            for (int k = 0; k < src[i].count && r->n < EX_RES_MAX; k++) {
                pool_pick(src[i].id, &pick);
                r->item[r->n] = (ExMat){pick, (uint16_t)mult, 20, 0};
                r->bonus[r->n++] = (uint8_t)bonus;
            }
        } else if (r->n < EX_RES_MAX) {
            r->item[r->n] = src[i];
            r->item[r->n].count = (uint16_t)(src[i].count * mult);
            r->bonus[r->n++] = (uint8_t)bonus;
        }
    }
}

int expd_end(int slot, const ExpdHooks *h, ExpdResult *res, int (*trust_add_cb)(uint32_t unit, int points)) {
    ExQuest *q = expd_quest(slot);
    const ExpdMst *m = q ? expd_mst(q->mst) : NULL;
    const ExpdDiff *d = m ? expd_diff(m->diff) : NULL;
    memset(res, 0, sizeof(*res));
    if (!q || !m || !d || q->status != 2 || q->end > expd_now()) return 0;
    res->mst = m->id;
    int tm = m->trust[0] != 0;
    res->success = tm || rand() % 10000 < q->rate * 100;
    res->grade = 3;
    if (res->success && !tm) {
        int draw = rand() % 100;
        res->grade = draw < (int)g_const[8] ? 1 : draw < (int)(g_const[8] + g_const[7]) ? 2 : 3;
    }
    if (res->success) {
        add_rewards(res, m->rew, m->nrew, 0, 1);
        add_rewards(res, m->rel, m->nrel, 0, 1);
        if (res->grade < 3) add_rewards(res, m->rew, m->nrew, 1, res->grade == 1 ? 2 : 1);   /* el extra del grado */
        for (int i = 0; i < res->n; i++) h->grant(res->item[i].kind, res->item[i].id, res->item[i].count);
    }
    res->exp = d->duration * g_const[9] / 3600;
    if (!res->exp) res->exp = 1;
    res->nunits = q->nunits;
    for (int i = 0; i < q->nunits; i++) {
        res->units[i] = q->units[i];
        h->add_exp(q->units[i], res->exp);
        if (tm && trust_add_cb) {   /* TMR por la rareza base (en %: × 10 décimas; ver docs) */
            const ExpdUnit *u = unit_row(q->units[i]);
            int r = u && u->base >= 1 ? u->base : 7;
            int k = r - 1 < 7 ? r - 1 : 6;
            res->trust[i] = trust_add_cb(q->units[i], m->trust[k] * 10);
        }
    }
    res->points = res->success ? d->points : 0;
    S.points += (uint32_t)res->points;
    set_done(m->id);
    uint16_t next = m->next;
    if (is_tutorial(next) && done(next)) next = 0;
    drop_quest(slot);
    if (tm) add_quest(m->id);          /* la TM vuelve a la lista */
    else if (next) add_quest(next);    /* la siguiente del tutorial */
    return 1;
}

uint32_t expd_week_points(void) { return week_of(expd_now()) == S.week ? S.points : 0; }
uint32_t expd_week_reset(void) { return (week_of(expd_now()) + 1) * 604800 + 14400; }
int expd_mile_count(void) {
    int n = 0;
    for (uint32_t i = 0; i < g_nm; i++) n += g_mile[i].id < 100;
    return n;
}
int expd_mile(int i, int *points, const ExMat **rew, int *nrew) {
    if (i < 0 || (uint32_t)i >= g_nm || g_mile[i].id >= 100) return 0;
    const ExpdMile *ml = &g_mile[i];
    if (ml->id == 3 && (week_of(expd_now()) % 2))   /* _milestones: el 3 cambia en las semanas impares */
        for (uint32_t k = 0; k < g_nm; k++) if (g_mile[k].id == 103) ml = &g_mile[k];
    if (points) *points = ml->points;
    if (rew) *rew = ml->rew;
    if (nrew) { int n = 0; while (n < 4 && ml->rew[n].kind) n++; *nrew = n; }
    if ((S.claimed >> i) & 1 && week_of(expd_now()) == S.week) return 2;
    return expd_week_points() >= ml->points ? 1 : 0;
}
int expd_mile_claim(int i, const ExpdHooks *h) {
    const ExMat *rew;
    int n, pts;
    if (expd_mile(i, &pts, &rew, &n) != 1) return 0;
    for (int k = 0; k < n; k++) h->grant(rew[k].kind, rew[k].id, rew[k].count);
    S.claimed |= (uint8_t)(1u << i);
    return 1;
}

void expedition_write(FILE *f) {
    uint32_t n = sizeof(S);
    fwrite("EXP1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    fwrite(&S, sizeof(S), 1, f);
}
void expedition_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "EXP1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    if (fread(&n, 4, 1, f) != 1) return;
    memset(&S, 0, sizeof(S));
    if (n == sizeof(S)) { if (fread(&S, sizeof(S), 1, f) != 1) memset(&S, 0, sizeof(S)); }
    else fseek(f, (long)n, SEEK_CUR);
    if (S.nq > EX_SLOTS) S.nq = 0;
}
