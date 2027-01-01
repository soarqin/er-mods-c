#include "map.h"
#include <er_param/defs/bonfire_warp_param.h>
#include <er_param/defs/world_map_point_param.h>
_Static_assert(sizeof(er_bonfire_warp_param_t) == 236, "grace layout");
_Static_assert(sizeof(er_world_map_point_param_t) == 256, "point layout");

static SRWLOCK snapshot_lock = SRWLOCK_INIT;
static snapshot current;
// Draw callbacks are serialized. Only the marker array needs to outlive the copy.
static marker *drawing;
void acquire_snapshot(snapshot *s) {
    AcquireSRWLockExclusive(&snapshot_lock);
    *s = current;
    drawing = s->items;
    ReleaseSRWLockExclusive(&snapshot_lock);
}
void release_snapshot(void) {
    AcquireSRWLockExclusive(&snapshot_lock);
    marker *old = drawing != current.items ? drawing : NULL;
    drawing = NULL;
    ReleaseSRWLockExclusive(&snapshot_lock);
    free(old);
}
typedef struct {
    int32_t id;
    float x, y;
    uint8_t map, icon;
    uint16_t pad;
} record;
_Static_assert(sizeof(record) == 16, "marker record");
static void saved(snapshot *s, bool memo) {
    uintptr_t save = ptr(s->state.viewModel + (memo ? 0x378 : 0x338));
    struct {
        uintptr_t records;
        uint64_t capacity;
    } table;
    uint64_t count;
    record a[100];
    if (!save || !READ(save + 8, table) || !table.capacity || table.capacity > (memo ? 100 : 10) || !READ(save + 64, count) ||
        count > table.capacity || !copy_at(table.records, a, table.capacity * sizeof(record)))
        return;
    unsigned live = 0;
    for (unsigned i = 0; i < table.capacity; i++)
        live += a[i].id >= 0;
    if (live != count) return;
    for (unsigned i = 0; i < table.capacity && (memo || i < 5) && s->placed < _countof(s->saved); i++) {
        record p = a[i];
        if (p.id < 0 || !isfinite(p.x) || !isfinite(p.y) || !p.icon || p.icon > (memo ? 10 : 1) ||
            p.map != (s->map == 2 ? 10 : s->map))
            continue;
        s->saved[s->placed++] =
            (marker){.id = p.id, .group = memo ? MEMO : BEACON, .x = p.x, .y = p.y, .icon = memo ? STAMP + p.icon - 1 : i + 1};
    }
}

typedef struct {
    uint8_t origin[4];
    float params[6];
    uintptr_t head;
} converter;
typedef struct {
    uintptr_t head;
    uint32_t raw, target;
    float delta[3];
} conversion;
static conversion cache[4096];
static const conversion *lookup(uintptr_t head, uint32_t raw) {
    if (!head) return NULL;
    conversion *slot = &cache[((raw * 2654435761u) >> 20) ^ (head & 4095)];
    if (slot->head == head && slot->raw == raw) return slot->target ? slot : NULL;
    uintptr_t node;
    if (!find_map_node(head, 28, raw, &node)) return NULL;
    conversion result = {head, raw};
    if (node && (!READ(node + 32, result.target) || !READ(node + 36, result.delta))) return NULL;
    *slot = result;
    return slot->target ? slot : NULL;
}
typedef struct {
    snapshot *s;
    converter converters[8];
    unsigned n, home, capacity;
    uint8_t *graces;
    size_t bytes;
} collection;
static uint32_t raw_map(unsigned area, unsigned x, unsigned z) {
    return area << 24 | x << 16 | z << 8;
}
static void append(collection *c, marker item, uint32_t raw, float x, float z) {
    snapshot *s = c->s;
    if (!item.runtime && (!item.icon || item.icon >= HOME)) return;
    for (unsigned i = 0; i < c->n; i++) {
        converter *v = c->converters + i;
        uint32_t target = raw;
        float px = x, pz = z;
        if ((raw >> 24) != 60 && (raw >> 24) != 61) {
            const conversion *conv = lookup(v->head, raw);
            if (!conv) continue;
            target = conv->target;
            px += conv->delta[0];
            pz += conv->delta[2];
        }
        if ((target >> 24) != v->origin[3]) continue;
        float *p = v->params;
        item.x = (px + ((int)((target >> 16) & 255) - v->origin[2]) * 256.f - p[0]) * p[5] + p[3];
        item.y = -(pz + ((int)((target >> 8) & 255) - v->origin[1]) * 256.f - p[2]) * p[5] + p[4];
        if (isfinite(item.x) && isfinite(item.y) && isfinite(item.angle)) {
            if (s->count == c->capacity) {
                unsigned capacity = c->capacity ? c->capacity * 2 : 256;
                marker *items = realloc(s->items, capacity * sizeof *items);
                if (!items) return;
                c->capacity = capacity;
                s->items = items;
            }
            s->items[s->count++] = item;
        }
        return;
    }
}
static bool enabled(unsigned id) {
    return !id || id == UINT_MAX || api->flag(id);
}
static bool active(const uint8_t *p, unsigned i, unsigned offset) {
    if ((int32_t)read_u32(p + 48 + i * 12) < 0 || !enabled(read_u32(p + 52 + i * 12)) || !enabled(read_u32(p + offset + i * 4))) return false;
    unsigned a = read_u32(p + 56 + i * 12), b = read_u32(p + offset + 32 + i * 4);
    return (!a || a == UINT_MAX) && (!b || b == UINT_MAX) ? true : !enabled(a) || !enabled(b);
}
static bool has_text(const uint8_t *p, bool alt, unsigned offset) {
    for (unsigned i = 0; i < 8; i++)
        if ((!alt || p[144 + i] == 1) && active(p, i, offset)) return true;
    return false;
}
static void common(void *user, uint32_t id, const uint8_t *p, size_t bytes) {
    if (!id && bytes >= 0x27c) ((collection *)user)->home = read_u32(p + 0x278);
}
static void grace(void *user, uint32_t id, const uint8_t *p, size_t bytes) {
    collection *c = user;
    er_bonfire_warp_param_t row = {0};
    if (bytes < 48) return;
    memcpy(&row, p, bytes < sizeof row ? bytes : sizeof row);
    bool home = c->home && id == c->home;
    if (!home && !api->flag(row.eventflagId)) return;
    const ERGameLayout *layout = api->layout();
    bool alt = layout->alternateIcons && bytes >= sizeof row && has_text(p, true, 168);
    unsigned icon = alt && row.altIconId ? row.altIconId : row.iconId;
    for (size_t i = 0; i < c->bytes; i += layout->graceStride) {
        uint8_t *e = c->graces + i;
        if (read_u32(e + 0x238) != id) continue;
        unsigned offset = e[layout->graceNormalOffset] ? 0x248 : 0x288;
        if (alt) offset += 0x80;
        if (offset + 4 <= layout->graceStride) {
            unsigned live = read_u32(e + offset);
            if (live) icon = live;
        }
        break;
    }
    unsigned raw = raw_map(row.areaNo, row.gridXNo, row.gridZNo);
    if (home) {
        c->s->home = c->s->state.rawMapId == raw;
        c->s->home_icon = icon;
        return;
    }
    if (!(p[30] & (1u << c->s->map))) return;
    append(c, (marker){.id = id, .icon = icon, .group = WARP, .cleared = api->flag(row.clearedEventFlagId)}, raw, row.posX,
           row.posZ);
}
static void point(void *user, uint32_t id, const uint8_t *p, size_t bytes) {
    collection *c = user;
    er_world_map_point_param_t row = {0};
    if (bytes < 168 || !(p[24] & (1u << c->s->map))) return;
    memcpy(&row, p, bytes < sizeof row ? bytes : sizeof row);
    bool other = id < 78500 || row.iconId == 80;
    if (other && !cfg.others) return;
    bool distant = !enabled(row.eventFlagId);
    if (distant && !api->flag(row.distViewEventFlagId)) return;
    if (!row.isAreaIcon && !row.isEnableNoText && !has_text((const uint8_t *)&row, false, 192)) return;
    marker m = {.id = id,
                .group = row.isAreaIcon ? AREA : ITEM,
                .icon = row.iconId,
                .other = other,
                .angle = row.angle * RAD,
                .cleared = api->flag(row.clearedEventFlagId)};
    if (distant && row.distViewIconId)
        m.icon = row.distViewIconId;
    else if (api->layout()->alternateIcons && bytes >= sizeof row && row.altIconId && has_text(p, true, 192))
        m.icon = row.altIconId;
    if (distant && row.isOverrideDistViewMarkPos)
        append(c, m, raw_map(row.areaNo_forDistViewMark, row.gridXNo_forDistViewMark, row.gridZNo_forDistViewMark),
               row.posX_forDistViewMark, row.posZ_forDistViewMark);
    else
        append(c, m, raw_map(row.areaNo, row.gridXNo, row.gridZNo), row.posX, row.posZ);
}
static void *volatile runtime_api;
void load_map_resources(void *user) {
    (void)user;
    static uint64_t retry;
    const ERGameLayout *l = api->layout();
    if (l->size < sizeof *l || !l->mapMask) {
        static bool reported;
        if (!reported) diagnostic("Native map bindings unavailable\n");
        reported = true;
        return;
    }
    if (!api->visible()) return;
    update_resources();
    if (cfg.others && !InterlockedCompareExchangePointer(&runtime_api, NULL, NULL) && GetTickCount64() >= retry) {
        retry = GetTickCount64() + 1000;
        HMODULE module;
        if (!GetModuleHandleExW(0, L"MapForGoblins.dll", &module)) return;
        MfgGetMapAPIFn get = (MfgGetMapAPIFn)GetProcAddress(module, "MfgGetMapAPI");
        const MfgMapAPI *b = get ? get(MFG_MAP_ABI) : NULL;
        if (!b || b->size < sizeof *b || b->abi_version != MFG_MAP_ABI || b->point_size != sizeof(MfgMapPoint) ||
            b->icon_size != sizeof(MfgMapIcon) || !b->view_points || !b->get_icon || !b->icon_count ||
            b->icon_count > MFG_MAP_MAX_ICONS) {
            FreeLibrary(module);
            return;
        }
        update_runtime(b);
        InterlockedExchangePointer(&runtime_api, (void *)b);
    }
}
static void goblins(collection *c) {
    const MfgMapAPI *bridge = InterlockedCompareExchangePointer(&runtime_api, NULL, NULL);
    const MfgMapPoint *points = NULL;
    uint32_t count;
    if (!bridge || bridge->view_points(c->s->map, &points, &count) != MFG_MAP_OK || count > MFG_MAP_MAX_POINTS || !points)
        return;
    for (unsigned i = 0; i < count; i++) {
        const MfgMapPoint *p = points + i;
        append(c, (marker){.id = p->id, .icon = p->icon_id, .group = ITEM, .other = true, .runtime = true}, p->raw_map_id, p->x,
               p->z);
    }
}
static int reverse_id(const void *a, const void *b) {
    uint64_t x = ((const marker *)a)->id, y = ((const marker *)b)->id;
    return (y > x) - (y < x);
}
static void collect(snapshot *s) {
    uintptr_t view = s->state.viewModel;
    uint64_t count;
    if (!READ(view + 0x280, count) || count > 8 || !count) return;
    const ERGameLayout *l = api->layout();
    collection c = {.s = s};
    for (unsigned i = 0; i < count; i++) {
        uintptr_t a = view + 0xf8 + 48 * i;
        converter *v = c.converters + c.n;
        if (!READ(a + 8, v->origin) || !READ(a + 12, v->params) ||
            (v->origin[3] != 60 && (v->origin[3] != 61 || !(l->mapMask & 4))))
            continue;
        uintptr_t map = ptr(a + 40);
        v->head = map ? ptr(map + 16) : 0;
        c.n++;
    }
    uintptr_t start = ptr(view + 0x2e8), end = ptr(view + 0x2f0);
    if (l->graceStride >= 0x23c && l->graceStride <= 4096 && l->graceNormalOffset < l->graceStride && start && end > start) {
        size_t bytes = end - start;
        if (bytes < (size_t)2000 * l->graceStride && !(bytes % l->graceStride)) {
            c.graces = malloc(bytes);
            if (c.graces && copy_at(start, c.graces, bytes)) c.bytes = bytes;
        }
    }
    bool ok = api->rows(141, common, &c) && api->rows(43, grace, &c);
    free(c.graces);
    size_t first = s->count;
    if (!ok || !api->rows(87, point, &c)) {
        // A failed read may already have delivered some rows. Keep the terrain,
        // discard this batch and retry on the next marker refresh.
        free(s->items);
        s->items = NULL;
        s->count = 0;
        s->home = false;
        return;
    }
    if (s->count > first + 1) qsort(s->items + first, s->count - first, sizeof(marker), reverse_id);
    if (cfg.others && !s->home) goblins(&c);
}
static bool same(const ERMapState *a, const ERMapState *b) {
    return a->generation == b->generation && a->mapId == b->mapId && a->underground == b->underground &&
           a->rawMapId == b->rawMapId;
}
void update_map(void *user, float seconds) {
    (void)user;
    (void)seconds;
    static uint64_t refresh;
    snapshot s = {0};
    const ERGameLayout *l = api->layout();
    if (l->size >= sizeof *l && api->visible() && api->map_state(&s.state, &s.camera)) {
        s.map = s.state.mapId == 10 ? 2 : s.state.mapId == 0 ? !!s.state.underground : -1;
        if (s.map >= 0 && !(l->mapMask & (1u << s.map))) s.map = -1;
        if (s.map >= 0) {
            if (s.state.generation != current.state.generation) memset(cache, 0, sizeof cache);
            if (GetTickCount64() >= refresh || !current.valid || !same(&current.state, &s.state)) {
                collect(&s);
                refresh = GetTickCount64() + 200;
            } else {
                s.items = current.items;
                s.count = current.count;
                s.home = current.home;
                s.home_icon = current.home_icon;
            }
            if (cfg.beacon) saved(&s, false);
            if (cfg.others) saved(&s, true);
        }
        s.valid = true;
    }
    // Never publish a live view pointer to the render thread. The generation
    // changes when the view or player changes.
    s.state.viewModel = 0;
    AcquireSRWLockExclusive(&snapshot_lock);
    marker *old = current.items != drawing && current.items != s.items ? current.items : NULL;
    current = s;
    ReleaseSRWLockExclusive(&snapshot_lock);
    free(old);
}
