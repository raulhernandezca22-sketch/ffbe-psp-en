#include "fields.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static FieldRecord *g_fields;   /* ~95 KB */
static uint32_t g_count;

int fields_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    uint32_t head[2];
    if (fread(head, sizeof(head), 1, f) != 1 || memcmp(head, "FFE1", 4) != 0) { fclose(f); return -1; }
    g_fields = malloc(head[1] * sizeof(FieldRecord) + 1);
    if (!g_fields || fread(g_fields, sizeof(FieldRecord), head[1], f) != head[1]) {
        free(g_fields);
        g_fields = NULL;
        fclose(f);
        return -1;
    }
    g_count = head[1];
    fclose(f);
    return 0;
}

const FieldRecord *fields_find(uint32_t id) {
    uint32_t lo = 0, hi = g_count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (g_fields[mid].id < id) lo = mid + 1; else hi = mid;
    }
    return lo < g_count && g_fields[lo].id == id ? &g_fields[lo] : NULL;
}
