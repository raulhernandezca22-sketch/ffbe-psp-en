/* Invocaciones (GachaTopScene / GachaDetailScene / GachaExeRequest). gacha.dat (FGA1) + gachapool.dat (FGP1) de
 * tools/build_gacha.py: los estandartes que sirve el repo con sus ofertas, botes y garantías. La tirada sigue
 * `player_state.roll_gacha` del repo. El estado (paso del step-up, vueltas, tiradas por día / semana / en total)
 * va en save.dat ('GCH1'). */
#ifndef GACHA_H
#define GACHA_H
#include <stdint.h>
#include <stdio.h>

enum { GK_FREE, GK_LAPIS, GK_ITEM, GK_KEY, GK_FRIEND };
enum { GB_SINGLE_ONLY = 1, GB_STEPS = 2, GB_UNSUPPORTED = 4, GB_REWARD_POOL = 8, GB_PERMANENT = 16, GB_BOX = 32,
       GB_SELECT = 64 };
enum { GO_SECOND = 1, GO_TICKET = 2, GO_SLOTS = 4, GO_COIN = 8 };

typedef struct __attribute__((packed)) {
    uint32_t id;
    uint8_t type, flags;
    uint16_t first, n;
    uint8_t weekly, daily;
    uint16_t purchase, lap, ms_every, ms_count;
    uint32_t ticket_group, ms_kind, ms_id;
    char name[72], art[16];
    uint8_t ms2_kind;
    uint16_t ms2_count;
    uint32_t ms2_id;   /* 2.º premio de milestone_bonus */
    uint8_t pad;
} GachaBanner;   /* 128 B */

typedef struct __attribute__((packed)) {
    uint8_t kind, flags;
    uint16_t draws;
    uint32_t item_id, amount;
    uint16_t step;
    uint8_t g_rar, g_cnt;
    uint32_t g_unit, pool, g_pool;
    uint8_t slot_n[2];
    uint16_t pad0;
    uint32_t slot_pool[2], pad1;
    uint8_t nrew, pad2[3];
    struct __attribute__((packed)) { uint8_t kind, pad; uint16_t count; uint32_t id; } rew[4];
} GachaOffer;    /* 80 B */

typedef struct __attribute__((packed)) {
    uint32_t ticket, group, item;
    uint8_t item_type, rarity;
    uint16_t pad;
} GachaTicket;   /* 16 B */

#define GACHA_MAX_DRAWS 64
typedef struct {
    int n;
    struct { uint8_t kind, rarity, is_new; uint32_t id, count; } got[GACHA_MAX_DRAWS + 8];
} GachaResult;

/* quién paga y quién recibe: tipos de premio del juego (10 unidad, 20 objeto, 21 equipo, 22 materia, 23 objeto
 * clave, 30 gil, 50 lapis) */
typedef struct {
    int (*have)(int kind, uint32_t id);
    void (*spend)(int kind, uint32_t id, int n);
    void (*grant)(int kind, uint32_t id, int count);
} GachaHooks;

int gacha_load(const char *dat, const char *pool);
int gacha_group_count(void);
const char *gacha_group_label(int g);
int gacha_group_size(int g);
int gacha_group_banner(int g, int i);       /* índice del estandarte */
int gacha_banner_count(void);
const GachaBanner *gacha_banner(int b);
const GachaOffer *gacha_offer(int b, int o);
/* el paso en curso de un step-up (0..); las ofertas de un step-up son una por paso */
int gacha_step(int b);
/* tickets del grupo del estandarte que se tienen (ids de F_TICKET_MST en ticket[], devuelve cuántos) */
int gacha_tickets(int b, const GachaHooks *h, const GachaTicket **out, int max);
/* 0 = se puede; si no, texto de por qué no */
void gacha_used(int b, uint32_t day, int *period, uint32_t *total);
const char *gacha_blocked(int b, int o, const GachaTicket *ticket, uint32_t day, const GachaHooks *h);
/* tira la oferta o del estandarte b (con ticket si la oferta es de ticket); day = días desde 2000-01-01 */
int gacha_pull(int b, int o, const GachaTicket *ticket, uint32_t day, const GachaHooks *h, GachaResult *res);
/* el bote de una oferta (para la ventana de tasas): devuelve cuántas filas; tipo, id, rareza y peso */
int gacha_rates(int b, int o, uint8_t *kind, uint32_t *id, uint8_t *rarity, uint32_t *weight, int max);

/* la invocación del tutorial (una vez por partida) */
int gacha_tutorial_done(void);
void gacha_tutorial_set(void);

void gacha_write(FILE *f);
void gacha_read(FILE *f);
#endif
