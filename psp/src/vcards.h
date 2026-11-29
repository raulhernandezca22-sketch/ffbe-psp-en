/* Vision Cards: vcards.dat (FVC1) de tools/build_vcards.py; las que se tienen, su nivel y EXP, en qué unidad van
 * y los huecos de tarjeta abiertos van en save.dat ('VCD1'). Ver docs-analisis.md, «Vision Cards». */
#ifndef VCARDS_H
#define VCARDS_H
#include <stdint.h>
#include <stdio.h>

typedef struct __attribute__((packed)) {
    uint32_t id, series, title, sell, mix_exp;
    uint8_t rarity, max_lv, use_type, pad;
    uint16_t exp_pattern, curve;
    int16_t stat[12];        /* HP MP ATK DEF MAG SPR: nivel 1, máximo */
    int8_t elem[8];
    uint8_t ail[8];
    uint16_t acq_first, acq_n;
    uint32_t name;
} VCard;                     /* 76 B */

typedef struct {
    uint32_t card;
    uint8_t level, pad[3];
    uint32_t exp;            /* EXP dentro del nivel */
    uint32_t unit;           /* unidad que la lleva (0 = ninguna) */
} VCOwn;

int vcards_load(const char *path);
const VCard *vcard(uint32_t id);
const char *vcard_name(const VCard *c);
/* estadísticas de la tarjeta a ese nivel (GameUtils::getVisionCardParamFromLv) */
void vcard_stats(const VCard *c, int level, int out[6]);
uint32_t vcard_need_exp(const VCard *c, int level);   /* EXP para pasar de level a level + 1 (0 si no hay) */
/* pasivas de la tarjeta: devuelve cuántas; ability, nivel, condición (texto o "") y descripción */
int vcard_abilities(const VCard *c, uint32_t *ability, uint8_t *level, const char **cond, const char **desc, int max);
/* ¿se cumple la condición de la pasiva i para esa unidad? */
int vcard_cond_ok(const VCard *c, int i, uint32_t unit);
uint32_t vcard_nv_card(uint32_t unit);              /* la tarjeta que trae una NV invocada (0 = ninguna) */

/* las que se tienen */
int vc_count(void);
VCOwn *vc_at(int i);
int vc_add(uint32_t card, int n);                   /* nivel 1; devuelve cuántas entraron */
void vc_remove(int i);
int vc_of_unit(uint32_t unit);                      /* índice de la que lleva la unidad, −1 si ninguna */
/* las pasivas activas que da a la unidad la tarjeta que lleva (para passives_collect) */
int vc_unit_abilities(uint32_t unit, uint32_t *ids, int max);
/* lo que suma la tarjeta de la unidad: estadísticas y resistencias */
int vc_unit_bonus(uint32_t unit, int stat[6], int elem[8], int ail[8]);
/* hueco de tarjeta: las NV lo tienen; las demás lo abren con VISION_CARD_SACRIFICE_ITEM_ID */
int vc_slot_open(uint32_t unit, int nv);
void vc_slot_unlock(uint32_t unit);
int vc_slot_mc(uint32_t unit);
void vc_slot_lock(uint32_t unit);
int vc_move_unit(uint32_t from, uint32_t to, int from_left, int to_nv);       /* al despertar: la tarjeta y el hueco pasan a la nueva */

/* vision_card_mix del repo: EXP y gil de fusionar los materiales (índices) en la base */
void vc_mix_preview(int base, const int *mats, int n, uint32_t *gain, uint32_t *gil, int *new_level);
int vc_mix(int base, int *mats, int n);              /* quita los materiales; devuelve el índice nuevo de la base */

void vcards_write(FILE *f);
void vcards_read(FILE *f);
#endif
