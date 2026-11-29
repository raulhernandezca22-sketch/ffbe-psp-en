#ifndef MOVIE_H
#define MOVIE_H

#include <stdint.h>

/* Videos de invocación de los espers (ver movie.c y tools/build_summon_movies.py) */
void movie_init(const char *base_dir);
int movie_exists(uint32_t id);                 /* espers/movies/<id>.fmv (id = ataque del esper, p. ej. 10101) */
int movie_play(uint32_t id, int vertical);     /* bloquea hasta que acaba o se salta con ✕; 0 si no hay video */
/* videos de la historia: movies/<nombre>.fmv («LOP.usm» → movies/LOP.fmv); 0 si no está */
int movie_play_named(const char *usm, int vertical);
/* cualquier .fmv bajo la carpeta de los datos; uno de un solo cuadro sin sonido se queda hasta ✕ u ○ */
int movie_play_rel(const char *rel, int vertical);
/* el video del Limit Burst (lbmovies.dat): su nombre o NULL; movie_play_lb lo pone (0 si no hay) */
const char *movie_lb_name(uint32_t lb_id);
int movie_play_lb(uint32_t lb_id, int vertical);

#endif
