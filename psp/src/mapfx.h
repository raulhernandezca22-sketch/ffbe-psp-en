#ifndef MAPFX_H
#define MAPFX_H

/* Efectos de mapa SpriteStudio (comando 0x55 de los guiones, MapEffectSsbp en libgame.so), convertidos por
 * tools/build_mapfx.py a maps/fx/<ssbp>__<paquete>.fxa (animación ya resuelta) + .fmp (sus celdas).
 *
 * Capa (MapScriptData::doScript, 0x55): z de GameLayer = {3,5,7,9,12,15,18,21}[capa] + bool; las z que
 * mueve la cámara (MapDrawManager::moveLayer) son 2 3 5 7 9 11 12 14 15 17 18 20 21, así que con el bool a 0
 * el efecto va en coordenadas del mapa y con el bool a 1 queda fijo en la pantalla. Posición:
 * ss::Player::setPosition → CommonUtils::convertPosition (y hacia abajo desde arriba). */

void mapfx_init(const char *base_dir);
/* 0x55: id, archivo .ssbp, paquete, "paquete/anim[&paquete/anim...]", x, y, capa, fijo en pantalla */
void mapfx_add(int id, const char *ssbp, const char *anims, int x, int y, int layer, int fixed);
void mapfx_stop(int id);          /* 0x6f: MapEffectList::stopSSbpEffec */
void mapfx_clear(void);           /* al cambiar de submapa */
void mapfx_update(void);          /* un cuadro (60 Hz) */
void mapfx_begin(float cam_x, float cam_y);
/* dibuja los efectos con z ≤ zmax que faltan en este cuadro (fieldmap_draw lo llama entre capas) */
void mapfx_draw(int zmax);
int mapfx_count(void);
/* BattleUnit::playStrSsbpEffect: maps/fx/<name>.fxa una vez en el punto (x, y) de la PSP, a escala 0.75 */
int mapfx_play_at(const char *name, float x, float y);   /* devuelve su duración en cuadros de 60 Hz (0 = no está) */
/* flags: 1 se queda en el último cuadro, 2 encima de todo (mapfx_draw_battle_top) */
int mapfx_play_ex(const char *name, float x, float y, int flags);
/* … con escala propia (0 = la de las unidades, 0.75) */
extern int mapfx_map_off;   /* 1: no se dibujan los efectos de los mapas (opción Background Effects) */
void mapfx_purge(void);   /* suelta lo cargado que no se está usando */
int mapfx_play_scaled(const char *name, float x, float y, int hold, float scale);
void mapfx_draw_battle(void);
void mapfx_draw_battle_top(void);
void mapfx_clear_battle(void);
/* animación en bucle (ss::Player sin setLoop) dibujada ya mismo en el punto (x, y) de la PSP, en su cuadro
 * `ticks` (60 Hz) y con opacidad 0..255; devuelve 0 si no está */
int mapfx_draw_loop(const char *name, float x, float y, unsigned ticks, int alpha);
/* lo mismo a otra escala (px de la PSP por px del original) */
int mapfx_draw_loop_s(const char *name, float x, float y, unsigned ticks, int alpha, float scale);

#endif
