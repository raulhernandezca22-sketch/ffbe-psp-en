/* Vision Cards: reglas del cliente (GameUtils::getVisionCardParamFromLv, VisionCardAbilityActCondMst) y del
 * servidor del repo (vision_card_mix, grant de tipo 27, NV invocada con su tarjeta). Ver vcards.h. */
#include <stdlib.h>
#include <string.h>
#include "vcards.h"

_Static_assert(sizeof(VCard) == 76, "VCard");

typedef struct __attribute__((packed)) { uint32_t card, ability, cond, desc; uint8_t level, pad[3]; } VAcq;
typedef struct __attribute__((packed)) { uint16_t pattern; uint8_t level, pad; uint32_t exp; } VExp;
typedef struct __attribute__((packed)) { uint8_t max_lv, level; uint16_t curve, rate, pad; } VGrow;
typedef struct __attribute__((packed)) {
    uint32_t id, title, series;
    uint8_t rarity, sex, roles, nsub;
    uint32_t sub[8];
} VUnit;
typedef struct __attribute__((packed)) { uint32_t unit, card; } VNv;

static VCard *g_c;
static VAcq *g_a;
static VExp *g_e;
static VGrow *g_g;
static VUnit *g_u;
static VNv *g_nv;
static char *g_txt;
static uint32_t g_nc, g_na, g_ne, g_ng, g_nu, g_nnv, g_ntxt;

#define VC_MAX 300
#define SLOT_MAX 256
static VCOwn g_own[VC_MAX];
static int g_nown;
static uint32_t g_slot[SLOT_MAX];
static int g_nslot;

int vcards_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char m[4];
    uint32_t h[8];
    int ok = fread(m, 1, 4, f) == 4 && !memcmp(m, "FVC1", 4) && fread(h, 4, 8, f) == 8;
    if (ok) {
        g_nc = h[0]; g_na = h[1]; g_ne = h[2]; g_ng = h[3]; g_nu = h[4]; g_nnv = h[5]; g_ntxt = h[6];
        g_c = malloc(sizeof(VCard) * g_nc); g_a = malloc(sizeof(VAcq) * g_na + 1);
        g_e = malloc(sizeof(VExp) * g_ne); g_g = malloc(sizeof(VGrow) * g_ng);
        g_u = malloc(sizeof(VUnit) * g_nu); g_nv = malloc(sizeof(VNv) * g_nnv + 1); g_txt = malloc(g_ntxt + 1);
        ok = g_c && g_a && g_e && g_g && g_u && g_nv && g_txt &&
             fread(g_c, sizeof(VCard), g_nc, f) == g_nc && fread(g_a, sizeof(VAcq), g_na, f) == g_na &&
             fread(g_e, sizeof(VExp), g_ne, f) == g_ne && fread(g_g, sizeof(VGrow), g_ng, f) == g_ng &&
             fread(g_u, sizeof(VUnit), g_nu, f) == g_nu && fread(g_nv, sizeof(VNv), g_nnv, f) == g_nnv &&
             fread(g_txt, 1, g_ntxt, f) == g_ntxt;
        if (ok) g_txt[g_ntxt] = 0;
    }
    fclose(f);
    if (!ok) g_nc = 0;
    return ok;
}

const VCard *vcard(uint32_t id) {
    int lo = 0, hi = (int)g_nc - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_c[mid].id == id) return &g_c[mid];
        if (g_c[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}
static const char *txt(uint32_t off) { return off < g_ntxt ? g_txt + off : ""; }
const char *vcard_name(const VCard *c) { return c ? txt(c->name) : "?"; }

static const VUnit *unit_row(uint32_t id) {
    int lo = 0, hi = (int)g_nu - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_u[mid].id == id) return &g_u[mid];
        if (g_u[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

/* VisionCardGrowMst::getGrowthRate(nivel máximo, curva, nivel) */
static int grow_rate(int max_lv, int curve, int level) {
    for (uint32_t i = 0; i < g_ng; i++)
        if (g_g[i].max_lv == max_lv && g_g[i].curve == curve && g_g[i].level == level) return g_g[i].rate;
    return level >= max_lv ? 100 : 0;
}

void vcard_stats(const VCard *c, int level, int out[6]) {
    int r = grow_rate(c->max_lv, c->curve, level);
    for (int i = 0; i < 6; i++) {
        int lo = c->stat[i * 2], hi = c->stat[i * 2 + 1];
        out[i] = lo + (hi - lo) * r / 100;
    }
}

uint32_t vcard_need_exp(const VCard *c, int level) {
    if (!c || level >= c->max_lv) return 0;
    for (uint32_t i = 0; i < g_ne; i++)
        if (g_e[i].pattern == c->exp_pattern && g_e[i].level == level + 1) return g_e[i].exp;
    return 0;
}
static uint32_t total_exp(const VCard *c, int level, uint32_t exp) {
    uint32_t t = exp;
    for (int l = 1; l < level; l++) t += vcard_need_exp(c, l);
    return t;
}

int vcard_abilities(const VCard *c, uint32_t *ability, uint8_t *level, const char **cond, const char **desc, int max) {
    int n = 0;
    for (int i = 0; c && i < c->acq_n && n < max; i++, n++) {
        const VAcq *a = &g_a[c->acq_first + i];
        if (ability) ability[n] = a->ability;
        if (level) level[n] = a->level;
        if (cond) cond[n] = txt(a->cond);
        if (desc) desc[n] = txt(a->desc);
    }
    return n;
}

/* una condición de regla «tipo:bandera:valor[:valor…]» (checkConditionRuleTypeUnit; alguno de los valores) */
static int one_cond(const char *s, const char *end, const VUnit *u) {
    long v[16];
    int n = 0;
    while (s < end && n < 16) {
        v[n++] = strtol(s, NULL, 10);
        while (s < end && *s != ':') s++;
        if (s < end) s++;
    }
    if (n < 3 || !u) return 0;
    for (int i = 2; i < n; i++) {
        uint32_t x = (uint32_t)v[i];
        switch (v[0]) {
        case 1001: if (u->id == x || u->series == x) return 1; break;      /* unidad */
        case 1003: if (u->title == x) return 1; break;                    /* título */
        case 1005: if (u->sex == x) return 1; break;                      /* sexo */
        case 1009: if (u->rarity == x) return 1; break;                   /* rareza */
        case 1015: if (x < 8 && (u->roles >> x & 1)) return 1; break;     /* papel */
        case 1021: for (int k = 0; k < u->nsub; k++) if (u->sub[k] == x) return 1; break;   /* subcategoría */
        default: break;
        }
    }
    return 0;
}

/* una regla: «@» = alguna condición, «,» = todas («!» = regla que no aplica: falso) */
static int one_rule(const char *s, const char *end, const VUnit *u) {
    if (end <= s || *s == '!') return 0;
    int any = memchr(s, '@', (size_t)(end - s)) != NULL;
    char sep = any ? '@' : ',';
    int result = any ? 0 : 1;
    while (s < end) {
        const char *e = memchr(s, sep, (size_t)(end - s));
        if (!e) e = end;
        int ok = one_cond(s, e, u);
        if (any && ok) return 1;
        if (!any && !ok) return 0;
        s = e + 1;
    }
    return result;
}

int vcard_cond_ok(const VCard *c, int i, uint32_t unit) {
    if (!c || i < 0 || i >= c->acq_n) return 0;
    const char *s = txt(g_a[c->acq_first + i].cond), *end = s + strlen(s);
    if (!*s) return 1;
    const VUnit *u = unit_row(unit);
    int any = strchr(s, '|') != NULL;
    char sep = any ? '|' : '&';
    while (s < end) {
        const char *e = memchr(s, sep, (size_t)(end - s));
        if (!e) e = end;
        int ok = one_rule(s, e, u);
        if (any && ok) return 1;
        if (!any && !ok) return 0;
        s = e + 1;
    }
    return !any;
}

uint32_t vcard_nv_card(uint32_t unit) {
    for (uint32_t i = 0; i < g_nnv; i++) if (g_nv[i].unit == unit) return g_nv[i].card;
    return 0;
}

int vc_count(void) { return g_nown; }
VCOwn *vc_at(int i) { return i >= 0 && i < g_nown ? &g_own[i] : NULL; }
int vc_add(uint32_t card, int n) {
    int got = 0;
    if (!vcard(card)) return 0;
    while (n-- > 0 && g_nown < VC_MAX) {
        memset(&g_own[g_nown], 0, sizeof(VCOwn));
        g_own[g_nown].card = card;
        g_own[g_nown].level = 1;
        g_nown++;
        got++;
    }
    return got;
}
void vc_remove(int i) {
    if (i < 0 || i >= g_nown) return;
    memmove(&g_own[i], &g_own[i + 1], sizeof(VCOwn) * (size_t)(g_nown - i - 1));
    g_nown--;
}
int vc_of_unit(uint32_t unit) {
    for (int i = 0; unit && i < g_nown; i++) if (g_own[i].unit == unit) return i;
    return -1;
}

int vc_unit_abilities(uint32_t unit, uint32_t *ids, int max) {
    int i = vc_of_unit(unit), n = 0;
    if (i < 0) return 0;
    const VCard *c = vcard(g_own[i].card);
    for (int k = 0; c && k < c->acq_n && n < max; k++) {
        const VAcq *a = &g_a[c->acq_first + k];
        if (a->level <= g_own[i].level && vcard_cond_ok(c, k, unit)) ids[n++] = a->ability;
    }
    return n;
}

int vc_unit_bonus(uint32_t unit, int stat[6], int elem[8], int ail[8]) {
    int i = vc_of_unit(unit);
    const VCard *c = i >= 0 ? vcard(g_own[i].card) : NULL;
    if (!c) return 0;
    vcard_stats(c, g_own[i].level, stat);
    for (int k = 0; k < 8; k++) { elem[k] = c->elem[k]; ail[k] = c->ail[k]; }
    return 1;
}

int vc_slot_open(uint32_t unit, int nv) {
    if (nv) return 1;
    return vc_slot_mc(unit);
}
/* hueco abierto con un Master's Card (unit_sublimation: slots[iid]) */
int vc_slot_mc(uint32_t unit) {
    for (int i = 0; i < g_nslot; i++) if (g_slot[i] == unit) return 1;
    return 0;
}
void vc_slot_unlock(uint32_t unit) {
    if (!vc_slot_mc(unit) && g_nslot < SLOT_MAX) g_slot[g_nslot++] = unit;
}
/* master_card_release / la unidad se va: el hueco vuelve a estar cerrado (su tarjeta, si llevaba, vuelve a la lista) */
void vc_slot_lock(uint32_t unit) {
    for (int i = 0; i < g_nslot; i++)
        if (g_slot[i] == unit) { g_slot[i] = g_slot[--g_nslot]; break; }
    int c = vc_of_unit(unit);
    if (c >= 0) g_own[c].unit = 0;
}
/* despertar: la tarjeta y el hueco pasan a la copia despertada si era la última (Forzado por la PSP: la PSP guarda
 * las unidades por id, no por copia). Si la nueva es NV ya tiene hueco propio y el Master's Card se devuelve
 * (VISION_CARD_SACRIFICE_CLASS_UP_RETURN_MSG): devuelve 1 para que quien llama lo devuelva. */
int vc_move_unit(uint32_t from, uint32_t to, int from_left, int to_nv) {
    if (from_left) return 0;   /* queda otra copia: la tarjeta y el hueco siguen con ella */
    int i = vc_of_unit(from), mc = vc_slot_mc(from);
    if (mc) for (int k = 0; k < g_nslot; k++) if (g_slot[k] == from) { g_slot[k] = g_slot[--g_nslot]; break; }
    if (i >= 0) g_own[i].unit = vc_of_unit(to) >= 0 ? 0 : to;
    if (!mc) return 0;
    if (to_nv || vc_slot_mc(to)) return 1;
    vc_slot_unlock(to);
    return 0;
}

/* vision_card_mix: EXP de cada material = su EXP total + N85uJT1d + bono por rareza (× 200 / 1000 si es de otra
 * serie y no es de EXP); gil = 30 × (nivel base + nivel material), ÷ 4 redondeado si la base ya está al máximo */
static const uint32_t RARITY_EXP[8] = {0, 100, 200, 500, 1000, 1000, 3000, 5000};
#define DIFF_SERIES_RATE 200   /* DIFF_VISION_CARD_SERIES_MIX_EXP_RATE (F_DEFINE_MST) */

void vc_mix_preview(int base, const int *mats, int n, uint32_t *gain, uint32_t *gil, int *new_level) {
    *gain = *gil = 0;
    *new_level = 0;
    const VCOwn *b = vc_at(base);
    const VCard *bc = b ? vcard(b->card) : NULL;
    if (!bc) return;
    for (int i = 0; i < n; i++) {
        const VCOwn *m = vc_at(mats[i]);
        const VCard *mc = m ? vcard(m->card) : NULL;
        if (!mc) continue;
        uint32_t v = total_exp(mc, m->level, m->exp) + mc->mix_exp + (mc->rarity < 8 ? RARITY_EXP[mc->rarity] : 0);
        if (mc->series != bc->series && mc->use_type != 1) v = v * DIFF_SERIES_RATE / 1000;
        *gain += v;
        *gil += 30u * (b->level + m->level);
    }
    if (b->level >= bc->max_lv) *gil = (*gil + 2) / 4;
    int lv = b->level;
    uint32_t e = b->exp + *gain;
    while (lv < bc->max_lv && e >= vcard_need_exp(bc, lv)) { e -= vcard_need_exp(bc, lv); lv++; }
    *new_level = lv;
}

int vc_mix(int base, int *mats, int n) {
    uint32_t gain, gil;
    int lv;
    vc_mix_preview(base, mats, n, &gain, &gil, &lv);
    VCOwn *b = vc_at(base);
    const VCard *bc = b ? vcard(b->card) : NULL;
    if (!bc) return base;
    uint32_t e = b->exp + gain;
    int l = b->level;
    while (l < bc->max_lv && e >= vcard_need_exp(bc, l)) { e -= vcard_need_exp(bc, l); l++; }
    b->level = (uint8_t)l;
    b->exp = l >= bc->max_lv ? 0 : e;
    /* quitar los materiales de mayor a menor índice; la base se corre por los que estaban antes */
    int shift = 0;
    for (int i = 0; i < n; i++) shift += mats[i] < base;
    for (int i = 0; i < n; i++) {
        for (int k = i + 1; k < n; k++) if (mats[k] > mats[i]) { int t = mats[i]; mats[i] = mats[k]; mats[k] = t; }
    }
    for (int i = 0; i < n; i++) vc_remove(mats[i]);
    return base - shift;
}

void vcards_write(FILE *f) {
    uint32_t n = (uint32_t)g_nown, s = (uint32_t)g_nslot;
    fwrite("VCD1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    fwrite(g_own, sizeof(VCOwn), n, f);
    fwrite(&s, 4, 1, f);
    fwrite(g_slot, 4, s, f);
}
void vcards_read(FILE *f) {
    char m[4];
    uint32_t n = 0, s = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "VCD1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    g_nown = g_nslot = 0;
    if (fread(&n, 4, 1, f) != 1 || n > VC_MAX) return;
    if (fread(g_own, sizeof(VCOwn), n, f) != n) return;
    g_nown = (int)n;
    if (fread(&s, 4, 1, f) != 1 || s > SLOT_MAX) return;
    if (fread(g_slot, 4, s, f) == s) g_nslot = (int)s;
}
