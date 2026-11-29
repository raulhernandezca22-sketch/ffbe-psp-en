/* Qué misiones salen y se pueden jugar (GateUtil del original): gates.dat de tools/build_gates.py. */
#ifndef GATES_H
#define GATES_H
#include <stdint.h>

int gates_load(const char *path);
/* La misión sale en la lista de su mazmorra y se puede jugar: eval(SwitchInfo) y no eval(SwitchNonInfo) y la
 * mazmorra, su área, su tierra y su mundo abiertos. sw = interruptor del jugador. Sin gates.dat, o con una misión
 * que no está en él, siempre 1. */
int gate_mission_visible(uint32_t mission_id, int (*sw)(uint32_t id));
/* GateUtil::isOpenTown: eval(juA0Z4m7 del pueblo) y su área, tierra y mundo abiertos. −1 sin gates.dat. */
int gate_town_open(uint32_t town_id, int (*sw)(uint32_t id));
/* Vórtice (mundo 2) con el archivo de eventos del repo: −1 el área no está en la tabla (sale como siempre),
 * 0 no sale (otra área de una campaña o fuera del archivo), 1 casilla; groups = bits de temporada
 * (GATE_G_*), aliases = otras áreas de la campaña, cuyas mazmorras van en esta casilla. */
enum { GATE_G_PERMANENT = 1, GATE_G_SEASON1 = 2, GATE_G_COLLAB = 1 << 5, GATE_G_OTHER = 1 << 6 };
int gate_area(uint32_t area_id, int *groups, const uint32_t **aliases, int *nalias);
#endif
