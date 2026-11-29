#include "gacha.h"

#include <stdlib.h>
#include <string.h>

typedef struct __attribute__((packed)) { char label[16]; uint16_t start, count; } Group;
typedef struct __attribute__((packed)) { uint8_t kind, rarity; uint16_t count; uint32_t id, weight; } PoolRow;

static Group *g_groups;
static uint16_t *g_gids;
static GachaBanner *g_banners;
static GachaOffer *g_offers;
static GachaTicket *g_tickets;
static uint32_t g_ng, g_nb, g_no, g_nt;
static char g_pool_path[256];

/* estado por estandarte (UserGachaInfo / UserGachaStepInfo del repo) */
typedef struct { uint32_t id; uint8_t step, laps; uint16_t period_count; uint32_t period, total; } State;
#define STATE_MAX 1024
static State g_state[STATE_MAX];
static int g_state_n;

int gacha_load(const char *dat, const char *pool) {
    FILE *f = fopen(dat, "rb");
    if (!f) return 0;
    char m[4];
    uint32_t h[4];
    int ok = 0;
    if (fread(m, 4, 1, f) == 1 && !memcmp(m, "FGA1", 4) && fread(h, 4, 4, f) == 4) {
        g_ng = h[0]; g_nb = h[1]; g_no = h[2]; g_nt = h[3];
        uint32_t nids = 0;
        g_groups = malloc(sizeof(Group) * g_ng);
        if (g_groups && fread(g_groups, sizeof(Group), g_ng, f) == g_ng) {
            for (uint32_t i = 0; i < g_ng; i++) nids += g_groups[i].count;
            g_gids = malloc(2 * (nids + 1));
            g_banners = malloc(sizeof(GachaBanner) * g_nb);
            g_offers = malloc(sizeof(GachaOffer) * (g_no + 1));
            g_tickets = malloc(sizeof(GachaTicket) * (g_nt + 1));
            ok = g_gids && g_banners && g_offers && g_tickets && fread(g_gids, 2, nids, f) == nids &&
                 fread(g_banners, sizeof(GachaBanner), g_nb, f) == g_nb &&
                 fread(g_offers, sizeof(GachaOffer), g_no, f) == g_no &&
                 fread(g_tickets, sizeof(GachaTicket), g_nt, f) == g_nt;
        }
    }
    fclose(f);
    if (!ok) { g_ng = g_nb = 0; return 0; }
    snprintf(g_pool_path, sizeof(g_pool_path), "%s", pool);
    return 1;
}

int gacha_group_count(void) { return (int)g_ng; }
const char *gacha_group_label(int g) { return g >= 0 && g < (int)g_ng ? g_groups[g].label : ""; }
int gacha_group_size(int g) { return g >= 0 && g < (int)g_ng ? g_groups[g].count : 0; }
int gacha_group_banner(int g, int i) {
    if (g < 0 || g >= (int)g_ng || i < 0 || i >= g_groups[g].count) return -1;
    return g_gids[g_groups[g].start + i];
}
int gacha_banner_count(void) { return (int)g_nb; }
const GachaBanner *gacha_banner(int b) { return b >= 0 && b < (int)g_nb ? &g_banners[b] : NULL; }
const GachaOffer *gacha_offer(int b, int o) {
    const GachaBanner *bn = gacha_banner(b);
    if (!bn || o < 0 || o >= bn->n) return NULL;
    return &g_offers[bn->first + o];
}

static State *state_of(uint32_t id, int create) {
    for (int i = 0; i < g_state_n; i++) if (g_state[i].id == id) return &g_state[i];
    if (!create || g_state_n >= STATE_MAX) return NULL;
    memset(&g_state[g_state_n], 0, sizeof(State));
    g_state[g_state_n].id = id;
    return &g_state[g_state_n++];
}

#ifdef TEST_WHEEL   /* prueba: el estandarte ya lleva n tiradas en total (milestone_bonus) */
void gacha_test_total(uint32_t id, uint32_t n) { State *s = state_of(id, 1); if (s) s->total = n; }
#endif

static uint32_t period_of(const GachaBanner *bn, uint32_t day);
/* tiradas de hoy (o de la semana) y en total: para enseñar daily_limit y milestone_bonus */
void gacha_used(int b, uint32_t day, int *period, uint32_t *total) {
    const GachaBanner *bn = gacha_banner(b);
    State *s = bn ? state_of(bn->id, 0) : NULL;
    *period = s && s->period == period_of(bn, day) ? s->period_count : 0;
    *total = s ? s->total : 0;
}

int gacha_step(int b) {
    const GachaBanner *bn = gacha_banner(b);
    State *s = bn ? state_of(bn->id, 0) : NULL;
    return s ? s->step : 0;
}

int gacha_tickets(int b, const GachaHooks *h, const GachaTicket **out, int max) {
    const GachaBanner *bn = gacha_banner(b);
    int n = 0;
    if (!bn || !bn->ticket_group) return 0;
    for (uint32_t i = 0; i < g_nt && n < max; i++)   /* del más raro al menos raro (roll_gacha: sorted … reverse) */
        if (g_tickets[i].group == bn->ticket_group && h->have(g_tickets[i].item_type, g_tickets[i].item) > 0)
            out[n++] = &g_tickets[i];
    for (int i = 0; i + 1 < n; i++)
        for (int j = i + 1; j < n; j++)
            if (out[j]->item > out[i]->item) { const GachaTicket *t = out[i]; out[i] = out[j]; out[j] = t; }
    return n;
}

static PoolRow *pool_read(uint32_t index, int *count) {
    *count = 0;
    if (index == 0xFFFFFFFFu) return NULL;
    FILE *f = fopen(g_pool_path, "rb");
    if (!f) return NULL;
    uint32_t off = 0, n = 0;
    PoolRow *rows = NULL;
    if (fseek(f, 8 + 4 * (long)index, SEEK_SET) == 0 && fread(&off, 4, 1, f) == 1 && fseek(f, (long)off, SEEK_SET) == 0 &&
        fread(&n, 4, 1, f) == 1 && n && n < 100000 && (rows = malloc(sizeof(PoolRow) * n)) != NULL &&
        fread(rows, sizeof(PoolRow), n, f) == n)
        *count = (int)n;
    else { free(rows); rows = NULL; }
    fclose(f);
    return rows;
}

int gacha_rates(int b, int o, uint8_t *kind, uint32_t *id, uint8_t *rarity, uint32_t *weight, int max) {
    const GachaOffer *of = gacha_offer(b, o);
    int n = 0;
    PoolRow *rows = of ? pool_read(of->pool, &n) : NULL;
    if (n > max) n = max;
    for (int i = 0; i < n; i++) { kind[i] = rows[i].kind; id[i] = rows[i].id; rarity[i] = rows[i].rarity; weight[i] = rows[i].weight; }
    free(rows);
    return n;
}

static uint32_t period_of(const GachaBanner *bn, uint32_t day) {
    return bn->weekly ? (day + 5) / 7 + 1 : day + 1;   /* 2000-01-03 fue lunes: semanas de lunes a domingo */
}

static const char *cost_blocked(const GachaOffer *of, const GachaTicket *t, const GachaHooks *h) {
    if (of->flags & GO_TICKET) {
        if (!t) return "No ticket";
        if (h->have(t->item_type, t->item) < 1) return "No ticket";
        return NULL;
    }
    if (!of->amount || of->kind == GK_FREE) return NULL;
    if (of->kind == GK_LAPIS) return h->have(50, 1) < (int)of->amount ? "Not enough lapis" : NULL;
    if (of->kind == GK_ITEM) return h->have(20, of->item_id) < (int)of->amount ? "Not enough items" : NULL;
    if (of->kind == GK_KEY) return h->have(23, of->item_id) < (int)of->amount ? "Not enough tickets" : NULL;
    if (of->kind == GK_FRIEND) return h->have(51, 1) < (int)of->amount ? "Not enough friend points" : NULL;
    return "Not on PSP";   /* puntos de amigo */
}

const char *gacha_blocked(int b, int o, const GachaTicket *ticket, uint32_t day, const GachaHooks *h) {
    const GachaBanner *bn = gacha_banner(b);
    const GachaOffer *of = gacha_offer(b, o);
    if (!bn || !of || (bn->flags & GB_UNSUPPORTED)) return "Not on PSP";
    State *s = state_of(bn->id, 0);
    if ((bn->flags & GB_STEPS) && of->step != (s ? s->step : 0)) return "Not this step";
    if (bn->purchase && s && s->total + 1 > bn->purchase) return "Purchase limit reached";
    if (bn->lap && s && s->laps >= bn->lap) return "Limit reached";
    uint32_t limit = bn->daily;
    if (limit && s && s->period == period_of(bn, day) && s->period_count + 1u > limit)
        return bn->weekly ? "Weekly limit reached" : "Daily limit reached";
    return cost_blocked(of, ticket, h);
}

static uint32_t rnd32(void) { return ((uint32_t)rand() << 16) ^ (uint32_t)rand(); }

static const PoolRow *pick(const PoolRow *rows, int n, int min_rarity) {
    uint64_t total = 0;
    for (int i = 0; i < n; i++) if (rows[i].rarity >= min_rarity) total += rows[i].weight;
    if (!total) return NULL;
    uint64_t r = (((uint64_t)rnd32() << 32) | rnd32()) % total, acc = 0;
    for (int i = 0; i < n; i++) {
        if (rows[i].rarity < min_rarity) continue;
        acc += rows[i].weight;
        if (r < acc) return &rows[i];
    }
    return NULL;
}

int gacha_pull(int b, int o, const GachaTicket *ticket, uint32_t day, const GachaHooks *h, GachaResult *res) {
    memset(res, 0, sizeof(*res));
    if (gacha_blocked(b, o, ticket, day, h)) return 0;
    const GachaBanner *bn = gacha_banner(b);
    const GachaOffer *of = gacha_offer(b, o);
    int n = 0, gn = 0;
    PoolRow *pool = pool_read(of->pool, &n);
    if (!pool) return 0;
    int draws = of->draws ? of->draws : 1;
    if (draws > GACHA_MAX_DRAWS) draws = GACHA_MAX_DRAWS;
    int g_rar = of->g_rar, has_slots = (of->flags & GO_SLOTS) != 0, g_cnt = of->g_cnt ? of->g_cnt : 1;
    int ticket_only = (of->flags & GO_TICKET) && bn->n == 1;
    /* la rareza del ticket es un piso (F_TICKET_MST 9fW0TePj); con ticket solo, todo el bote queda en ≥ esa */
    int floor_rar = 0;
    if (of->flags & GO_TICKET) {
        floor_rar = ticket->rarity;
        int any = 0;
        for (int i = 0; i < n; i++) any |= pool[i].rarity >= floor_rar;
        if (!any) { free(pool); return 0; }
        if (floor_rar > g_rar) g_rar = floor_rar;
    }
    PoolRow *gpool = NULL;
    if (of->g_pool != 0xFFFFFFFFu) gpool = pool_read(of->g_pool, &gn);
    /* huecos garantizados aparte (guarantee_slots) */
    PoolRow *slot[2] = {NULL, NULL};
    int sn[2] = {0, 0}, reserved = 0;
    for (int k = 0; k < 2; k++)
        if (of->slot_n[k]) { slot[k] = pool_read(of->slot_pool[k], &sn[k]); if (slot[k]) reserved += of->slot_n[k]; }
    if (reserved + (has_slots ? g_cnt : 0) > draws) { reserved = 0; has_slots = 0; }

    /* costo */
    if (of->flags & GO_TICKET) h->spend(ticket->item_type, ticket->item, 1);
    else if (of->amount && of->kind == GK_LAPIS) h->spend(50, 1, (int)of->amount);
    else if (of->amount && of->kind == GK_ITEM) h->spend(20, of->item_id, (int)of->amount);
    else if (of->amount && of->kind == GK_KEY) h->spend(23, of->item_id, (int)of->amount);
    else if (of->amount && of->kind == GK_FRIEND) h->spend(51, 1, (int)of->amount);

    const PoolRow *aw[GACHA_MAX_DRAWS];
    for (int i = 0; i < draws; i++) {
        aw[i] = pick(pool, n, ticket_only ? floor_rar : 0);
        if (!aw[i]) aw[i] = &pool[n - 1];
    }
    if (of->g_unit) {   /* guarantee.unit_id: si no salió, va en el primero */
        int got = 0;
        for (int i = 0; i < draws; i++) got |= aw[i]->kind == 10 && aw[i]->id == of->g_unit;
        if (!got) {
            static PoolRow fixed;
            fixed.kind = 10; fixed.id = of->g_unit; fixed.count = 1; fixed.rarity = 0;
            for (int i = 0; i < n; i++) if (pool[i].id == of->g_unit) fixed.rarity = pool[i].rarity;
            aw[0] = &fixed;
        }
    } else if (g_rar && !has_slots) {   /* «un 5★/NV garantizado»: el más bajo se cambia por uno de ≥ rareza */
        int got = 0, low = 0;
        for (int i = 0; i < draws; i++) {
            got |= aw[i]->rarity >= g_rar;
            if (aw[i]->rarity < aw[low]->rarity) low = i;
        }
        if (!got) { const PoolRow *p = pick(pool, n, g_rar); if (p) aw[low] = p; }
    }
    if (g_rar && has_slots) {   /* los g_cnt huecos antes de los reservados, del bote de la garantía */
        for (int i = draws - reserved - g_cnt; i < draws - reserved; i++) {
            const PoolRow *p = gpool ? pick(gpool, gn, g_rar) : pick(pool, n, g_rar);
            if (p && i >= 0) aw[i] = p;
        }
    }
    int cursor = draws - reserved;
    for (int k = 0; k < 2; k++)
        for (int c = 0; slot[k] && c < of->slot_n[k] && cursor < draws; c++, cursor++) {
            const PoolRow *p = pick(slot[k], sn[k], 0);
            if (p) aw[cursor] = p;
        }

    /* premios: unidades al grupo de unidades (una por cantidad), lo demás al inventario */
    for (int i = 0; i < draws && res->n < GACHA_MAX_DRAWS + 8; i++) {
        const PoolRow *p = aw[i];
        if (p->kind == 10) {
            for (int c = 0; c < (p->count ? p->count : 1) && res->n < GACHA_MAX_DRAWS + 8; c++) {
                res->got[res->n].kind = 10; res->got[res->n].id = p->id; res->got[res->n].count = 1;
                res->got[res->n].rarity = p->rarity; res->got[res->n].is_new = h->have(10, p->id) == 0;
                h->grant(10, p->id, 1);
                res->n++;
            }
        } else {
            res->got[res->n].kind = p->kind; res->got[res->n].id = p->id; res->got[res->n].count = p->count;
            res->got[res->n].rarity = 0; res->got[res->n].is_new = 0;
            h->grant(p->kind, p->id, p->count);
            res->n++;
        }
    }
    for (int k = 0; k < of->nrew && k < 4 && res->n < GACHA_MAX_DRAWS + 8; k++) {   /* bonus_rewards */
        res->got[res->n].kind = of->rew[k].kind; res->got[res->n].id = of->rew[k].id;
        res->got[res->n].count = of->rew[k].count; res->got[res->n].rarity = 0;
        res->got[res->n].is_new = of->rew[k].kind == 10 && h->have(10, of->rew[k].id) == 0;
        h->grant(of->rew[k].kind, of->rew[k].id, of->rew[k].count);
        res->n++;
    }
    State *s = state_of(bn->id, 1);
    if (s) {
        if (bn->ms_every && (s->total + 1) % bn->ms_every == 0 && bn->ms_kind && res->n < GACHA_MAX_DRAWS + 8) {
            res->got[res->n].kind = (uint8_t)bn->ms_kind; res->got[res->n].id = bn->ms_id;   /* milestone_bonus */
            res->got[res->n].count = bn->ms_count; res->got[res->n].rarity = 0; res->got[res->n].is_new = 0;
            h->grant((int)bn->ms_kind, bn->ms_id, bn->ms_count);
            res->n++;
            if (bn->ms2_kind && res->n < GACHA_MAX_DRAWS + 8) {
                res->got[res->n].kind = bn->ms2_kind; res->got[res->n].id = bn->ms2_id;
                res->got[res->n].count = bn->ms2_count; res->got[res->n].rarity = 0; res->got[res->n].is_new = 0;
                h->grant((int)bn->ms2_kind, bn->ms2_id, bn->ms2_count);
                res->n++;
            }
        }
        if (bn->flags & GB_STEPS) {   /* el step-up avanza y vuelve al primero tras el último */
            int steps = 0;
            for (int k = 0; k < bn->n; k++) if (g_offers[bn->first + k].step + 1 > steps) steps = g_offers[bn->first + k].step + 1;
            if (s->step + 1 >= steps) { s->step = 0; if (s->laps < 255) s->laps++; }
            else s->step++;
        }
        uint32_t per = period_of(bn, day);
        if (s->period != per) { s->period = per; s->period_count = 0; }
        s->period_count++;
        s->total++;
    }
    free(pool); free(gpool); free(slot[0]); free(slot[1]);
    return res->n;
}

int gacha_tutorial_done(void) { return state_of(0xFFFFFFFEu, 0) != NULL; }
void gacha_tutorial_set(void) { state_of(0xFFFFFFFEu, 1); }

void gacha_write(FILE *f) {
    fwrite("GCH1", 4, 1, f);
    uint32_t n = (uint32_t)g_state_n;
    fwrite(&n, 4, 1, f);
    fwrite(g_state, sizeof(State), (size_t)g_state_n, f);
}

void gacha_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "GCH1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    if (fread(&n, 4, 1, f) != 1) return;
    g_state_n = 0;
    for (uint32_t i = 0; i < n; i++) {
        State s;
        if (fread(&s, sizeof(s), 1, f) != 1) break;
        if (g_state_n < STATE_MAX) g_state[g_state_n++] = s;
    }
}
