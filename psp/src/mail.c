#include "mail.h"

#include <stdlib.h>
#include <string.h>

#define MAIL_MAX 256
static Mail g_mail[MAIL_MAX];
static int g_nmail;
typedef struct { uint32_t unit, root; char name[40]; } FreeUnit;   /* 48 B */
static FreeUnit *g_free;
static int g_nfree;

int mail_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    char m[4];
    uint32_t n = 0;
    if (fread(m, 1, 4, f) == 4 && !memcmp(m, "FML1", 4) && fread(&n, 4, 1, f) == 1 && n < 4096 &&
        (g_free = (FreeUnit *)malloc(sizeof(FreeUnit) * (n + 1))) && fread(g_free, sizeof(FreeUnit), n, f) == n)
        g_nfree = (int)n;
    fclose(f);
    return g_nfree;
}

int mail_count(void) { return g_nmail; }
const Mail *mail_at(int i) { return i >= 0 && i < g_nmail ? &g_mail[g_nmail - 1 - i] : 0; }
int mail_unread(void) {
    int n = 0;
    for (int i = 0; i < g_nmail; i++) n += !g_mail[i].received;
    return n;
}

int mail_deliver(uint32_t id, const char *title, int n, const uint32_t *kinds, const uint32_t *ids,
                 const uint32_t *counts) {
    for (int i = 0; i < g_nmail; i++) if (g_mail[i].id == id) return 0;
    if (g_nmail >= MAIL_MAX) {   /* lleno: se va el recibido más viejo */
        int k = 0;
        while (k < g_nmail && !g_mail[k].received) k++;
        if (k == g_nmail) return 0;
        memmove(&g_mail[k], &g_mail[k + 1], sizeof(Mail) * (size_t)(g_nmail - k - 1));
        g_nmail--;
    }
    Mail *m = &g_mail[g_nmail++];
    memset(m, 0, sizeof(*m));
    m->id = id;
    snprintf(m->title, sizeof(m->title), "%s", title);
    m->n = (uint8_t)(n < MAIL_ITEMS ? n : MAIL_ITEMS);
    for (int i = 0; i < m->n; i++) { m->it[i].kind = kinds[i]; m->it[i].id = ids[i]; m->it[i].count = counts[i]; }
    return 1;
}

void mail_deliver_free_units(void) {
    for (int i = 0; i < g_nfree; i++) {
        char t[64];
        uint32_t k = 10, c = 1;
        snprintf(t, sizeof(t), "Free event unit: %s", g_free[i].name);
        mail_deliver(g_free[i].root, t, 1, &k, &g_free[i].unit, &c);
    }
}

int mail_receive(int i, void (*grant)(int kind, uint32_t id, int count)) {
    if (i < 0 || i >= g_nmail) return 0;
    Mail *m = &g_mail[g_nmail - 1 - i];
    if (m->received) return 0;
    for (int k = 0; k < m->n; k++) grant((int)m->it[k].kind, m->it[k].id, (int)m->it[k].count);
    m->received = 1;
    return 1;
}

void mail_write(FILE *f) {
    uint32_t n = (uint32_t)g_nmail;
    fwrite("MAL1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    fwrite(g_mail, sizeof(Mail), n, f);
}

void mail_read(FILE *f) {
    char m[4];
    uint32_t n = 0;
    g_nmail = 0;
    if (fread(m, 1, 4, f) != 4 || memcmp(m, "MAL1", 4) || fread(&n, 4, 1, f) != 1 || n > MAIL_MAX) return;
    if (fread(g_mail, sizeof(Mail), n, f) == n) g_nmail = (int)n;
}
