/* Unidades del jugador: EXP y nivel de cada una, y el grupo de 6. Se guarda en save.dat. */
#ifndef ROSTER_H
#define ROSTER_H
#include <stdint.h>
#include <stdio.h>
#include "battledata.h"

#define PARTY 6
extern uint32_t g_party_ids[PARTY];

uint32_t roster_exp(uint32_t unit_id);
void roster_set_exp(uint32_t unit_id, uint32_t exp);
int roster_level(uint32_t unit_id);
/* Suma EXP; devuelve el nivel nuevo. */
int roster_add_exp(uint32_t unit_id, uint32_t exp);
/* Estadísticas de la unidad en su nivel actual (copia del registro con HP..SPR escalados). */
int roster_stats(uint32_t unit_id, StatRecord *out);

/* unidades que se tienen y cuántas copias (save.dat 'OWN1') */
int roster_owned(uint32_t unit_id);
void roster_own_add(uint32_t unit_id, int n);
int roster_own_count(void);
uint32_t roster_own_at(int i);
void roster_own_write(FILE *f);
int roster_own_read(FILE *f);
int roster_own_migrate(void);   /* 1 si la partida era de antes de las unidades propias */

void roster_write(FILE *f);
void roster_read(FILE *f);
#endif
