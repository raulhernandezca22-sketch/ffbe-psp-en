/* Libros de recetas y fabricación (recipes.dat de tools/build_recipes.py), como craft_exe del servidor del repo. */
#ifndef RECIPES_H
#define RECIPES_H
#include <stdint.h>
#include <stdio.h>

typedef struct { uint32_t id; uint16_t count; uint8_t kind, pad; } RecipeItem;
typedef struct {
    uint32_t id, recipe, price, order, out_id, out_count, gil;
    uint8_t out_kind, nmat, byp_rate, nbyp;
    RecipeItem mat[7], byp[3];
    char name[20];
} RecipeBook;   /* 132 B */

int recipes_load(const char *path);
const RecipeBook *recipe_book(uint32_t book_id);     /* NULL si no es un libro de recetas */
int recipes_owned(uint32_t book_id);
void recipes_add(uint32_t book_id);                  /* premio de tipo 60 o compra en la tienda */
/* libros que tienes cuyo resultado es de ese tipo (20 objeto, 21 equipo, 22 materia), por orden del juego */
int recipes_list(int out_kind, const RecipeBook **out, int max);
void recipes_clear(void);
void recipes_write(FILE *f);
void recipes_read(FILE *f);
#endif
