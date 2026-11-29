/* Mapa de World of Visions (RmDungeonMapManager): maps/rm/rmmap.dat de tools/build_rmmap.py. */
#ifndef RMMAP_H
#define RMMAP_H
#include <stdint.h>

typedef struct { uint32_t id; uint16_t height, pages; } RmDungeon;   /* alto del fondo a la mitad */
typedef struct { uint32_t mission, dungeon; int16_t x1, y1, x2, y2, x3, y3; } RmPos;   /* lienzo de 640 */

int rmmap_load(const char *path);
const RmDungeon *rmmap_dungeon(uint32_t id);
const RmPos *rmmap_mission(uint32_t mission);
#endif
