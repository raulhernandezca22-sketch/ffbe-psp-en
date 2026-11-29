/* Habilidades pasivas (passives.dat, tools/build_passives.py): las que aprende cada unidad por nivel,
 * las que da el equipo puesto y las de la materia, más la raza de cada monstruo (para los killers).
 * En RAM solo quedan las tablas de índice; los efectos y los nombres se leen del archivo al pedirlos. */
#ifndef PASSIVES_H
#define PASSIVES_H
#include <stdint.h>

/* Tipos (2kq0BpnD) que usa el PSP; el significado sale de BattleUnitPassive en libgame.so. */
enum {
    PV_STAT = 1,          /* % ATK DEF MAG SPR HP MP (parámetros 0..5) */
    PV_AIL_RESIST = 2,    /* resistencia a los 8 estados */
    PV_ELEM_RESIST = 3,   /* resistencia a los 8 elementos */
    PV_EQUIP_STAT = 6,    /* % con una categoría de equipo puesta: categoría, ATK DEF MAG SPR HP MP, 7: mano */
    PV_COVER = 8,         /* cubrir físico: sexos (0 todos, 1 mujer, 2 hombre), HP% del aliado, reducción mín., máx., % */
    PV_MAG_COVER = 59,    /* cubrir mágico, mismos parámetros */
    PV_KILLER = 11,
    PV_COUNTER = 12,      /* contraataque físico: %, habilidad (0 = ataque), máximo por turno */       /* raza(s), % físico, % mágico */
    PV_DH_ATK = 13,       /* doble mano: % ATK del equipo, precisión, modo (0 una mano, 1 cualquiera, 2 a dos) */
    PV_DUAL_WIELD = 14,
    PV_EVADE = 22,        /* % de esquivar ataques físicos */
    PV_LB_RATE = 31,      /* % más de cristales de LB */
    PV_MP_REGEN = 32,     /* % del MP máximo cada turno */
    PV_LB_REGEN = 33,     /* centésimas de cristal cada turno */
    PV_LB_DAMAGE = 68,    /* % más de daño del LB */
    PV_DW_STAT = 69,      /* doble empuñadura: estadística (1..6), % del equipo */
    PV_MAG_COUNTER = 41,  /* lo mismo contra magia */
    PV_COUNTER_SKILL = 49, PV_MAG_COUNTER_SKILL = 50,   /* %, tipo de acción, id, máximo */
    PV_DH_MAG = 70,       /* doble mano: % MAG del equipo */
    PV_EQUIP_ID_STAT = 74,
    PV_FLAT = 89,         /* + ATK DEF MAG SPR HP MP fijos */
};

typedef struct {
    uint16_t type;
    uint8_t count;        /* parámetros que traía */
    uint8_t lists;        /* bit i: el parámetro i era una lista '&', guardada como máscara de bits */
    int32_t p[8];
} PassiveEffect;          /* 36 bytes */

#define MATERIA_SLOTS 4

typedef struct {
    uint32_t id, ability, magic, price, sell, name_off, desc_off, owner_off;
    uint8_t kind, slot_type, magic_type, magic_rank;   /* categoría, EquipSlotType, MagicType, SkillRank */
    uint16_t group;                                    /* MateriaLimitMst (0 = sin grupo) */
    uint8_t limit, pad;
} MateriaRecord;   /* 40 bytes */

typedef struct {
    uint8_t rarity, sex, nv_type, slots;   /* slots: MateriaCnt 19ykfMgL */
    uint8_t affinity[4];                   /* nivel de magia blanca, negra, verde, azul (UnitMst::getMagicLevel) */
    uint32_t series;                       /* UnitSeries woghJa61 */
    uint8_t drop_check;                    /* UnitMst DropCheckCnt DjNRx0d6: tiradas de cristal por golpe físico */
} UnitInfo;

int passives_load(const char *path);
/* pasivas de más de la unidad (las de su Vision Card); NULL = ninguna */
extern int (*passives_extra)(uint32_t unit, uint32_t *ids, int max);
/* Efectos activos de una unidad a ese nivel con ese equipo (6 huecos, 0 = vacío). Devuelve cuántos. */
int passives_collect(uint32_t unit_id, int level, const uint32_t *equip, const uint32_t *materia,
                     PassiveEffect *out, int max);
/* Pasivas que conoce una unidad a ese nivel (ids de habilidad), para mostrarlas. */
int passives_learned(uint32_t unit_id, int level, uint32_t *ids, int max);
/* Habilidades y magias activas que ya aprendió (mismas reglas). */
int passives_skills(uint32_t unit_id, int level, uint32_t *ids, int max);
/* ¿Puede empuñar dos armas de esa categoría? (pasiva 14: sin parámetros = cualquiera; si no, lista de categorías) */
int passives_dual_wield(uint32_t unit_id, int level, const uint32_t *equip, const uint32_t *materia, int category);
/* Pasivas de una pieza de equipo. */
int passives_of_equip(uint32_t equip_id, uint32_t *ids, int max);
const char *passive_name(uint32_t ability_id);
/* Sexo de la unidad (UnitMst UbSL8C7i: 1 hombre, 2 mujer; 0 si no se sabe). */
int passives_sex(uint32_t unit_id);
/* NvType de la unidad (UnitMst 5Mgpv8hJ; 2 = NV+, `UnitMst::isNvp`). */
int passives_nv_type(uint32_t unit_id);
/* Razas del monstruo: bit n = raza n (0 si no se sabe). */
uint32_t passives_tribes(uint32_t monster_id);
/* ¿El parámetro i del efecto contiene el valor v? (sirve para listas '&' y valores sueltos) */
int passive_has(const PassiveEffect *e, int i, int v);
int passives_unit_info(uint32_t unit_id, UnitInfo *out);
/* Cristales de LB y de invocación que puede soltar el monstruo (MonsterPartsMst LbDropLimit / SummonDropLimit). */
int passives_monster_drops(uint32_t monster_id, int *lb_limit, int *summon_limit);
/* Materia (F_MATERIA_MST) por id, o NULL. El puntero vale hasta unas cuantas llamadas más. */
const MateriaRecord *passives_materia(uint32_t id);
void passives_materia_text(const MateriaRecord *m, char *name, int name_size, char *desc, int desc_size);
/* ¿La serie de la unidad puede llevarla? (AbilityMst LimitOwner) */
int passives_materia_owner(const MateriaRecord *m, uint32_t series);
int passives_is_passive(uint32_t ability_id);
#endif
