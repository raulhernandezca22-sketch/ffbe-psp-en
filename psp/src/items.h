/* Equipo, tiendas, botín (items.dat, tools/build_items.py) y lo que tiene el jugador: gil, inventario y
 * el equipo puesto en cada unidad. Se guarda en save.dat junto con el resto del progreso. */
#ifndef ITEMS_H
#define ITEMS_H
#include <stdint.h>
#include <stdio.h>

enum { SLOT_WEAPON = 1, SLOT_SHIELD, SLOT_HEAD, SLOT_BODY, SLOT_ACCESSORY };
#define EQUIP_SLOTS 6   /* mano derecha, mano izquierda, cabeza, cuerpo, accesorio 1 y 2 */

typedef struct {
    uint32_t id;
    char name[40];
    char desc[48];
    uint8_t slot, type, twohand, rarity;
    int32_t stats[6];          /* HP MP ATK DEF MAG SPR */
    uint8_t elements;          /* elemento del arma al atacar */
    uint8_t break_atk;         /* BreakAtk: puntos de ruptura del arma (100 casi siempre) */
    uint8_t pad[2];
    uint8_t ail_attack[8];     /* % de causar cada estado al golpear */
    int8_t resist[8];
    uint8_t ail_resist[8];
    uint16_t var_lo, var_hi;   /* variación del daño del arma en % */
    uint32_t price, sell, skill;
    uint8_t pad2[12];
} EquipRecord;                 /* 176 bytes */

typedef struct { uint32_t id; char name[36]; uint32_t unlock_mission; uint8_t world, pad[3]; } Town;
typedef struct { uint32_t id; char name[32]; char desc[48]; uint32_t skill, price, sell; } Consumable;  /* 96 */

int items_load(const char *path);
void items_caps_load(const char *path);   /* itemcap.dat: topes de más de 999 */
int items_cap(uint32_t id);
const EquipRecord *items_equip(uint32_t id);
const Consumable *items_consumable(uint32_t id);
/* Nombre, precio y venta de cualquier artículo (equipo o consumible). */
int items_info(uint32_t id, const char **name, const char **desc, uint32_t *price, uint32_t *sell);
/* Inventario inicial de una partida nueva. */
void items_new_game(void);
/* ¿Puede la unidad llevar esa pieza en ese hueco (0..5)? */
int items_fits(uint32_t unit_id, const EquipRecord *e, int slot);
int items_unit_types(uint32_t unit_id, uint32_t out[2]);   /* bits de los tipos que puede llevar */
int items_town_count(void);
const Town *items_town(int index);
/* Artículos de la tienda de un pueblo: devuelve cuántos y deja en *out el id de cada uno. */
int items_stock(int town, uint32_t *out, int max);
int items_stock_store(int town, int store, uint32_t *out, int max);
/* Botín de equipo de un monstruo: hasta `max` pares (id, %). */
int items_drops(uint32_t monster_id, uint32_t *ids, int *chances, int max);
/* Lo que se le puede robar (kinds: 1 normal, 2 raro, 3 único). */
int items_steals(uint32_t monster_id, uint32_t *ids, int *chances, int *kinds, int max);

/* ---- lo que tiene el jugador */
extern uint32_t g_gil;
int inv_count(uint32_t id);
void inv_add(uint32_t id, int n);
int inv_size(void);
uint32_t inv_id_at(int index);                 /* recorre el inventario (con cantidad > 0) */
uint32_t *unit_equipment(uint32_t unit_id);     /* los 6 huecos (0 = vacío) */
/* Pone o quita (item 0) una pieza: mueve entre el inventario y la unidad. Devuelve 0 si no se puede. */
int equip_set(uint32_t unit_id, int slot, uint32_t item);

/* Materia puesta: 4 ranuras por unidad (0 = vacía). materia_set mueve entre el inventario y la unidad. */
uint32_t *unit_materia(uint32_t unit_id);
int materia_fits(uint32_t unit_id, int slot, uint32_t materia_id);
int materia_set(uint32_t unit_id, int slot, uint32_t materia_id);
void materia_write(FILE *f);
/* Equipo de los grupos aparte (party['loadouts'] del repo): items_loadout(8 / 11) hace que unit_equipment,
 * unit_materia, equip_set y materia_set usen el del grupo aparte (0 = el normal). */
void items_loadout(int kind);
int items_available(uint32_t id);     /* cuántas quedan para ponerse en el grupo activo */
uint32_t items_pool_at(int index);    /* recorre lo que se puede poner */
void loadouts_write(FILE *f);         /* bloque 'SPL1' de save.dat */
void loadouts_read(FILE *f);
void materia_read(FILE *f);

void items_write(FILE *f);
void items_read(FILE *f);
#endif
