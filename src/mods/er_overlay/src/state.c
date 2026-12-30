#include "internal.h"
#include <string.h>
typedef struct {
    uintptr_t menu, owner, view, gameData, player;
} MapContext;
struct Location {
    int32_t map;
    float x, y;
    // RVA 0x887F37 writes only one byte. Padding is not initialized by that
    // write and must not participate in the underground/death-map predicate.
    uint8_t underground;
    uint8_t padding[3];
    float angle;
};
_Static_assert(sizeof(struct Location) == 20 && offsetof(struct Location, underground) == 12 &&
                   offsetof(struct Location, angle) == 16,
               "Location");
struct Death {
    float x, y;
    int32_t map;
};

static bool type_matches(uintptr_t menu, const char *type, bool *matches, bool primary) {
    size_t n = strlen(type) + 1;
    char name[64];
    uintptr_t vt = ptr(menu), loc = vt >= 8 ? ptr(vt - 8) : 0;
    uint32_t col[6];
    if (n > sizeof name || !READ(loc, col) || col[0] != 1 || (primary && col[1]) || !col[5] || !col[3] || loc < col[5] ||
        !copy_at(loc - col[5] + col[3] + 16, name, n) || memcmp(name, ".?A", 3) || (name[3] != 'V' && name[3] != 'U'))
        return false;
    *matches = !memcmp(name, type, n);
    return true;
}
static bool readMapContext(uintptr_t menuGlobal, uintptr_t gameDataGlobal, ERGameLayout layout, MapContext *context) {
    *context = (MapContext){0};
    uint16_t screen = 1;
    bool menuRead = READ(menuGlobal, context->menu) && context->menu &&
                    READ(context->menu + layout.menuOwnerOffset, context->owner) && context->owner &&
                    READ(context->owner + layout.ownerViewOffset, context->view);
    bool playerRead =
        READ(gameDataGlobal, context->gameData) && context->gameData && READ(context->gameData + 0x58, context->player);
    if (!context->menu || !READ(context->menu + layout.screenStateOffset, screen) || screen) context->player = 0;
    return menuRead && playerRead && context->view && context->player;
}
static bool mapContextUnchanged(const MapContext *context, ERGameLayout layout) {
    uintptr_t owner = 0, view = 0, player = 0;
    uint16_t screen = 1;
    return context->menu && context->owner && context->gameData && READ(context->menu + layout.menuOwnerOffset, owner) &&
           owner == context->owner && READ(owner + layout.ownerViewOffset, view) && view == context->view &&
           READ(context->gameData + 0x58, player) && player == context->player &&
           READ(context->menu + layout.screenStateOffset, screen) && !screen;
}

static bool readWorldMapView(uintptr_t view, ERMapState *state) {
    state->deathValid = false;
    struct Location location;
    struct Death death;
    uint32_t raw = 0;
    uint8_t valid = 0;
    if (!view || !READ(view + 0x24, location) || !READ(view + 0x14, raw) || !READ(view + 0xA9, valid) ||
        !READ(view + 0xAC, death) || !isfinite(location.x) || !isfinite(location.y) || !isfinite(location.angle))
        return false;
    state->rawMapId = raw;
    state->mapId = location.map;
    state->x = location.x;
    state->y = location.y;
    state->underground = location.underground != 0;
    state->oriDeg = location.angle;
    state->deathValid = valid && isfinite(death.x) && isfinite(death.y);
    state->deathX = death.x;
    state->deathY = death.y;
    state->deathMapId = death.map;
    state->viewModel = view;
    return true;
}

bool visible(void) {
    if (!game.menu) return false;
    uintptr_t menuGlobal = base + game.menu, gameDataGlobal = base + game.gameData;
    ERGameLayout layout = game.layout;
    uintptr_t menu = 0, gameData = 0, player = 0, owner = 0, view = 0;
    if (!READ(menuGlobal, menu)) return false;
    if (!menu) return false; // Menu system has not finished booting.
    bool matches = false;
    if (!type_matches(menu, ".?AVCSMenuManImp@CS@@", &matches, true) || !matches ||
        !type_matches(menu + layout.menuInfoOffset, ".?AVLoadingScreenData@CS@@", &matches, true) || !matches)
        return false;
    uint16_t loading = 0;
    uint8_t loadingMenu = 0, nowLoading = 0, worldMap = 0;
    // Menu-control bytes follow the menu owner by 0x10. Native constructors
    // identify LoadingScreen=6, NowLoading=21 and WorldMapDialog=61.
    uintptr_t controls = menu + layout.menuOwnerOffset + 0x10;
    if (!READ(menu + layout.screenStateOffset, loading) || !READ(controls + 6, loadingMenu) ||
        !READ(controls + 21, nowLoading) || !READ(controls + 61, worldMap))
        return false;
    if (!READ(gameDataGlobal, gameData) || (gameData && !READ(gameData + 0x58, player))) return false;
    // Early boot may have no character data. Hide resource status then;
    // explicit LogoMenu is checked below even when data is already allocated.
    ERDisplayState next = {loading != 0 || ((loadingMenu | nowLoading) & 1) != 0 || !gameData || !player, (worldMap & 1) != 0};
    if (!next.loadingOrLogo) {
        // Loading flags begin at zero and character data can exist before the
        // startup black/logo screens finish. Do not infer "visible" until the
        // UI owner and its view have been published. This does not require map
        // coordinates, a minimap snapshot, or overlay resources to be ready.
        if (!READ(menu + layout.menuOwnerOffset, owner) || !owner || !READ(owner + layout.ownerViewOffset, view) || !view)
            return false;
        // CSMenuMan's inline root stack ends immediately before menuOwner.
        // Its update dispatches directly to LogoMenu while logos are active.
        // Check this separately: allocating character data does not end logo.
        const uint32_t ROOTS = 0x30;
        size_t end = layout.menuOwnerOffset - sizeof(uintptr_t);
        uint64_t count = 0;
        if (end < ROOTS || end > ROOTS + 16 * sizeof(uintptr_t) || !READ(menu + end, count) ||
            count > (end - ROOTS) / sizeof(uintptr_t))
            return false;
        for (uint64_t i = 0; i < count; ++i) {
            uintptr_t root = 0;
            if (!READ(menu + ROOTS + i * sizeof(uintptr_t), root)) return false;
            if (!root || !type_matches(root, ".?AVLogoMenu@@", &matches, false)) return false;
            next.loadingOrLogo |= matches;
        }
    }
    // Publishing/replacing the UI can race these independent reads. Keep the
    // default hidden state instead of exposing a mixture of two generations.
    uintptr_t current = 0;
    if (!READ(menuGlobal, current) || current != menu || !READ(gameDataGlobal, current) || current != gameData ||
        (gameData && (!READ(gameData + 0x58, current) || current != player)) ||
        (owner && (!READ(menu + layout.menuOwnerOffset, current) || current != owner ||
                   !READ(owner + layout.ownerViewOffset, current) || current != view)))
        return false;
    return !next.loadingOrLogo && !next.fullScreenMap;
}
static bool categoryStorage(uintptr_t manager, uint32_t category, uintptr_t *result) {
    *result = 0;
    uintptr_t sentinel = 0, node = 0;
    if (!READ(manager + 0x38, sentinel) || !sentinel || !READ(sentinel + 8, node)) return false;
    uintptr_t candidate = sentinel;
    bool terminal = false;
    for (unsigned depth = 0; depth < 64; ++depth) {
        uint8_t nil = 0;
        uint32_t key;
        if (!node || !READ(node + 0x19, nil)) return false;
        if (nil) {
            terminal = true;
            break;
        }
        if (!READ(node + 0x20, key)) return false;
        if (key >= category) {
            candidate = node;
            if (!READ(node, node)) return false;
        } else if (!READ(node + 0x10, node))
            return false;
    }
    if (!terminal) return false;
    if (candidate == sentinel) return true;
    uint32_t key = 0, type = 0;
    if (!READ(candidate + 0x20, key)) return false;
    if (key != category) return true;
    if (!READ(candidate + 0x28, type)) return false;
    // RVA 0x5FA250: type 1 is an index into the packed allocation; type 2
    // is a direct pointer. Other types have no readable flag storage.
    if (type == 1) {
        uint32_t stride = 0, index = 0;
        uintptr_t flags = 0;
        if (!READ(manager + 0x20, stride) || !stride || !READ(candidate + 0x30, index) || !READ(manager + 0x28, flags) ||
            !flags)
            return false;
        uint64_t offset = (uint64_t)stride * index;
        if (offset > UINT32_MAX || offset > UINTPTR_MAX - flags) return false;
        *result = flags + offset;
    } else if (type == 2) {
        if (!READ(candidate + 0x30, *result)) return false;
    } else
        return true;
    return *result != 0;
}

static bool readStorageBit(uintptr_t address, uint32_t remainder, bool *value) {
    if ((remainder >> 3) > UINTPTR_MAX - address) return false;
    uint8_t bits = 0;
    if (!READ(address + (remainder >> 3), bits)) return false;
    *value = (bits & (1u << (7 - (remainder & 7)))) != 0;
    return true;
}
static uintptr_t table(unsigned group) {
    if (group >= game.layout.repositoryGroups) return 0;
    uintptr_t repo = ptr(base + game.repository);
    return ptr(ptr(ptr(repo + 0x88 + group * 72) + 0x80) + 0x80);
}
static int by_offset(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}
static uint32_t u32(const void *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
bool rows(uint32_t group, er_row_fn callback, void *user) {
    uintptr_t t = table(group);
    uint8_t hdr[48];
    uint16_t n;
    if (!callback || t < 16 || !READ(t, hdr) || hdr[44]) return false;
    memcpy(&n, hdr + 10, 2);
    unsigned fmt = hdr[45] & 127;
    if (!n || n > 20000 || fmt < 2 || fmt > 5) return false;
    bool wide = fmt >= 4 && (hdr[46] & 2) && (fmt == 4 || (hdr[45] & 128));
    unsigned start = fmt == 2 ? 48 : 64, stride = wide ? 24 : 12, end = start + n * stride;
    uint32_t size = 0;
    if (!READ(t - 16, size) || size < end || size > (64u << 20)) size = end;
    uint8_t *p = malloc(size);
    uint32_t *bounds = malloc((2 * n + 2) * 4);
    bool ok = false;
    if (!p || !bounds || !copy_at(t, p, size)) goto done;
    unsigned k = 0;
    if (size > end) bounds[k++] = size;
    if (u32(hdr) >= end && u32(hdr) <= (64u << 20)) bounds[k++] = u32(hdr);
    for (unsigned i = 0; i < n; i++) {
        uint8_t *e = p + start + i * stride;
        for (unsigned j = 1; j <= 2; j++) {
            uint32_t off = u32(e + j * stride / 3);
            if (wide && u32(e + j * 8 + 4)) goto done;
            if (!off && j == 2) continue;
            if (off < end || off > (64u << 20)) goto done;
            bounds[k++] = off;
        }
    }
    qsort(bounds, k, 4, by_offset);
    for (unsigned i = 0; i < n; i++) {
        uint8_t *e = p + start + i * stride;
        unsigned off = u32(e + stride / 3), lo = 0, hi = k;
        while (lo < hi) {
            unsigned mid = (lo + hi) / 2;
            if (bounds[mid] <= off)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo >= k) continue;
        unsigned bytes = bounds[lo] - off;
        if (bounds[lo] <= size)
            callback(user, u32(e), p + off, bytes);
        else if (size == end && bytes <= 65536) {
            uint8_t *tmp = malloc(bytes);
            if (tmp && copy_at(t + off, tmp, bytes)) callback(user, u32(e), tmp, bytes);
            free(tmp);
        }
    }
    ok = true;
done:
    free(p);
    free(bounds);
    return ok;
}

typedef struct {
    uint32_t id;
    uintptr_t address;
    bool valid;
} category;
static category cache[1024];
static uintptr_t flags;
static uint32_t divisor;
static uint64_t flags_refresh;
static bool reset_flags(uintptr_t manager) {
    flags = manager;
    divisor = 0;
    flags_refresh = 0;
    memset(cache, 0, sizeof cache);
    if (!manager || !READ(manager + 0x1c, divisor) || !divisor) return false;
    flags_refresh = GetTickCount64() + 200;
    return true;
}
static bool event(uint32_t id, bool *v) {
    *v = false;
    if (!id || id == UINT32_MAX) return true;
    if (!flags || !divisor) return false;
    uint32_t key = id / divisor;
    category *slot = &cache[key % _countof(cache)];
    if (!slot->valid || slot->id != key) {
        *slot = (category){key};
        if (!categoryStorage(flags, key, &slot->address)) return false;
        slot->valid = true;
    }
    return !slot->address || readStorageBit(slot->address, id % divisor, v);
}
bool flag(uint32_t id) {
    if (!game.eventFlags) return false;
    if (GetTickCount64() >= flags_refresh && !reset_flags(ptr(base + game.eventFlags))) return false;
    bool v;
    return event(id, &v) && v;
}
typedef struct {
    uint32_t masks[3];
    bool bad;
} progress;
static void piece(void *ctx, uint32_t id, const uint8_t *row, size_t n) {
    progress *p = ctx;
    unsigned layer = id / 100, bit = id % 100;
    if (bit >= 32 || (layer > 1 && layer != 10)) return;
    bool v = false;
    if (n < 8 || !event(u32(row + 4), &v)) p->bad = true;
    if (v) p->masks[layer == 10 ? 2 : layer] |= 1u << bit;
}
bool map_state(ERMapState *s, float *angle) {
    static uint64_t epoch, refresh;
    static uintptr_t view, player, pieces, prior_manager;
    static uint8_t reveal;
    static progress p;
    MapContext ctx;
    if (!s || !game.menu) return false;
    *s = (ERMapState){0};
    bool ok = readMapContext(base + game.menu, base + game.gameData, game.layout, &ctx);
    uintptr_t manager = ptr(base + game.eventFlags), t = table(88);
    uint8_t r;
    if (ctx.view != view || ctx.player != player || manager != prior_manager || pieces != t) {
        view = ctx.view;
        player = ctx.player;
        prior_manager = manager;
        pieces = t;
        epoch++;
        refresh = 0;
        flags_refresh = 0;
    }
    if (!ok || !readWorldMapView(view, s) || !READ(base + game.reveal, r)) return false;
    uint64_t now = GetTickCount64();
    if (now >= refresh || r != reveal) {
        refresh = 0;
        if (!reset_flags(manager)) return false;
        p = (progress){0};
        if (r)
            memset(p.masks, 255, sizeof p.masks);
        else if (!rows(88, piece, &p) || p.bad)
            return false;
        refresh = now + 200;
        reveal = r;
    }
    s->generation = epoch;
    memcpy(s->activeMasks, p.masks, sizeof p.masks);
    if (angle) {
        uintptr_t cam = ptr(ptr(ptr(base + game.field) + 0x20) + 0x18);
        float yaw[3];
        *angle = cam && READ(cam + 0x10, yaw) && isfinite(yaw[0]) && isfinite(yaw[2]) ? atan2f(yaw[2], yaw[0]) : 0;
    }
    return mapContextUnchanged(&ctx, game.layout);
}
