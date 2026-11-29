/* Prueba en PC: el mismo cargador de la PSP lee el .fbu, reproduce animaciones y
 * exporta la página 0 (sin swizzle) como imagen PAM para compararla con Python. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "anim.h"
#include "fbu.h"

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "uso: host_check archivo.fbu salida.pam\n"); return 2; }
    FbuUnit unit;
    char error[64];
    if (fbu_load(&unit, argv[1], error, sizeof(error)) != 0) { printf("ERROR: %s\n", error); return 1; }
    const FbuHeader *h = unit.header;
    printf("unidad %u escala %.2f paginas %u anims %u poses %u piezas %u cuadros %u bbox %d,%d,%d,%d\n",
           h->unit_id, h->scale, h->page_count, h->anim_count, h->group_count, h->part_count,
           h->frame_count, h->bbox[0], h->bbox[1], h->bbox[2], h->bbox[3]);
    for (uint32_t i = 0; i < h->anim_count; i++) {
        AnimPlayer p;
        anim_start(&p, &unit, (int)i, 0);
        int ticks = 0;
        while (!p.finished && ticks < 100000) { anim_tick(&p); ticks++; }
        printf("  %-12s %u cuadros, %d ticks hasta terminar\n", unit.anims[i].name, unit.anims[i].frame_count, ticks);
    }
    const FbuPage *pg = &unit.pages[0];
    FILE *f = fopen(argv[2], "wb");
    fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\nMAXVAL 255\nTUPLTYPE RGB_ALPHA\nENDHDR\n", pg->w, pg->h);
    for (uint32_t y = 0; y < pg->h; y++)
        for (uint32_t x = 0; x < pg->w; x++) {
            /* posición dentro del swizzle de 8 bits: bloques de 16x8 */
            uint32_t bx = x / 16, by = y / 8;
            uint32_t offset = (by * (pg->w / 16) + bx) * 128 + (y % 8) * 16 + (x % 16);
            uint32_t c = pg->palette[pg->pixels[offset]];   /* bytes R,G,B,A */
            fwrite(&c, 4, 1, f);
        }
    fclose(f);
    fbu_free(&unit);
    printf("OK\n");
    return 0;
}
