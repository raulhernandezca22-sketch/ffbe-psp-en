#include "passives.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { uint32_t id; uint16_t first; uint8_t count, pad; uint32_t name; } Passive;
typedef struct { uint32_t unit, first; uint16_t count; uint8_t rarity, pad; uint8_t affinity[4]; uint32_t series; uint8_t slots, drop_check, pad2[2]; } UnitEntry;   /* 24 */
typedef struct { uint32_t ability; uint8_t rarity, level; uint16_t pad; } Learn;
typedef struct { uint32_t equip, ability[4]; } EquipEntry;
typedef struct { uint32_t monster, tribes; uint16_t lb_limit, summon_limit; } MonsterEntry;

static FILE *g_file;
static uint32_t g_np, g_ne, g_nl, g_nu, g_nq, g_nm, g_nmon;
static long g_eff_off, g_learn_off, g_mon_off, g_name_off, g_mat_off, g_owner_off;
static Passive *g_passives;            /* lo único que queda en RAM (~135 KB) */
static long g_unit_off, g_equip_off;

static void *read_block(long off, size_t size) {
    void *p = malloc(size ? size : 1);
    if (!p) return NULL;
    if (fseek(g_file, off, SEEK_SET) != 0 || (size && fread(p, size, 1, g_file) != 1)) { free(p); return NULL; }
    return p;
}

int passives_load(const char *path) {
    g_file = fopen(path, "rb");
    if (!g_file) return -1;
    uint32_t head[9];
    if (fread(head, sizeof(head), 1, g_file) != 1 || memcmp(head, "FPS3", 4) != 0) { fclose(g_file); g_file = NULL; return -1; }
    g_np = head[1]; g_ne = head[2]; g_nl = head[3]; g_nu = head[4]; g_nq = head[5]; g_nm = head[6]; g_nmon = head[7];
    long off = 36;
    g_passives = read_block(off, g_np * sizeof(Passive));
    off += (long)(g_np * sizeof(Passive));
    g_eff_off = off;
    off += (long)(g_ne * sizeof(PassiveEffect));
    g_unit_off = off;
    off += (long)(g_nu * sizeof(UnitEntry));
    g_learn_off = off;
    off += (long)(g_nl * sizeof(Learn));
    g_equip_off = off;
    off += (long)(g_nq * sizeof(EquipEntry));
    g_mat_off = off;
    off += (long)(g_nm * sizeof(MateriaRecord));
    g_mon_off = off;
    g_owner_off = off + (long)(g_nmon * sizeof(MonsterEntry));
    g_name_off = g_owner_off + (long)head[8];
    if (!g_passives) { fclose(g_file); g_file = NULL; return -1; }
    return 0;
}

static const Passive *find_passive(uint32_t id) {
    uint32_t lo = 0, hi = g_np;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (g_passives[mid].id < id) lo = mid + 1; else hi = mid;
    }
    return lo < g_np && g_passives[lo].id == id ? &g_passives[lo] : NULL;
}

/* Búsqueda binaria en una tabla del archivo ordenada por su primer u32. */
static int file_find(long off, uint32_t count, size_t size, uint32_t key, void *out) {
    uint32_t lo = 0, hi = count;
    while (lo < hi) {
        uint32_t mid = (lo + hi) / 2;
        if (fseek(g_file, off + (long)(mid * size), SEEK_SET) != 0 || fread(out, size, 1, g_file) != 1) return 0;
        uint32_t id = *(const uint32_t *)out;
        if (id == key) return 1;
        if (id < key) lo = mid + 1; else hi = mid;
    }
    return 0;
}

/* Lo que la unidad ya aprendió (UnitSeriesLvAcquireMst): `passive` 1 = pasivas, 0 = habilidades y magias. */
static int acquired(uint32_t unit, int level, uint32_t *ids, int max, int passive) {
    UnitEntry entry, *u = &entry;
    if (!g_file || !file_find(g_unit_off, g_nu, sizeof(entry), unit, &entry)) return 0;
    static Learn rows[192];
    int n = u->count > 192 ? 192 : u->count, out = 0;
    if (fseek(g_file, g_learn_off + (long)(u->first * sizeof(Learn)), SEEK_SET) != 0 ||
        fread(rows, sizeof(Learn), (size_t)n, g_file) != (size_t)n) return 0;
    for (int i = 0; i < n && out < max; i++) {
        if ((rows[i].pad & 1) != passive) continue;
        /* las de una rareza anterior ya se aprendieron; las de la actual, al llegar a su nivel */
        if (rows[i].rarity >= u->rarity && rows[i].level > level) continue;
        int dup = 0;
        for (int j = 0; j < out; j++) dup |= ids[j] == rows[i].ability;
        if (!dup) ids[out++] = rows[i].ability;
    }
    return out;
}

int passives_sex(uint32_t unit) {
    UnitEntry entry;
    return g_file && file_find(g_unit_off, g_nu, sizeof(entry), unit, &entry) ? entry.pad & 15 : 0;
}

int passives_nv_type(uint32_t unit) {
    UnitEntry entry;
    return g_file && file_find(g_unit_off, g_nu, sizeof(entry), unit, &entry) ? entry.pad >> 4 : 0;
}

int passives_learned(uint32_t unit, int level, uint32_t *ids, int max) { return acquired(unit, level, ids, max, 1); }
int passives_skills(uint32_t unit, int level, uint32_t *ids, int max) { return acquired(unit, level, ids, max, 0); }

int passives_of_equip(uint32_t equip, uint32_t *ids, int max) {
    EquipEntry entry, *e = &entry;
    int n = 0;
    if (!g_file || !file_find(g_equip_off, g_nq, sizeof(entry), equip, &entry)) return 0;
    for (int i = 0; e && i < 4 && n < max; i++) if (e->ability[i]) ids[n++] = e->ability[i];
    return n;
}

static int add_effects(uint32_t ability, PassiveEffect *out, int n, int max) {
    const Passive *p = find_passive(ability);
    if (!p || n >= max) return n;
    int count = p->count;
    if (count > max - n) count = max - n;
    if (fseek(g_file, g_eff_off + (long)(p->first * sizeof(PassiveEffect)), SEEK_SET) == 0 &&
        fread(out + n, sizeof(PassiveEffect), (size_t)count, g_file) == (size_t)count) n += count;
    return n;
}

int (*passives_extra)(uint32_t unit, uint32_t *ids, int max);

int passives_collect(uint32_t unit, int level, const uint32_t *equip, const uint32_t *materia, PassiveEffect *out, int max) {
    if (!g_file) return 0;
    uint32_t ids[64];
    int n = 0, count = passives_learned(unit, level, ids, 64);
    for (int i = 0; i < count; i++) n = add_effects(ids[i], out, n, max);
    for (int slot = 0; materia && slot < MATERIA_SLOTS; slot++) {   /* pasiva de la materia de habilidad */
        const MateriaRecord *m = materia[slot] ? passives_materia(materia[slot]) : NULL;
        if (m && m->ability && find_passive(m->ability)) n = add_effects(m->ability, out, n, max);
    }
    for (int slot = 0; equip && slot < 6; slot++) {
        if (!equip[slot]) continue;
        count = passives_of_equip(equip[slot], ids, 4);
        for (int i = 0; i < count; i++) n = add_effects(ids[i], out, n, max);
    }
    if (passives_extra) {   /* las de la Vision Card que lleva (UnitSkillUtil::setupVisionCardSkillList) */
        count = passives_extra(unit, ids, 64);
        for (int i = 0; i < count; i++) if (find_passive(ids[i])) n = add_effects(ids[i], out, n, max);
    }
    return n;
}

int passives_dual_wield(uint32_t unit, int level, const uint32_t *equip, const uint32_t *materia, int category) {
    static PassiveEffect pe[128];
    int n = passives_collect(unit, level, equip, materia, pe, 128);
    for (int k = 0; k < n; k++) {
        if (pe[k].type != PV_DUAL_WIELD) continue;
        if (!pe[k].count) return 1;   /* "none": cualquier arma a una mano */
        for (int i = 0; i < pe[k].count; i++) if (passive_has(&pe[k], i, category)) return 1;
    }
    return 0;
}

const char *passive_name(uint32_t ability) {
    static char name[48];
    const Passive *p = g_file ? find_passive(ability) : NULL;
    name[0] = '\0';
    if (p && fseek(g_file, g_name_off + (long)p->name, SEEK_SET) == 0) {
        size_t got = fread(name, 1, sizeof(name) - 1, g_file);
        name[got] = '\0';
    }
    return name;
}

uint32_t passives_tribes(uint32_t monster) {
    MonsterEntry m;
    return g_file && file_find(g_mon_off, g_nmon, sizeof(m), monster, &m) ? m.tribes : 0;
}

int passives_monster_drops(uint32_t monster, int *lb_limit, int *summon_limit) {
    MonsterEntry m;
    *lb_limit = *summon_limit = 0;
    if (!g_file || !file_find(g_mon_off, g_nmon, sizeof(m), monster, &m)) return 0;
    *lb_limit = m.lb_limit;
    *summon_limit = m.summon_limit;
    return 1;
}

int passive_has(const PassiveEffect *e, int i, int v) {
    if (i < 0 || i >= 8) return 0;
    if (e->lists & (1 << i)) return v >= 0 && v < 32 && ((uint32_t)e->p[i] >> v) & 1;
    return e->p[i] == v;
}

int passives_unit_info(uint32_t unit, UnitInfo *out) {
    UnitEntry e;
    memset(out, 0, sizeof(*out));
    if (!g_file || !file_find(g_unit_off, g_nu, sizeof(e), unit, &e)) return 0;
    out->rarity = e.rarity;
    out->sex = e.pad & 15;
    out->nv_type = e.pad >> 4;
    out->slots = e.slots;
    out->drop_check = e.drop_check;
    memcpy(out->affinity, e.affinity, 4);
    out->series = e.series;
    return 1;
}

const MateriaRecord *passives_materia(uint32_t id) {
    static MateriaRecord cache[8];
    static int next;
    for (int i = 0; i < 8; i++) if (cache[i].id == id && id) return &cache[i];
    MateriaRecord m;
    if (!g_file || !id || !file_find(g_mat_off, g_nm, sizeof(m), id, &m)) return NULL;
    cache[next] = m;
    const MateriaRecord *r = &cache[next];
    next = (next + 1) % 8;
    return r;
}

static void read_text(long off, char *out, int size) {
    out[0] = '\0';
    if (fseek(g_file, g_name_off + off, SEEK_SET) == 0) {
        size_t got = fread(out, 1, (size_t)size - 1, g_file);
        out[got] = '\0';
    }
}

void passives_materia_text(const MateriaRecord *m, char *name, int name_size, char *desc, int desc_size) {
    if (name) read_text((long)m->name_off, name, name_size);
    if (desc) read_text((long)m->desc_off, desc, desc_size);
}

int passives_materia_owner(const MateriaRecord *m, uint32_t series) {
    if (m->owner_off == 0xFFFFFFFFu) return 1;
    uint16_t n = 0;
    if (fseek(g_file, g_owner_off + (long)m->owner_off, SEEK_SET) != 0 || fread(&n, 2, 1, g_file) != 1) return 0;
    for (int i = 0; i < n; i++) {
        uint32_t s;
        if (fread(&s, 4, 1, g_file) != 1) return 0;
        if (s == series) return 1;
    }
    return 0;
}

int passives_is_passive(uint32_t ability) { return g_file && find_passive(ability) != NULL; }
