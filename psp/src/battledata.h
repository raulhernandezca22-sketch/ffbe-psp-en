/* Estadísticas, habilidades, efectos, crecimiento y cuadros de golpe (battle.dat v5, tools/build_battle_data.py). */
#ifndef BATTLEDATA_H
#define BATTLEDATA_H
#include <stdint.h>

enum { SK_NONE, SK_PHYS, SK_MAG, SK_HYBRID, SK_HEAL, SK_SUPPORT, SK_ESPER,
       SK_FIXED,     /* tipo 41: daño fijo = mod */
       SK_GRAVITY,   /* tipo 9: mod..heal_base % del HP actual del objetivo */
       SK_MP_DAMAGE, /* tipo 10: daño al MP (mod; heal_base = fórmula SK_PHYS/MAG/HYBRID, heal_mod = % absorbido) */
       SK_EVOKE,     /* tipo 124: evocación, daño mágico mod (MAG) y heal_base (SPR) repartido heal_mod = a | b << 16 % */
       SK_SACRIFICE };  /* tipo 39: daño fijo = mod % de heal_base (0 HP / 1 HP máx. del lanzador, 2 / 3 del objetivo);
                         * heal_mod = 1 si puede matar (si no, deja 1 HP) */
/* SK_ESPER (tipos 79/80): mod = modificador, heal_base = 1 física (contra DEF) / 2 mágica (contra SPR),
 * heal_mod = peso de las stats del esper (%) */
enum { AREA_SELF, AREA_SINGLE, AREA_ALL, AREA_RANDOM };
enum { TARGET_ENEMY, TARGET_ALLY, TARGET_SELF };
enum { SKF_MAGIC = 1, SKF_LB = 2, SKF_ITEM = 4, SKF_ATK_PHYS = 8, SKF_ATK_MAG = 0x80 };
/* bits 4..6: ExecuteType (J35nicFV); SKF_ATK_*: tipo de ataque Isb1GDe2 (1 físico, 2 mágico, 3 los dos) */
/* efectos secundarios */
enum { EF_BUFF = 1, EF_ELEM, EF_AILMENT, EF_CURE, EF_REVIVE, EF_REGEN, EF_MP, EF_REDUCE, EF_DISPEL,
       EF_CLEANSE, EF_LB, EF_IMBUE, EF_DRAIN, EF_RESTORE,
       EF_COOLDOWN,   /* tipo 130: v0 | v1 << 15 = habilidad que lanza, v2 = a, v3 = b ("a:b") */
       EF_LIMITED,    /* tipo 157: v0 | v1 << 15 = habilidad, v2 usos por batalla, v3 máximo, v4 una vez por turno */
       EF_TBUFF,      /* efecto temporal: v0 = TB_*, v1..v8 = pares (sub, valor) */
       EF_ENABLE,     /* tipo 100: habilita la habilidad v0 | v1 << 15 (v2 usos, 0 = sin límite) */
       EF_STEAL,      /* tipo 37: robar */
       EF_RANDOM,     /* tipo 29: hasta 3 × (v0 | v1 << 15 habilidad, v2 %) por registro; se lanza una */
       EF_HIDE,       /* tipo 53: se esconde v0..v1 turnos */
       EF_MULTI,      /* tipo 98: v0 veces en un turno, v1 = no repetir, v2.. hasta 3 habilidades (lo | hi << 15) */
       EF_BOOST,      /* tipo 136: v0 clase (0 = las de la lista), v1 + modificador %, v2.. hasta 3 habilidades */
       EF_JUMP,       /* tipo 52: salto, fuera v0..v1 turnos y cae con daño físico de modificador v2 */
       EF_CRYSTAL,    /* tipo 1 p4/p5: + % de soltar cristales de LB (v0) y de invocación (v1) */
       EF_CONSUME,    /* ConsuingElem: v0 1 = gasta v1 de la barra de invocación (0..10), 2 = v1 puntos de LB */
       EF_FIELD,      /* tipo 160: efecto de campo v0 | v1 << 15 (fields.dat), en el lado del objetivo */
       EF_BRANCH,     /* tipo 99 combo: v0|v1<<15 reforzada, v2|v3<<15 normal, v4.. hasta 3 habilidades de la lista */
       EF_BRANCH_IDS,     /* más habilidades de la lista del combo (hasta 5, id lo | hi << 15) */
       EF_BREAK_UP,       /* tipo 159: + v2 % de daño de ruptura con los tipos de arma v0 | v1 << 8 (bit = tipo − 1) */
       EF_KO,             /* 35 (v2 = 0): muerte con v0 %; 112 (v2 = 1): muerte v0 % quitando v1 % del HP o el daño */
       EF_SONG };         /* 58 (v6 = 1): + v0..v3 % mientras canta; 56 (v6 = 2): cura v5 + mod v4 repartido en los turnos
                           * (v7 = 1: sin repartir); el que canta no actúa ni esquiva (buff 48) */
enum { EF_ENTRUST = 33,  /* 31: el objetivo recibe el mismo % de LB que tenía el lanzador; el lanzador queda a 0 */
       EF_RAND_AIL,      /* 34: estados al azar, v0..v7 %, hasta v8 estados */
       EF_STORE,         /* 20 (v0 = 0) / 90 (v0 = 1): acumular + v1 % ATK / MAG hasta v2 %, v3 % DEF / SPR */
       EF_DELAY,         /* 13: ataque a los v0 turnos, mod v1, tipo v2 (SK_PHYS / SK_MAG / SK_HYBRID) */
       EF_CONVERT,       /* 169: gasta HP (v0 = 1, v2 % del actual) o MP (2, el actual); mod = v1 × lo gastado */
       EF_TRIBE_MOD,     /* 22: contra la raza v0 el modificador pasa a ser v1 (si no, ataque normal: 100) */
       EF_ESCAPE,        /* 51: huir con v0 % de probabilidad (el grupo deja la misión; un enemigo se va de la pelea) */
       EF_SACRIFICE,     /* 39: el lanzador pierde v1 % de la base v0 (0 su HP, 1 su HP máx.); v2 = puede morir */
       EF_BERSERK,       /* 68: berserk (buff 53) v0 turnos (-1 = siempre), + v1 % ATK; ataca solo, a un enemigo al azar */
       EF_REFLECT,       /* 86: reflejo (buff 60): v0 % del daño reflejado, v1 veces (-1 = sin límite) */
       EF_BLOWN,         /* 85: con v0 % saca al objetivo del campo v1 turnos (0 = el resto de la pelea) */
       EF_CALL,          /* 87: con v0 % llama refuerzos; v1 cuántos DispOrder siguen (v2..; 0 = cualquiera) */
       EF_DOT,           /* 139: daño cada turno (buff 218): v0 estadística 1..4 (ATK/DEF físico, MAG/SPR mágico),
                          * v1 modificador, v2 | v3 << 16 fijo, v4 disipable, v5 id (-1 = el primero libre) */
       EF_ERASE,         /* 141: quitar efectos, v0 | v1 << 15 | v2 << 30 = ids 1..37 (bit id − 1), v3 cuántos (<= 0 todos) */
       EF_COVER_ONE,     /* 118: el lanzador cubre al objetivo: v0..v1 reducción, v2 %, v3 0 ambos / 1 físico / 2 mágico */
       EF_SEAL,          /* 84: sello de magia: v0 turnos, v1 % del MP de la magia anulada que recupera, v2 veces (< 1 sin límite) */
       EF_LIBRA,         /* 47: Libra (requestLibraScene) */
       EF_COPY_BUFF,     /* 1005: copia las subidas del objetivo: v0 0 lanzador / 1 aliados sin él / 2 todos, v1 %,
                          * v2..v8 = ids de buff 1..105 (15 por valor, bit id − 1) */
       EF_SALVE,         /* 28: usar uno de estos objetos (v0 | v1 << 15, hasta 4 por registro) en todos los aliados;
                          * v8 = 1 (48 Beber / 50 Lanzar): el objeto se usa normal */
       EF_EVO,           /* 32: + v0..v1 a la barra de invocación (tope 10, solo con algún esper) */
       EF_CHANCE,        /* 38: la habilidad solo sale con v0 %; si no, se muestra el texto de los EF_MSG */
       EF_MSG,           /* texto (20 caracteres latin-1 por registro, en v0..v9) */
       EF_STEAL_GIL,     /* 76: roba calcPercent(gil robable del monstruo, v0..v1 %) hasta lo que le queda */
       EF_TRANSFUSE,     /* 11: el lanzador cae; el objetivo recupera v0 % de su HP máx. y v1 % de su MP máx. */
       EF_TRANSFER,      /* 133: pasa las bajas del objetivo al lanzador: bits 0..3 ATK/DEF/MAG/SPR, 4 resistencias */
       EF_MP_STAT,       /* 105: la MAG pasa a ser mín(v1, v0 % del MP actual) */
       EF_REPLENISH,     /* 1020: + v0..v1 usos a las de usos limitados de la lista v2.. (lo | hi << 15; vacía = todas) */
       EF_ZOMBIE,        /* 144: zombi con v0 % (BadState 9; AbstractValidateBadStateExt p2) */
       EF_TAGTEAM,       /* 165: buff 382 al lanzador: + v0 a la cuenta de cadena; con las habilidades v1|v2<<15 … (hasta 4)
                          * su mismo lanzador sigue la cadena (BattleUtils::checkChainCntAddSkill) */
       EF_SETHP,         /* 83: el HP del objetivo pasa a v0 (daño fijo HP actual − v0) */
       EF_MORALE,        /* 1015: moral v0 + v1 por monstruo vivo que cumpla v2 rol / v3 serie / v4 raza (al lado del lanzador) */
       EF_MSCALE,        /* 1016 / 1024: mod + v0 (y SPR + v4) × calcProcessTypeScaleMultiplier(paso v1, tope v2, modo v3) */
       EF_PROC };        /* tipos de efecto de la habilidad que miran las reglas de moral de tipo 1 (v0..v9) */
/* EF_SONG v6 = 3 (57): MP por turno como 56. EF_DOT v6 = 1 (131): solo mientras el lanzador canta (y le hace cantar).
 * EF_DELAY v3 = 1 (132): a los v0 turnos lanza la habilidad v4 | v5 << 15 con v6 % de probabilidad. */
/* En los daños SK_PHYS/SK_MAG/SK_HYBRID: heal_base = estadística del atacante (0 normal, 1 ATK, 2 DEF, 3 MAG, 4 SPR;
 * tipos 43, 72, 102, 103, 126) y heal_mod = aumento del modificador por uso (16 bits bajos) | máximo de aumentos << 16. */
/* efectos temporales (EF_TBUFF): sub = raza (killers / reducción), estado (resistencia) o 0 */
enum { TB_KILLER_P = 1, TB_KILLER_M, TB_LB_RATE, TB_LB_DMG, TB_BARRIER, TB_RERAISE, TB_AIL_RES, TB_TRIBE_RED_P,
       TB_TRIBE_RED_M, TB_MP_REGEN /* sub 0 base, 1 variación, 2 divisor */, TB_MIRAGE, TB_DRAW,
       TB_ELEM_SKILL, TB_ELEM_MAGIC /* tipo 149: sub = elemento 0..7 */,
       TB_COVER_P, TB_COVER_M /* tipo 96: sub 0/1 reducción mín./máx., 2 %, 3 sexos, 4 HP% */,
       TB_DEBUFF_RES /* tipo 89: sub 0..3 ATK/DEF/MAG/SPR, 4 paro, 5 encanto (buffs 95..100) */,
       TB_PHYS_RES, TB_MAG_RES /* 115 / 116: buffs 205 / 206, % menos daño físico / mágico (sub 1 = disipable) */,
       TB_AIL_NEG /* 140: buffs 223..230, sub = estado 0..7: su resistencia cuenta como 0 */,
       TB_ACC_P, TB_ACC_M /* 162: precisión física (343 / 344) y mágica (377 / 378); sub = 1 baja | 2 disipable */,
       TB_COUNTER_SELF, TB_COUNTER_ALLY /* 119 (buff 208) / 123 (209): contraataque físico con ataque normal;
                                         * sub 0 %, 1 estadística (RefStatus), 2 coeficiente, 3 veces por turno (0 sin tope) */,
       TB_EQUIP_DMG /* 163: buffs 344/360 + tipo: % de daño de quien lleva armas del tipo (sub & 31; 32 = disipable) */ };
/* estados: veneno, ceguera, sueño, silencio, parálisis, confusión, enfermedad, petrificación, paro */
enum { AIL_POISON, AIL_BLIND, AIL_SLEEP, AIL_SILENCE, AIL_PARALYZE, AIL_CONFUSE, AIL_DISEASE, AIL_PETRIFY,
       AIL_STOP, AIL_CHARM /* encanto (60): ataca a los suyos */,
       AIL_ZOMBIE /* zombi (BadState 9, 144): curarlo le hace daño (setDamage tipo 5); revivirlo lo derriba */, AIL_COUNT };

typedef struct {
    uint32_t id;
    char name[24];
    uint32_t hp, mp, atk, def, mag, spr;
    uint8_t hits, level, actions_min, actions_max;   /* monstruos: acciones por turno */
    uint16_t frame[16];     /* cuadro de cada golpe del ataque normal */
    uint8_t pct[16];        /* % del daño total en cada golpe */
    int8_t resist[8];       /* Fuego, Hielo, Rayo, Agua, Viento, Tierra, Luz, Oscuridad (%) */
    uint32_t sprite;        /* monstruos: id del sprite (.fbu en monsters/) */
    uint32_t lb_cost;       /* unidades: costo del LB en centésimas de cristal · monstruos: EXP que dan */
    uint8_t ailment_resist[8];
    uint32_t skills[30];    /* habilidades y magias (las de monstruo llevan +1 000 000 000) */
    uint32_t lb;            /* unidades: id del LB (0 = ninguno) · monstruos: id de su IA (ai.dat) */
    uint32_t gil;           /* monstruos: gil que dan */
    uint8_t debuff_resist[8];   /* monstruos: DebuffResists % (ATK, DEF, MAG, SPR, paro, encanto, berserk);
                                 * [7] = % de resistencia al daño físico (f67khsQZ) */
    uint8_t sp_resist[8];   /* monstruos: SpResist % por ExecuteType (1 muerte, 2 gravedad, 3 drenar, 4 MP, 5 robar,
                             * 7 revivir); [0] = % de resistencia al daño mágico (Q1qLbx93) */
} StatRecord;               /* 272 bytes */

typedef struct {
    uint32_t id;
    char name[32];
    char desc[48];
    uint8_t kind, area, target, hits;
    uint16_t mp, ignore;    /* ignore: % de DEF/SPR que no cuenta; bit 15 = se refleja (SpFunction 7irj9hAb[1]),
                             * bit 14 = la anula el sello de magia (SpFunction[0]), bits 8..10 = MagicType */
    uint32_t mod;           /* modificador en % (180 = x1.8) */
    uint32_t heal_base, heal_mod;
    uint8_t elements, random_hits, flags, effect_count;
    uint16_t frame[16];
    uint8_t pct[16];
    uint32_t first_effect;
} SkillRecord;              /* 160 bytes */

typedef struct {
    uint8_t type, target, area, turns;
    int16_t v[10];
} EffectRecord;             /* 24 bytes */

typedef struct {
    uint32_t base[6];       /* HP MP ATK DEF MAG SPR en nivel 1 */
    uint8_t rarity, curve, exp_pattern, pad;
    uint16_t max_level, pad2;
} UnitGrowth;               /* 32 bytes */

typedef struct {
    uint32_t monster;        /* id del monstruo (F_BATTLE_GROUP_MST) */
    uint8_t part, core;      /* PartsNum (1 = el registro del monstruo); CoreFlg */
    uint16_t pad;
    uint32_t record;         /* id del registro de esta parte en battledata_monster() */
    int16_t rect[4];         /* TouchRect: x, y, ancho, alto (pixeles del sprite original) */
} PartRecord;                /* 20 bytes */

typedef struct {
    uint32_t record;         /* id del registro de monstruo (o de la parte) */
    uint32_t bp, bp_delta;   /* barra de ruptura y cuánto crece tras cada ruptura */
    uint16_t delta_type, turns;   /* 1 = suma; turnos que dura rota */
    uint32_t atk, def, mag, spr;  /* stats rotos (0 = sin cambio) */
    int8_t resist[8];        /* resistencias elementales rotas */
    uint16_t rhe[16];        /* por tipo de arma (Dagger..Fist): los puntos se dividen entre rhe/100; 0 = no rompe */
} BreakRecord;               /* 72 bytes */

int battledata_load(const char *path);
/* Datos de ruptura del registro `record` (NULL si no rompe). */
const BreakRecord *battledata_break(uint32_t record);
/* Gil que se le puede robar a ese registro de monstruo (76; MonsterPartsMst ATM35pjf), 0 si nada. */
uint32_t battledata_steal_gil(uint32_t record);
/* TouchRect del registro (x, y, ancho, alto en px del juego; 0 = el resto de la caja): 1 si lo hay */
int battledata_touch(uint32_t record, int16_t out[4]);
/* Partes de un monstruo de varias partes (0 si es de una sola). *first apunta a la primera fila. */
int battledata_parts(uint32_t monster_id, const PartRecord **first);
int battledata_unit_count(void);
const StatRecord *battledata_unit_at(int index);
const UnitGrowth *battledata_growth(uint32_t unit_id);
/* % del camino entre nivel 1 y el máximo para esa curva (0..100). */
int battledata_curve(int max_level, int curve, int level);
/* EXP acumulada para llegar a `level` con ese patrón. */
uint32_t battledata_exp_for(int pattern, int level);
const StatRecord *battledata_unit(uint32_t id);
/* Monstruos por id de monstruo (F_BATTLE_GROUP_MST). Se leen del disco al pedirlos: el puntero
 * vale hasta 16 llamadas más, así que copia lo que necesites. */
const StatRecord *battledata_monster(uint32_t monster_id);
const SkillRecord *battledata_skill(uint32_t id);
const EffectRecord *battledata_effect(const SkillRecord *skill, int index);
#endif
