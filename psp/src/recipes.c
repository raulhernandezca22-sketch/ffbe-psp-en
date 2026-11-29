#include "recipes.h"
#include <stdlib.h>
#include <string.h>

static RecipeBook *g_books;
static uint32_t g_nbooks;
static uint8_t *g_have;   /* un byte por libro */

int recipes_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char magic[4];
    uint32_t n = 0;
    if (fread(magic, 4, 1, f) != 1 || memcmp(magic, "FRC1", 4) || fread(&n, 4, 1, f) != 1) { fclose(f); return 0; }
    g_books = malloc(sizeof(RecipeBook) * (n + 1));
    g_have = calloc(n + 1, 1);
    if (!g_books || !g_have || fread(g_books, sizeof(RecipeBook), n, f) != n) {
        free(g_books); free(g_have); g_books = 0; g_have = 0; fclose(f); return 0;
    }
    fclose(f);
    g_nbooks = n;
    return 1;
}

static int index_of(uint32_t id) {
    uint32_t lo = 0, hi = g_nbooks;
    while (lo < hi) { uint32_t m = (lo + hi) / 2; if (g_books[m].id < id) lo = m + 1; else hi = m; }
    return lo < g_nbooks && g_books[lo].id == id ? (int)lo : -1;
}

const RecipeBook *recipe_book(uint32_t id) {
    int i = index_of(id);
    return i < 0 ? NULL : &g_books[i];
}

int recipes_owned(uint32_t id) {
    int i = index_of(id);
    return i >= 0 && g_have[i];
}

void recipes_add(uint32_t id) {
    int i = index_of(id);
    if (i >= 0) g_have[i] = 1;
}

int recipes_list(int kind, const RecipeBook **out, int max) {
    int n = 0;
    for (uint32_t i = 0; i < g_nbooks && n < max; i++)
        if (g_have[i] && g_books[i].out_kind == kind) out[n++] = &g_books[i];
    for (int i = 1; i < n; i++) {   /* por el orden del juego (Z0EN6jSh), inserción */
        const RecipeBook *b = out[i];
        int j = i - 1;
        while (j >= 0 && (out[j]->order & 0x7fffffffu) > (b->order & 0x7fffffffu)) { out[j + 1] = out[j]; j--; }
        out[j + 1] = b;
    }
    return n;
}

void recipes_clear(void) { if (g_have) memset(g_have, 0, g_nbooks); }

void recipes_write(FILE *f) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < g_nbooks; i++) n += g_have[i];
    fwrite(&n, 4, 1, f);
    for (uint32_t i = 0; i < g_nbooks; i++) if (g_have[i]) fwrite(&g_books[i].id, 4, 1, f);
}

void recipes_read(FILE *f) {
    uint32_t n = 0, id;
    recipes_clear();
    if (fread(&n, 4, 1, f) != 1) return;
    for (uint32_t i = 0; i < n && i < 100000 && fread(&id, 4, 1, f) == 1; i++) recipes_add(id);
}
