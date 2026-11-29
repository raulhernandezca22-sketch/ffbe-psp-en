#ifndef FFPATH_H
#define FFPATH_H

/* Rutas del juego (se incluye en todos los .c con -include; ver Makefile).
 *
 * Forzado por la PSP: el juego puede correr de dos maneras.
 *  - EBOOT.PBP en ms0:/PSP/GAME/FFBEBATTLE/ (o en PPSSPP): todo en la carpeta del EBOOT, como siempre.
 *  - ISO: el EBOOT es disc0:/PSP_GAME/SYSDIR/EBOOT.BIN y los datos van en disc0:/PSP_GAME/USRDIR/. La Memory
 *    Stick es FAT32 (archivos de 4 GB como máximo), así que lo que no cabe en el ISO (efectos, unidades…) va en
 *    ms0:/FFBEPSP/ (ef0:/FFBEPSP/ en la PSP Go), y la partida también (el disco no se puede escribir).
 *
 * ff_fopen: si el archivo no está en la carpeta de los datos, lo busca en la carpeta extra con la misma ruta
 * relativa; lo que se escribe (save.dat…) va a la carpeta extra cuando los datos están en el disco. */
#include <stdio.h>

extern char g_ff_base[256];   /* carpeta de los datos, con «/» al final */
extern char g_ff_extra[64];   /* carpeta extra (ms0:/FFBEPSP/), o "" */
extern int g_ff_iso;          /* 1 = corre desde un ISO */

/* argv[0] del EBOOT → g_ff_base, g_ff_extra, g_ff_iso; devuelve g_ff_base. */
const char *ff_init(const char *argv0);
FILE *ff_fopen(const char *path, const char *mode);
/* La ruta que existe (la misma, o la de la carpeta extra) en out; 0 si no está en ninguna. */
int ff_resolve(const char *path, char *out, int size);
/* Dónde se escribe ese archivo (la carpeta extra cuando los datos están en el disco). */
void ff_write_path(const char *path, char *out, int size);
/* fopen sin buscar en la otra carpeta (la partida: la del EBOOT y la del ISO no se mezclan). */
FILE *ff_fopen_exact(const char *path, const char *mode);

#ifndef FFPATH_IMPL
#define fopen(p, m) ff_fopen((p), (m))
#endif

#endif
