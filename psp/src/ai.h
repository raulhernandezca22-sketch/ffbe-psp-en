/* Guiones de IA de los monstruos (ai.dat, tools/build_ai.py; datos de F_AI_MST). */
#ifndef AI_H
#define AI_H
#include <stdint.h>

enum { AI_ATTACK, AI_SKILL, AI_WAIT, AI_TURN_END, AI_GUARD };
enum { AIT_RANDOM, AIT_FIRST, AIT_ATK_MAX, AIT_HP_MAX, AIT_SPR_MAX, AIT_HP_MIN, AIT_DEF_MAX, AIT_MAG_MAX,
       AIT_MP_MAX, AIT_ATK_MIN, AIT_MP_MIN, AIT_SPR_MIN, AIT_DEF_MIN, AIT_MAG_MIN };
/* condiciones de unidad */
enum { UC_NONE, UC_ALIVE, UC_HP_UNDER, UC_HP_OVER, UC_FLG_ON, UC_FLG_OFF, UC_PHYS_ELEM, UC_MAG_ELEM,
       UC_HIT_ATTACK, UC_HIT_MAGIC, UC_HIT_SPECIAL, UC_HIT_LB, UC_HIT_ABILITY, UC_HIT_ITEM, UC_AILMENT,
       UC_DEBUFFED, UC_BUFFED, UC_OUTSIDE, UC_LIMITED, UC_UNKNOWN = 99 };
/* condiciones de bandera (50 + UC_*: condición de unidad sobre el propio monstruo) */
enum { FC_NONE, FC_FLG_ON, FC_FLG_OFF, FC_FLG2_ON, FC_FLG2_OFF, FC_CNT_EQ, FC_CNT_OVER, FC_CNT_UNDER, FC_LIMITED,
       FC_EVERY, FC_ACT, FC_HP_UNDER, FC_HP_OVER, FC_BUFFED, FC_DEBUFFED, FC_CNT2_EQ, FC_CNT2_OVER, FC_CNT2_UNDER,
       FC_SELF = 50, FC_UNKNOWN = 99 };

typedef struct {
    uint16_t chance;                /* % × 100 */
    uint8_t action, skill, target, unit_count, flag_count, pad;
    struct { uint8_t type, cond; int16_t value; uint32_t id; } unit[4];
    struct { uint8_t type, pad; int16_t a, b, pad2; } flag[4];
    int8_t set[12];                 /* pares (bandera, valor) */
    int8_t set2[12];                /* pares de flg2 */
} AiRule;                           /* 96 bytes */

int ai_load(const char *path);
/* Lee del disco las reglas de esa IA (como mucho max). Devuelve cuántas. */
int ai_rules(uint32_t ai_id, AiRule *out, int max);
#endif
