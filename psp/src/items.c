#include "items.h"
#include "recipes.h"
#include "passives.h"
#include "roster.h"

#include <stdlib.h>
#include <string.h>

typedef char check_equip[sizeof(EquipRecord) == 176 ? 1 : -1];
typedef char check_town[sizeof(Town) == 48 ? 1 : -1];
typedef char check_consumable[sizeof(Consumable) == 96 ? 1 : -1];
typedef struct { uint32_t id, pad, mask_lo, mask_hi; } UnitMask;
typedef struct { uint16_t town, pad; uint32_t item; } Stock;
typedef struct { uint32_t monster, item; uint16_t chance, pad; } Drop;

static EquipRecord *g_equips;
static UnitMask *g_masks;
static Town *g_towns;
static Stock *g_stock;
static Drop *g_drops;
static Consumable *g_consumables;
static uint32_t g_consumable_count;
static uint32_t g_equip_count, g_mask_count, g_town_count, g_stock_count, g_drop_count;

int items_load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    struct { char magic[4]; uint32_t equips, masks, towns, stock, drops, consumables, pad; } h;
    int ok = fread(&h, sizeof(h), 1, f) == 1 && memcmp(h.magic, "FIT2", 4) == 0;
    if (ok) {
        g_equips = malloc(h.equips * sizeof(EquipRecord) + 4);
        g_masks = malloc(h.masks * sizeof(UnitMask) + 4);
        g_towns = malloc(h.towns * sizeof(Town) + 4);
        g_stock = malloc(h.stock * sizeof(Stock) + 4);
        g_drops = malloc(h.drops * sizeof(Drop) + 4);
        g_consumables = malloc(h.consumables * sizeof(Consumable) + 4);
        ok = g_equips && g_masks && g_towns && g_stock && g_drops &&
             fread(g_equips, sizeof(EquipRecord), h.equips, f) == h.equips &&
             fread(g_masks, sizeof(UnitMask), h.masks, f) == h.masks &&
             fread(g_towns, sizeof(Town), h.towns, f) == h.towns &&
             fread(g_stock, sizeof(Stock), h.stock, f) == h.stock &&
             fread(g_drops, sizeof(Drop), h.drops, f) == h.drops &&
             g_consumables && fread(g_consumables, sizeof(Consumable), h.consumables, f) == h.consumables;
        if (ok) {
            g_equip_count = h.equips; g_mask_count = h.masks; g_town_count = h.towns;
            g_stock_count = h.stock; g_drop_count = h.drops; g_consumable_count = h.consumables;
        }
    }
    fclose(f);
    return ok;
}

const EquipRecord *items_equip(uint32_t id) {
    int lo = 0, hi = (int)g_equip_count - 1;
    while (id && lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_equips[mid].id == id) return &g_equips[mid];
        if (g_equips[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

const Consumable *items_consumable(uint32_t id) {
    int lo = 0, hi = (int)g_consumable_count - 1;
    while (id && lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_consumables[mid].id == id) return &g_consumables[mid];
        if (g_consumables[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

int items_info(uint32_t id, const char **name, const char **desc, uint32_t *price, uint32_t *sell) {
    const EquipRecord *e = items_equip(id);
    const Consumable *c = e ? NULL : items_consumable(id);
    const RecipeBook *b = e || c ? NULL : recipe_book(id);
    if (b) {   /* libro de recetas (tipo 60): precio de RecipeBookMst, no se vende */
        static char bname[48], bdesc[48];
        const char *out = NULL;
        if (b->out_kind != 60 && b->out_id != id) items_info(b->out_id, &out, NULL, NULL, NULL);
        snprintf(bname, sizeof(bname), "Recipe: %s", out && out[0] ? out : b->name);
        snprintf(bdesc, sizeof(bdesc), "To craft %s", out && out[0] ? out : b->name);
        if (name) *name = bname;
        if (desc) *desc = bdesc;
        if (price) *price = b->price;
        if (sell) *sell = 0;
        return 1;
    }
    if (!e && !c) {   /* materia (passives.dat) */
        const MateriaRecord *m = passives_materia(id);
        if (!m) return 0;
        static char mname[40], mdesc[48];
        passives_materia_text(m, mname, sizeof(mname), mdesc, sizeof(mdesc));
        if (name) *name = mname;
        if (desc) *desc = mdesc;
        if (price) *price = m->price;
        if (sell) *sell = m->sell;
        return 1;
    }
    if (name) *name = e ? e->name : c->name;
    if (desc) *desc = e ? e->desc : c->desc;
    if (price) *price = e ? e->price : c->price;
    if (sell) *sell = e ? e->sell : c->sell;
    return 1;
}

static const UnitMask *unit_mask(uint32_t id) {
    int lo = 0, hi = (int)g_mask_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_masks[mid].id == id) return &g_masks[mid];
        if (g_masks[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return NULL;
}

int items_fits(uint32_t unit_id, const EquipRecord *e, int slot) {
    if (!e) return 0;
    static const uint8_t wanted[EQUIP_SLOTS] = {SLOT_WEAPON, SLOT_SHIELD, SLOT_HEAD, SLOT_BODY, SLOT_ACCESSORY, SLOT_ACCESSORY};
    if (slot < 0 || slot >= EQUIP_SLOTS) return 0;
    if (slot == 1 && e->slot == SLOT_WEAPON) {
        /* doble empuñadura (pasiva 14, AbilityMst::isDualWieldAbility): un arma a una mano en la otra mano si
         * las dos armas son de categorías que permite la pasiva */
        uint32_t *eq = unit_equipment(unit_id);
        const EquipRecord *main_hand = items_equip(eq[0]);
        int level = roster_level(unit_id);
        if (e->twohand || (main_hand && main_hand->twohand)) return 0;
        uint32_t *mat = unit_materia(unit_id);
        if (!passives_dual_wield(unit_id, level, eq, mat, e->type)) return 0;
        if (main_hand && main_hand->slot == SLOT_WEAPON && !passives_dual_wield(unit_id, level, eq, mat, main_hand->type)) return 0;
    } else if (e->slot != wanted[slot]) return 0;
    if (e->slot == SLOT_ACCESSORY) return 1;   /* los accesorios los lleva cualquiera */
    const UnitMask *m = unit_mask(unit_id);
    if (!m || e->type >= 64) return 0;
    uint32_t bits = e->type < 32 ? m->mask_lo : m->mask_hi;
    return (bits >> (e->type & 31)) & 1;
}

/* tipos de equipo que puede llevar la unidad (UnitMst yY7U9TsP; bit = tipo): 0 si no se sabe */
int items_unit_types(uint32_t unit_id, uint32_t out[2]) {
    const UnitMask *m = unit_mask(unit_id);
    if (!m) return 0;
    out[0] = m->mask_lo;
    out[1] = m->mask_hi;
    return 1;
}

int items_town_count(void) { return (int)g_town_count; }
const Town *items_town(int i) { return i >= 0 && i < (int)g_town_count ? &g_towns[i] : NULL; }

int items_stock(int town, uint32_t *out, int max) {
    return items_stock_store(town, 0, out, max);
}

/* store = tienda del pueblo (F_TOWN_STORE_MST Z20mNDvL % 100); 0 = todas, sin repetir */
int items_stock_store(int town, int store, uint32_t *out, int max) {
    int n = 0;
    for (uint32_t i = 0; i < g_stock_count && n < max; i++) {
        if (g_stock[i].town != town || (store && g_stock[i].pad != store)) continue;
        int dup = 0;
        for (int k = 0; k < n && !dup; k++) dup = out[k] == g_stock[i].item;
        if (!dup) out[n++] = g_stock[i].item;
    }
    return n;
}

/* Filas de botín (clase 0) o de robar (1 normal, 2 raro, 3 único) del monstruo; están ordenadas por monstruo. */
static int loot_rows(uint32_t monster, int steal, uint32_t *ids, int *chances, int *kinds, int max) {
    int lo = 0, hi = (int)g_drop_count;
    while (lo < hi) { int mid = (lo + hi) / 2; if (g_drops[mid].monster < monster) lo = mid + 1; else hi = mid; }
    int n = 0;
    for (uint32_t i = (uint32_t)lo; i < g_drop_count && g_drops[i].monster == monster && n < max; i++) {
        if ((g_drops[i].pad != 0) != steal) continue;
        ids[n] = g_drops[i].item;
        chances[n] = g_drops[i].chance;
        if (kinds) kinds[n] = g_drops[i].pad;
        n++;
    }
    return n;
}
int items_drops(uint32_t monster, uint32_t *ids, int *chances, int max) { return loot_rows(monster, 0, ids, chances, NULL, max); }
int items_steals(uint32_t monster, uint32_t *ids, int *chances, int *kinds, int max) {
    return loot_rows(monster, 1, ids, chances, kinds, max);
}

/* ---------------------------------------------------------------- lo del jugador */
#define INV_MAX 2048
#define EQUIPPED_MAX 1024
typedef struct { uint32_t id; int32_t count; } InvEntry;
typedef struct { uint32_t unit; uint32_t items[EQUIP_SLOTS]; } UnitEquip;
static InvEntry g_inv[INV_MAX];
static int g_inv_count;
static UnitEquip g_equipped[EQUIPPED_MAX];
static int g_equipped_count;
uint32_t g_gil = 3000;

static InvEntry *inv_find(uint32_t id, int create) {
    for (int i = 0; i < g_inv_count; i++) if (g_inv[i].id == id) return &g_inv[i];
    if (!create || g_inv_count >= INV_MAX) return NULL;
    g_inv[g_inv_count] = (InvEntry){id, 0};
    return &g_inv[g_inv_count++];
}

int inv_count(uint32_t id) {
    InvEntry *e = inv_find(id, 0);
    return e ? e->count : 0;
}

/* tope de cada objeto (F_ITEM_MST 9J6uRe8f: 999 casi siempre; 9999 / 99999 las monedas y fichas de cambio) */
static uint32_t *g_caps, g_cap_count;
void items_caps_load(const char *path) {
    FILE *f = fopen(path, "rb");
    char m[4];
    uint32_t n = 0;
    if (f && fread(m, 1, 4, f) == 4 && !memcmp(m, "FCAP", 4) && fread(&n, 4, 1, f) == 1 && n < 100000) {
        g_caps = malloc(n * 8 + 8);
        if (g_caps && fread(g_caps, 8, n, f) == n) g_cap_count = n;
    }
    if (f) fclose(f);
}
int items_cap(uint32_t id) {
    int lo = 0, hi = (int)g_cap_count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (g_caps[mid * 2] == id) return (int)g_caps[mid * 2 + 1];
        if (g_caps[mid * 2] < id) lo = mid + 1; else hi = mid - 1;
    }
    return 999;
}

void inv_add(uint32_t id, int n) {
    InvEntry *e = inv_find(id, 1);
    if (!e) return;
    e->count += n;
    if (e->count < 0) e->count = 0;
    int cap = items_cap(id);
    if (e->count > cap) e->count = cap;
}

int inv_size(void) {
    int n = 0;
    for (int i = 0; i < g_inv_count; i++) n += g_inv[i].count > 0;
    return n;
}

uint32_t inv_id_at(int index) {
    for (int i = 0; i < g_inv_count; i++)
        if (g_inv[i].count > 0 && index-- == 0) return g_inv[i].id;
    return 0;
}

static uint32_t *main_equipment(uint32_t unit) {
    for (int i = 0; i < g_equipped_count; i++) if (g_equipped[i].unit == unit) return g_equipped[i].items;
    static uint32_t empty[EQUIP_SLOTS];
    if (g_equipped_count >= EQUIPPED_MAX) { memset(empty, 0, sizeof(empty)); return empty; }
    memset(&g_equipped[g_equipped_count], 0, sizeof(UnitEquip));
    g_equipped[g_equipped_count].unit = unit;
    return g_equipped[g_equipped_count++].items;
}
static uint32_t *main_materia(uint32_t unit);

/* ---------------------------------------------------------------- equipo de los grupos aparte
 * El repo (exvius_actions.unit_equip y player_state._equip_rows): el equipo normal es el de cada unidad; los
 * grupos aparte (8 Dark Visions / World of Visions, 11 Clash of Wills) guardan en party['loadouts'] lo que
 * cambia (equipo y materia por separado) y lo demás sigue al de la unidad («Separate modes alone use party
 * overrides»). Lo que se pone ahí no sale del inventario: cuenta contra lo que tienes (puesto o no). */
#define LOADOUT_MAX 256
typedef struct { uint8_t kind, has_eq, has_mat, pad; uint32_t unit; uint32_t eq[EQUIP_SLOTS]; uint32_t mat[MATERIA_SLOTS]; } Loadout;
static Loadout g_lo[LOADOUT_MAX];
static int g_lo_count, g_lo_kind;

static Loadout *loadout_find(int kind, uint32_t unit, int create) {
    for (int i = 0; i < g_lo_count; i++) if (g_lo[i].kind == kind && g_lo[i].unit == unit) return &g_lo[i];
    if (!create || g_lo_count >= LOADOUT_MAX) return NULL;
    memset(&g_lo[g_lo_count], 0, sizeof(Loadout));
    g_lo[g_lo_count].kind = (uint8_t)kind;
    g_lo[g_lo_count].unit = unit;
    return &g_lo[g_lo_count++];
}

static int count_in(const uint32_t *a, int n, uint32_t id) {
    int c = 0;
    for (int i = 0; i < n; i++) c += a[i] == id;
    return c;
}

/* Cuántas quedan para ponerse en el grupo activo: en el normal, las del inventario; en uno aparte, las que
 * tienes menos las que llevan sus unidades (las que no lo cambiaron llevan lo del grupo normal). */
int items_available(uint32_t id) {
    int n = inv_count(id);
    if (!g_lo_kind || !id) return n;
    for (int i = 0; i < g_lo_count; i++) {
        Loadout *l = &g_lo[i];
        if (l->kind != g_lo_kind) continue;
        if (l->has_eq) n += count_in(main_equipment(l->unit), EQUIP_SLOTS, id) - count_in(l->eq, EQUIP_SLOTS, id);
        if (l->has_mat) n += count_in(main_materia(l->unit), MATERIA_SLOTS, id) - count_in(l->mat, MATERIA_SLOTS, id);
    }
    return n;
}

/* Recorre lo que se puede poner (cantidad disponible > 0). */
uint32_t items_pool_at(int index) {
    if (!g_lo_kind) return inv_id_at(index);
    for (int i = 0; i < g_inv_count; i++)
        if (items_available(g_inv[i].id) > 0 && index-- == 0) return g_inv[i].id;
    return 0;
}

/* Si al cambiar de grupo el aparte lleva más de lo que tienes (vendiste o pusiste en el normal la última
 * copia), se quita de sus unidades hasta que cuadre. */
static void loadout_sanitize(void) {
    for (int i = 0; i < g_lo_count; i++) {
        Loadout *l = &g_lo[i];
        if (l->kind != g_lo_kind) continue;
        for (int s = 0; s < EQUIP_SLOTS; s++) if (l->has_eq && l->eq[s] && items_available(l->eq[s]) < 0) l->eq[s] = 0;
        for (int s = 0; s < MATERIA_SLOTS; s++) if (l->has_mat && l->mat[s] && items_available(l->mat[s]) < 0) l->mat[s] = 0;
    }
}

void items_loadout(int kind) {
    g_lo_kind = kind == 8 || kind == 11 ? kind : 0;
    if (g_lo_kind) loadout_sanitize();
}

uint32_t *unit_equipment(uint32_t unit) {
    Loadout *l = g_lo_kind ? loadout_find(g_lo_kind, unit, 0) : NULL;
    return l && l->has_eq ? l->eq : main_equipment(unit);
}

static int set_loadout_equip(uint32_t unit, int slot, uint32_t item) {
    const EquipRecord *e = items_equip(item);
    if (item && (!e || items_available(item) <= 0 || !items_fits(unit, e, slot))) return 0;
    Loadout *l = loadout_find(g_lo_kind, unit, 1);
    if (!l) return 0;
    if (!l->has_eq) { memcpy(l->eq, main_equipment(unit), sizeof(l->eq)); l->has_eq = 1; }
    uint32_t *eq = l->eq;
    eq[slot] = item;
    if (item && slot == 0 && e->twohand) eq[1] = 0;
    if (item && slot == 1) {
        const EquipRecord *w = items_equip(eq[0]);
        if (w && w->twohand) eq[0] = 0;
    }
    return 1;
}

int equip_set(uint32_t unit, int slot, uint32_t item) {
    if (slot < 0 || slot >= EQUIP_SLOTS) return 0;
    if (g_lo_kind) return set_loadout_equip(unit, slot, item);
    uint32_t *eq = main_equipment(unit);
    const EquipRecord *e = items_equip(item);
    if (item && (!e || inv_count(item) <= 0 || !items_fits(unit, e, slot))) return 0;
    if (eq[slot]) inv_add(eq[slot], 1);
    eq[slot] = 0;
    if (item) {
        inv_add(item, -1);
        eq[slot] = item;
        if (slot == 0 && e->twohand && eq[1]) { inv_add(eq[1], 1); eq[1] = 0; }   /* a dos manos: fuera el escudo */
    }
    if (slot == 1 && item) {
        const EquipRecord *w = items_equip(eq[0]);
        if (w && w->twohand) { inv_add(eq[0], 1); eq[0] = 0; }
    }
    return 1;
}

void loadouts_write(FILE *f) {
    uint32_t n = (uint32_t)g_lo_count;
    fwrite("SPL1", 4, 1, f);
    fwrite(&n, 4, 1, f);
    fwrite(g_lo, sizeof(Loadout), n, f);
}

void loadouts_read(FILE *f) {
    char magic[4];
    uint32_t n = 0;
    g_lo_count = 0;
    g_lo_kind = 0;
    if (fread(magic, 1, 4, f) != 4 || memcmp(magic, "SPL1", 4) || fread(&n, 4, 1, f) != 1) return;
    for (uint32_t i = 0; i < n && g_lo_count < LOADOUT_MAX; i++)
        if (fread(&g_lo[g_lo_count], sizeof(Loadout), 1, f) == 1) g_lo_count++;
}

/* ---------------------------------------------------------------- materia puesta */
typedef struct { uint32_t unit; uint32_t m[MATERIA_SLOTS]; } UnitMateria;
static UnitMateria g_materia[EQUIPPED_MAX];
static int g_materia_count;

static uint32_t *main_materia(uint32_t unit) {
    for (int i = 0; i < g_materia_count; i++) if (g_materia[i].unit == unit) return g_materia[i].m;
    static uint32_t empty[MATERIA_SLOTS];
    if (g_materia_count >= EQUIPPED_MAX) { memset(empty, 0, sizeof(empty)); return empty; }
    memset(&g_materia[g_materia_count], 0, sizeof(UnitMateria));
    g_materia[g_materia_count].unit = unit;
    return g_materia[g_materia_count++].m;
}

uint32_t *unit_materia(uint32_t unit) {
    Loadout *l = g_lo_kind ? loadout_find(g_lo_kind, unit, 0) : NULL;
    return l && l->has_mat ? l->mat : main_materia(unit);
}

/* UnitEquipUtil::checkUnitEquipMateria: ranura que la unidad tiene (MateriaCnt), no la ranura extra
 * (EquipSlotType 1), no repetida en la unidad, magia de un rango que su afinidad alcanza
 * (UnitSkillUtil::checkLearnMagicCondition), habilidad con dueño solo para esa serie
 * (checkLearnAbilityCondition) y no más de las que permite su grupo de MateriaLimitMst (isLimitedMateria). */
int materia_fits(uint32_t unit, int slot, uint32_t id) {
    UnitInfo u;
    const MateriaRecord *m = passives_materia(id);
    if (!m || !passives_unit_info(unit, &u) || slot < 0 || slot >= u.slots || m->slot_type != 0) return 0;
    uint32_t *mat = unit_materia(unit);
    for (int i = 0; i < MATERIA_SLOTS; i++) if (i != slot && mat[i] == id) return 0;
    if (m->magic) {
        int level = m->magic_type >= 1 && m->magic_type <= 4 ? u.affinity[m->magic_type - 1] : 0;
        if (m->magic_rank > level) return 0;
    }
    if (m->ability && !passives_materia_owner(m, u.series)) return 0;
    if (m->group) {
        uint16_t group = m->group;
        uint8_t limit = m->limit;
        int same = 0;
        for (int i = 0; i < MATERIA_SLOTS; i++) {
            const MateriaRecord *o = i != slot && mat[i] ? passives_materia(mat[i]) : NULL;
            if (o && o->group == group) same++;
        }
        if (same >= limit) return 0;
    }
    return 1;
}

int materia_set(uint32_t unit, int slot, uint32_t id) {
    if (slot < 0 || slot >= MATERIA_SLOTS) return 0;
    if (g_lo_kind) {
        if (id && (items_available(id) <= 0 || !materia_fits(unit, slot, id))) return 0;
        Loadout *l = loadout_find(g_lo_kind, unit, 1);
        if (!l) return 0;
        if (!l->has_mat) { memcpy(l->mat, main_materia(unit), sizeof(l->mat)); l->has_mat = 1; }
        l->mat[slot] = id;
        return 1;
    }
    if (id && (inv_count(id) <= 0 || !materia_fits(unit, slot, id))) return 0;
    uint32_t *mat = main_materia(unit);
    if (mat[slot]) inv_add(mat[slot], 1);
    mat[slot] = 0;
    if (id) { inv_add(id, -1); mat[slot] = id; }
    return 1;
}

void materia_write(FILE *f) {
    uint32_t n = (uint32_t)g_materia_count;
    fwrite(&n, 4, 1, f);
    fwrite(g_materia, sizeof(UnitMateria), n, f);
}

void materia_read(FILE *f) {
    uint32_t n = 0;
    g_materia_count = 0;
    if (fread(&n, 4, 1, f) != 1) return;
    for (uint32_t i = 0; i < n && g_materia_count < EQUIPPED_MAX; i++)
        if (fread(&g_materia[g_materia_count], sizeof(UnitMateria), 1, f) == 1) g_materia_count++;
}

void items_write(FILE *f) {
    fwrite(&g_gil, 4, 1, f);
    uint32_t n = (uint32_t)g_inv_count;
    fwrite(&n, 4, 1, f);
    fwrite(g_inv, sizeof(InvEntry), n, f);
    n = (uint32_t)g_equipped_count;
    fwrite(&n, 4, 1, f);
    fwrite(g_equipped, sizeof(UnitEquip), n, f);
}

void items_read(FILE *f) {
    uint32_t n = 0;
    if (fread(&g_gil, 4, 1, f) != 1) return;
    if (fread(&n, 4, 1, f) != 1) return;
    g_inv_count = 0;
    for (uint32_t i = 0; i < n && g_inv_count < INV_MAX; i++)
        if (fread(&g_inv[g_inv_count], sizeof(InvEntry), 1, f) == 1) g_inv_count++;
    if (fread(&n, 4, 1, f) != 1) return;
    g_equipped_count = 0;
    for (uint32_t i = 0; i < n && g_equipped_count < EQUIPPED_MAX; i++)
        if (fread(&g_equipped[g_equipped_count], sizeof(UnitEquip), 1, f) == 1) g_equipped_count++;
}

void items_new_game(void) {
    static const uint32_t start[][2] = {{101000100, 5}, {101001100, 2}, {101003100, 2}};   /* Poción, Éter, Cola de fénix */
    for (unsigned i = 0; i < sizeof(start) / sizeof(start[0]); i++)
        if (items_consumable(start[i][0])) inv_add(start[i][0], (int)start[i][1]);
}
