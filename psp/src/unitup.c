#include "unitup.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static UnitUp *g_units;
static ClassUp *g_cls;
static Sacrifice *g_sac;
static TrustRow *g_trw;
static NvEx *g_nvx;
static uint32_t g_nu, g_nc, g_ns, g_nt, g_nx;

int unitup_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char m[4];
    uint32_t h[5] = {0, 0, 0, 0, 0};
    int ok = fread(m, 4, 1, f) == 1 && !memcmp(m, "FUU", 3);
    uint32_t nh = ok ? (uint32_t)(m[3] - '1' + 3) : 0;   /* FUU1 3, FUU2 4, FUU3 5 */
    ok = ok && nh <= 5 && fread(h, 4, nh, f) == nh;
    if (ok) {
        g_units = malloc(sizeof(UnitUp) * h[0]);
        g_cls = malloc(sizeof(ClassUp) * (h[1] + 1));
        g_sac = malloc(sizeof(Sacrifice) * (h[2] + 1));
        ok = g_units && g_cls && g_sac && fread(g_units, sizeof(UnitUp), h[0], f) == h[0] &&
             fread(g_cls, sizeof(ClassUp), h[1], f) == h[1] && fread(g_sac, sizeof(Sacrifice), h[2], f) == h[2];
        if (ok) { g_nu = h[0]; g_nc = h[1]; g_ns = h[2]; }
        g_trw = malloc(sizeof(TrustRow) * (h[3] + 1));
        if (ok && g_trw && fread(g_trw, sizeof(TrustRow), h[3], f) == h[3]) g_nt = h[3];
        g_nvx = malloc(sizeof(NvEx) * (h[4] + 1));
        if (ok && g_nvx && fread(g_nvx, sizeof(NvEx), h[4], f) == h[4]) g_nx = h[4];
    }
    fclose(f);
    return ok;
}

const UnitUp *unitup_unit(uint32_t id) {
    uint32_t lo = 0, hi = g_nu;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (g_units[mid].id == id) return &g_units[mid];
        if (g_units[mid].id < id) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

const ClassUp *unitup_classup(uint32_t id) {
    for (uint32_t i = 0; i < g_nc; i++) if (g_cls[i].from == id) return &g_cls[i];
    return NULL;
}

static const Sacrifice *sac_key(uint32_t key) {
    uint32_t lo = 0, hi = g_ns;
    while (key && lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (g_sac[mid].key == key) return &g_sac[mid];
        if (g_sac[mid].key < key) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

/* exvius_actions.sacrifice: la fila de la unidad, de su grupo NV (JPW8Vs40) o de su serie (woghJa61) */
const Sacrifice *unitup_sacrifice(uint32_t id) {
    const UnitUp *u = unitup_unit(id);
    const Sacrifice *s = sac_key(id);
    if (!s && u) s = sac_key(u->nv_group);
    if (!s && u) s = sac_key(u->series);
    return s;
}

uint32_t unitup_mix_exp(uint32_t id, uint32_t total_exp) {
    static const uint32_t BONUS[8] = {0, 100, 200, 500, 1000, 1500, 3000, 5000};
    const UnitUp *u = unitup_unit(id);
    if (!u) return 0;
    uint32_t own = u->use_type == 1 ? total_exp : (uint32_t)(total_exp / 2.5);
    return own + u->mix_adj + BONUS[u->rarity < 8 ? u->rarity : 0];
}

/* ---- confianza. player_state del repo: affinity_points [TMR, STMR] por unidad; los moogles traen sus puntos
 * (grant_unit: 904000101 1 %, 904000104 5 %, 904000105 10 %, 906000104 STMR 50 %, 906000105 STMR 100 %) y son
 * comodines (affinity_info «70:0:0:1000:0:0:0»). */
#define TR_MAX 2048
typedef struct { uint32_t id; uint16_t pts[2]; uint8_t claimed, pad[3]; } TrState;   /* 12 B */
static TrState g_trs[TR_MAX];
static int g_trs_n;
static const struct { uint32_t id; uint16_t pts[2]; } MOOGLES[] = {
    {904000101, {10, 0}}, {904000104, {50, 0}}, {904000105, {100, 0}}, {906000104, {0, 500}}, {906000105, {0, 1000}},
    {906000103, {0, 1000}}};   /* 906000103: el de los premios EX (atado a su unidad en el original; aquí comodín) */

int trust_moogle(uint32_t id) {
    for (unsigned i = 0; i < sizeof(MOOGLES) / sizeof(MOOGLES[0]); i++) if (MOOGLES[i].id == id) return (int)i + 1;
    return 0;
}

const TrustDesc *trust_desc(uint32_t id, int ch) {
    static const TrustDesc WILD = {70, 0, 0, 0, 1000, 0};
    int m = trust_moogle(id);
    if (m) return MOOGLES[m - 1].pts[ch] ? &WILD : NULL;
    uint32_t lo = 0, hi = g_nt;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (g_trw[mid].id == id) return g_trw[mid].ch[ch].kind ? &g_trw[mid].ch[ch] : NULL;
        if (g_trw[mid].id < id) lo = mid + 1; else hi = mid;
    }
    return NULL;
}

static TrState *tr_state(uint32_t id, int create) {
    for (int i = 0; i < g_trs_n; i++) if (g_trs[i].id == id) return &g_trs[i];
    if (!create || g_trs_n >= TR_MAX) return NULL;
    memset(&g_trs[g_trs_n], 0, sizeof(TrState));
    g_trs[g_trs_n].id = id;
    return &g_trs[g_trs_n++];
}

uint16_t trust_points(uint32_t id, int ch) {
    int m = trust_moogle(id);
    if (m) return MOOGLES[m - 1].pts[ch];
    TrState *s = tr_state(id, 0);
    return s ? s->pts[ch] : 0;
}

int trust_add(uint32_t id, int ch, int gain, void (*grant)(int kind, uint32_t id, int count)) {
    const TrustDesc *t = trust_desc(id, ch);
    /* advance_unit_trust: la TMR sin premio en el registro también sube (hasta 1000, sin premio) */
    static const TrustDesc NONE = {0, 0, 0, 0, 1000, 0};
    if (!t && ch == 0 && !trust_moogle(id)) t = &NONE;
    if (trust_moogle(id) || gain <= 0 || !t || t->kind == 71 || !t->req) return 0;
    TrState *s = tr_state(id, 1);
    if (!s) return 0;
    int before = s->pts[ch], after = before + gain > t->req ? t->req : before + gain;
    s->pts[ch] = (uint16_t)after;
    if (after >= t->req && t->kind && t->kind != 70 && !(s->claimed & (1 << ch))) {   /* el premio de la maestría, una vez */
        s->claimed |= (uint8_t)(1 << ch);
        if (grant) grant(t->kind, t->item, t->count ? t->count : 1);
    }
    return after - before;
}

int trust_fusion_gain(uint32_t base, int ch, const uint32_t *mats, const int *last, int n) {
    const UnitUp *bu = unitup_unit(base);
    /* el STMR solo en unidades de 7★ (o los moogles 906) */
    if (ch == 1 && !(base / 1000000 == 906) && (!bu || bu->rarity < 7)) return 0;
    const TrustDesc *t = trust_desc(base, ch);
    int have = trust_points(base, ch);
    if (!t || t->kind == 71 || !t->req || have >= t->req) return 0;
    int gain = 0;
    for (int i = 0; i < n; i++) {
        const TrustDesc *s = trust_desc(mats[i], ch);
        if (!s || s->kind == 71) continue;
        /* un duplicado dona si su premio es el mismo; un comodín (70) siempre */
        if (s->kind != 70 && (s->kind != t->kind || s->item != t->item || s->count != t->count)) continue;
        int owned = trust_moogle(mats[i]) ? trust_points(mats[i], ch) : (last[i] ? trust_points(mats[i], ch) : 0);
        if (trust_moogle(mats[i])) gain += owned;   /* getMixTrustPoint: el comodín dona lo que trae */
        else if (!s->req || owned < s->req) gain += owned + s->mix;
    }
    return have + gain > t->req ? t->req - have : gain;
}

void trust_move(uint32_t from, uint32_t to) {
    if (trust_moogle(from)) return;
    TrState *a = tr_state(from, 0);
    if (!a) return;
    TrState *b = tr_state(to, 1);
    if (b) for (int c = 0; c < 2; c++) {
        if (a->pts[c] > b->pts[c]) b->pts[c] = a->pts[c];
        b->claimed |= a->claimed;
    }
    a = tr_state(from, 0);
    if (a) { a->pts[0] = a->pts[1] = 0; }
}

void trust_clear(uint32_t id) {
    TrState *s = tr_state(id, 0);
    if (s) s->pts[0] = s->pts[1] = 0;   /* el premio ya cobrado sigue cobrado */
}

void trust_write(FILE *f) {
    fwrite("TRU1", 4, 1, f);
    uint32_t n = (uint32_t)g_trs_n;
    fwrite(&n, 4, 1, f);
    fwrite(g_trs, sizeof(TrState), (size_t)g_trs_n, f);
}

void trust_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "TRU1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    if (fread(&n, 4, 1, f) != 1) return;
    g_trs_n = 0;
    for (uint32_t i = 0; i < n; i++) {
        TrState s;
        if (fread(&s, sizeof(s), 1, f) != 1) break;
        if (g_trs_n < TR_MAX) g_trs[g_trs_n++] = s;
    }
}

/* ---- EX de las NV (nv_ex_level del repo, 0..3) */
#define NVX_MAX 1024
static struct { uint32_t id; uint32_t level; } g_nvs[NVX_MAX];
static int g_nvs_n;

int nvex_level(uint32_t id) {
    for (int i = 0; i < g_nvs_n; i++) if (g_nvs[i].id == id) return (int)g_nvs[i].level;
    return 0;
}

void nvex_set(uint32_t id, int level) {
    for (int i = 0; i < g_nvs_n; i++) if (g_nvs[i].id == id) { g_nvs[i].level = (uint32_t)level; return; }
    if (level > 0 && g_nvs_n < NVX_MAX) { g_nvs[g_nvs_n].id = id; g_nvs[g_nvs_n].level = (uint32_t)level; g_nvs_n++; }
}

static const NvEx *nvex_row(uint32_t group, int level) {
    for (uint32_t i = 0; i < g_nx; i++) if (g_nvx[i].group == group && g_nvx[i].level == level) return &g_nvx[i];
    return NULL;
}

const NvEx *nvex_next(uint32_t id) {
    const UnitUp *u = unitup_unit(id);
    if (!u || !u->nv_group) return NULL;
    int lv = nvex_level(id);
    return lv < 3 ? nvex_row(u->nv_group, lv + 1) : NULL;
}

void nvex_stats(uint32_t id, uint32_t *add6) {
    const UnitUp *u = unitup_unit(id);
    int lv = nvex_level(id);
    for (int k = 1; u && u->nv_group && k <= lv; k++) {
        const NvEx *r = nvex_row(u->nv_group, k);
        for (int s = 0; r && s < 6; s++) add6[s] += r->stats[s];
    }
}

void nvex_write(FILE *f) {
    fwrite("NVX1", 4, 1, f);
    uint32_t n = (uint32_t)g_nvs_n;
    fwrite(&n, 4, 1, f);
    fwrite(g_nvs, 8, (size_t)g_nvs_n, f);
}

void nvex_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "NVX1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    if (fread(&n, 4, 1, f) != 1) return;
    g_nvs_n = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t p[2];
        if (fread(p, 8, 1, f) != 1) break;
        if (g_nvs_n < NVX_MAX) { g_nvs[g_nvs_n].id = p[0]; g_nvs[g_nvs_n].level = p[1]; g_nvs_n++; }
    }
}
