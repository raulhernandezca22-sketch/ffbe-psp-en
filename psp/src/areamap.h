/* Mapas de la historia (WorldScene / LandScene / AreaScene): maps/area/areamap.dat de tools/build_areamap.py.
 * Todo a la mitad del original (el lienzo de 640 = el panel de 320). */
#ifndef AREAMAP_H
#define AREAMAP_H
#include <stdint.h>

typedef struct { uint32_t id; uint16_t w, h, order, pad; char file[24]; } AmWorld;                       /* 36 */
typedef struct { uint32_t id, parent; uint16_t order; int16_t lx, ly, nx, ny; uint16_t w, h, pad; char file[24]; char name[32]; } AmPlace; /* 80 */
typedef struct { uint32_t id, area; uint8_t kind, pad; uint16_t icon; int16_t x, y; uint16_t first, n; } AmNode;  /* 20 */
typedef struct { int16_t x, y; } AmPoint;

int am_load(const char *path);
const AmWorld *am_world(uint32_t id);
const AmPlace *am_land(uint32_t id);
const AmPlace *am_area(uint32_t id);
int am_land_count(void);
const AmPlace *am_land_at(int i);
int am_node_count(void);
const AmNode *am_node_at(int i);
const AmPoint *am_points(void);
int am_mission_plate(uint32_t mission);   /* 0 quest_plate1, 1 quest_plate_field, 2 quest_plate_summon */
#endif
