/* Tiendas de cambio de la pantalla de invocación (GachaExchangeItemListScene; exchange.dat de
 * tools/build_exchange.py con el catálogo del repo, exvius_shop_catalogue.py). */
#ifndef EXCHANGE_H
#define EXCHANGE_H
#include <stdint.h>
#include <stdio.h>

typedef struct __attribute__((packed)) {
    uint32_t id;
    uint8_t cur_kind, category, months, pad;   /* moneda: 20 objeto, 50 lapis; meses de reposición */
    uint32_t cur_id;
    uint16_t first, n;
    char name[48], cur_name[40];
} XcShop;   /* 104 B */

typedef struct __attribute__((packed)) {
    uint32_t id;
    uint8_t kind, pad[3];
    uint32_t item, count, price, limit;   /* limit 0xFFFFFFFF = sin límite */
    uint8_t months, pad2[3];
    char name[52];
} XcProduct;   /* 84 B */

int exchange_load(const char *path);
int exchange_shop_count(void);
const XcShop *exchange_shop(int i);
const XcProduct *exchange_product(const XcShop *s, int k);
/* comprados en el periodo actual (las que se reponen cuentan por periodo de «months» meses) */
uint32_t exchange_bought(const XcProduct *p, uint32_t ym);
void exchange_add(const XcProduct *p, uint32_t ym);
const char *exchange_cur_name(uint32_t id);
void exchange_write(FILE *f);   /* 'XCH1' */
void exchange_read(FILE *f);
#endif
