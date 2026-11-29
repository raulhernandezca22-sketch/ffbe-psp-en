/* Iconos de habilidades, magias, objetos, equipo, materia y LB (ui/icons de tools/build_icons.py). */
#ifndef ICONS_H
#define ICONS_H
#include <stdint.h>

int icons_load(const char *base_dir);
void icons_new_frame(void);   /* una vez por cuadro: el tope de archivos que se leen por cuadro */
int icon_has(uint32_t id);
/* el icono del id (habilidad, magia, objeto, equipo, materia o LB) en un cuadrado de size px; 0 si no hay */
int icon_draw(uint32_t id, float x, float y, float size, uint32_t color);
/* unit_icon de la unidad (56 × 38 a escala 1, esquina de arriba a la izquierda en (x, y)); 0 si no hay */
int unit_icon_draw(uint32_t unit, float x, float y, float scale, uint32_t color);
#endif
