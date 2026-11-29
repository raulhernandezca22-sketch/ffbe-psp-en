/* Tiendas de cambio (exvius_shop_catalogue.purchase del repo): por producto se cuenta lo comprado; las que se
 * reponen (VIP Shop cada mes, EX Coin Shop cada 2…) cuentan por periodo = (año × 12 + mes − 1) / meses del reloj
 * (receipt_key). */
#include "exchange.h"
#include <stdlib.h>
#include <string.h>

static XcShop *g_shops;
static XcProduct *g_prods;
static uint32_t g_nshop, g_nprod;

typedef struct { uint32_t id, count, period; } Bought;
#define BOUGHT_MAX 2048
static Bought g_bought[BOUGHT_MAX];
static int g_nbought;

int exchange_load(const char *path) {
    FILE *f = fopen(path, "rb");
    char m[4];
    uint32_t ns = 0, np = 0;
    int ok = f && fread(m, 1, 4, f) == 4 && !memcmp(m, "FXC1", 4) && fread(&ns, 4, 1, f) == 1 &&
             fread(&np, 4, 1, f) == 1 && ns < 4096 && np < 65536;
    if (ok) {
        g_shops = malloc(ns * sizeof(XcShop) + 4);
        g_prods = malloc(np * sizeof(XcProduct) + 4);
        ok = g_shops && g_prods && fread(g_shops, sizeof(XcShop), ns, f) == ns && fread(g_prods, sizeof(XcProduct), np, f) == np;
        if (ok) { g_nshop = ns; g_nprod = np; }
    }
    if (f) fclose(f);
    return ok;
}

int exchange_shop_count(void) { return (int)g_nshop; }
const XcShop *exchange_shop(int i) { return i >= 0 && (uint32_t)i < g_nshop ? &g_shops[i] : NULL; }
const XcProduct *exchange_product(const XcShop *s, int k) {
    if (!s || k < 0 || k >= s->n || (uint32_t)(s->first + k) >= g_nprod) return NULL;
    return &g_prods[s->first + k];
}

static uint32_t period_of(const XcProduct *p, uint32_t ym) {   /* ym = año × 100 + mes */
    if (!p->months) return 0;
    return ((ym / 100) * 12 + ym % 100 - 1) / p->months;
}

uint32_t exchange_bought(const XcProduct *p, uint32_t ym) {
    for (int i = 0; i < g_nbought; i++)
        if (g_bought[i].id == p->id) return g_bought[i].period == period_of(p, ym) ? g_bought[i].count : 0;
    return 0;
}

void exchange_add(const XcProduct *p, uint32_t ym) {
    uint32_t per = period_of(p, ym);
    for (int i = 0; i < g_nbought; i++)
        if (g_bought[i].id == p->id) {
            if (g_bought[i].period != per) { g_bought[i].period = per; g_bought[i].count = 0; }
            g_bought[i].count++;
            return;
        }
    if (g_nbought < BOUGHT_MAX) g_bought[g_nbought++] = (Bought){p->id, 1, per};
}

void exchange_write(FILE *f) {
    uint32_t n = (uint32_t)g_nbought;
    fwrite("XCH1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    fwrite(g_bought, sizeof(Bought), n, f);
}

void exchange_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    g_nbought = 0;
    if (fread(m, 1, 4, f) != 4) return;
    if (memcmp(m, "XCH1", 4)) { fseek(f, -4, SEEK_CUR); return; }
    if (fread(&n, 4, 1, f) != 1 || n > BOUGHT_MAX) return;
    if (fread(g_bought, sizeof(Bought), n, f) == n) g_nbought = (int)n;
}

/* nombre de una moneda o ficha de cambio (para los objetos que items.dat no trae) */
const char *exchange_cur_name(uint32_t id) {
    for (uint32_t i = 0; i < g_nshop; i++) if (g_shops[i].cur_kind == 20 && g_shops[i].cur_id == id) return g_shops[i].cur_name;
    for (uint32_t i = 0; i < g_nprod; i++)
        if (g_prods[i].kind == 20 && g_prods[i].item == id) return g_prods[i].name;
    return NULL;
}
