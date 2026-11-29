/* Índice de recursos en paquetes .pak (FPK1) o archivos sueltos dentro de una carpeta. */
#ifndef ASSETS_H
#define ASSETS_H

#include <stdint.h>

#define ASSET_FILE_LEN 32

typedef struct {
    uint32_t id, offset, size;      /* size 0 = archivo suelto completo */
    char file[ASSET_FILE_LEN];
} AssetRef;

typedef struct {
    char dir[256];
    AssetRef *items;
    int count;
} AssetIndex;

/* Lee todos los .pak y los archivos con extensión `loose_ext` (p. ej. ".fbu") de dir. */
int assets_scan(AssetIndex *index, const char *dir, const char *loose_ext, int max_items);
const AssetRef *assets_find(const AssetIndex *index, uint32_t id);
/* Lee un recurso completo a memoria alineada a 16. Devuelve NULL si falla. */
void *assets_load(const AssetIndex *index, const AssetRef *ref, uint32_t *size);
void assets_path(const AssetIndex *index, const AssetRef *ref, char *out, int out_size);

#endif
