/* Piezas de la interfaz del juego (ui/ui.fmp + ui/ui.idx de tools/build_ui.py, a la mitad del lienzo de 640). */
#ifndef UI_H
#define UI_H
#include <stdint.h>

int ui_load(const char *base_dir);
int ui_ok(void);
int ui_id(const char *name);                 /* -1 si no está */
int ui_w(int id);
int ui_h(int id);
/* la pieza entera estirada a w × h (w o h ≤ 0 = su tamaño) */
void ui_draw(int id, float x, float y, float w, float h, uint32_t color);
/* nueve partes: las esquinas de `cap` px (de la pieza) quedan tal cual, los lados y el centro se estiran */
void ui_nine(int id, float x, float y, float w, float h, float cap, uint32_t color);

/* tres partes en horizontal: extremos de `cap` px de la pieza, con la proporción del alto */
void ui_hbar(int id, float x, float y, float w, float h, float cap, uint32_t color);

/* las de siempre, por nombre (sin la pieza: un rectángulo) */
void ui_window(float x, float y, float w, float h);         /* ventana azul con borde (dailyquest window) */
void ui_select(float x, float y, float w, float h, int focused);   /* fila elegida */
#endif
