#ifndef FIELD_H
#define FIELD_H

/* Recorrer un mapa (pueblo o exploración) dentro del juego: carga el .fmp, mueve al jugador,
 * corre los guiones (fieldvm) y lo dibuja todo. */
#include <stdint.h>
#include <stdio.h>

#include "fieldvm.h"

/* Abre maps/<resource>.fmp (resource = F_RESOURCE_MAP_MST: p. ej. 111020100 = Mitra).
 * base = carpeta del EBOOT (con '/' al final). Devuelve 0 si falta el archivo. */
int field_open(const char *base, uint32_t resource);
/* Exploración de una misión de campo: maps/x<misión>.fmp; entra por el punto de inicio. */
int field_open_explore(const char *base, uint32_t mission);
int field_exists_explore(const char *base, uint32_t mission);
int field_open_scene(const char *base, uint32_t sid);
int field_scene_idle(void);
/* Un cuadro de lógica. Devuelve 0 cuando el jugador sale del mapa, 2 cuando un guion abre una
 * tienda (field_vm()->want_shop = id; ponerlo en 0 al volver) y 3 cuando empieza una pelea
 * (field_vm()->want_battle = oleada + 1 de la misión; al ganar, field_battle_done()). */
int field_update(unsigned buttons, unsigned pressed);
/* Dibuja (entre render_begin y render_end). */
void field_draw(void);
void field_close(void);
void field_battle_done(void);
/* UnitInfoBase::getEncountDecPer sumado del grupo (pasiva 43, p0; el original no baja de −80) */
extern int field_encount_dec;
/* MapManager::damageWalk: se llama en cada paso (veneno: −1 HP, sin bajar de 1) */
extern void (*field_step_hook)(void);
/* Estado persistente (interruptores y variables) para guardarlo en la partida. */
FieldVm *field_vm(void);
void field_write(FILE *f);
void field_read(FILE *f);
/* Teclas de prueba del visor (□ siguiente NPC, ○+□ interruptores, L/R submapa, △ rejilla). */
extern int field_debug;

#endif
