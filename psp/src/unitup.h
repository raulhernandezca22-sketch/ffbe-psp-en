/* Mejorar unidades: fusión, despertar, convertir y vender (unitup.dat FUU1 de tools/build_unitup.py). */
#ifndef UNITUP_H
#define UNITUP_H
#include <stdint.h>
#include <stdio.h>

typedef struct __attribute__((packed)) {
    uint32_t id, series, nv_group, sell, mix_adj;
    uint8_t rarity, use_type;
    uint16_t pad;
    uint32_t lb_adj;
} UnitUp;                                   /* 24 B */
typedef struct __attribute__((packed)) { uint32_t id; uint16_t count; uint8_t kind, pad; } UpMat;
typedef struct __attribute__((packed)) {
    uint32_t from, to, gil;
    uint8_t nmat, nv, pad[2];
    UpMat mat[6];
} ClassUp;                                  /* 64 B */
typedef struct __attribute__((packed)) {
    uint32_t key, prism;
    uint8_t nmat, rarity, pad[2];
    UpMat mat[6];
} Sacrifice;                                /* 60 B */

/* confianza (TMR / STMR): «tipo:id:cantidad:necesarios:…:bono» de UnitMst 9mu4boy7 / C74EmZ1I */
typedef struct __attribute__((packed)) { uint8_t kind, pad; uint16_t count; uint32_t item; uint16_t req, mix; } TrustDesc;
typedef struct __attribute__((packed)) { uint32_t id; TrustDesc ch[2]; } TrustRow;   /* 28 B */

typedef struct __attribute__((packed)) {
    uint32_t group;
    uint8_t level, nmat, nrew, pad;
    uint32_t gil;
    uint16_t stats[6];
    UpMat mat[6], rew[6];
} NvEx;                                     /* 120 B */

int unitup_load(const char *path);
/* EX de las NV (F_NV_EX_CLASS_UP_MST): la fila del nivel siguiente, el nivel EX y lo que suma a HP..SPR */
const NvEx *nvex_next(uint32_t id);
int nvex_level(uint32_t id);
void nvex_set(uint32_t id, int level);
void nvex_stats(uint32_t id, uint32_t *add6);
void nvex_write(FILE *f);
void nvex_read(FILE *f);
const UnitUp *unitup_unit(uint32_t id);
const ClassUp *unitup_classup(uint32_t id);
const Sacrifice *unitup_sacrifice(uint32_t id);
/* GameUtils::getMixExp: lo que da un material con esa EXP total */
uint32_t unitup_mix_exp(uint32_t id, uint32_t total_exp);

/* la descripción de la confianza del canal (0 TMR, 1 STMR) o NULL; los moogles son comodines (tipo 70) */
const TrustDesc *trust_desc(uint32_t id, int ch);
int trust_moogle(uint32_t id);                    /* moogle de confianza: sus puntos van con él */
uint16_t trust_points(uint32_t id, int ch);       /* en décimas de % (1000 = 100 %) */
/* suma confianza; al llegar al máximo da el premio una vez (advance_unit_trust). Devuelve lo que subió */
int trust_add(uint32_t id, int ch, int gain, void (*grant)(int kind, uint32_t id, int count));
/* _plan_trust_fusion: lo que darían los materiales (last[i] = es la última copia, con sus propios puntos) */
int trust_fusion_gain(uint32_t base, int ch, const uint32_t *mats, const int *last, int n);
void trust_move(uint32_t from, uint32_t to);     /* al despertar */
void trust_clear(uint32_t id);                   /* se gastó la última copia */
void trust_write(FILE *f);
void trust_read(FILE *f);
#endif
