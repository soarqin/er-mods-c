// Signature contracts ported from EROverlay (MIT, Soar Qin).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <process/image.h>
#include <process/scanner.h>
#include "scan.h"
#include "scene.inc"
#include "rules.inc"

// Single startup pass. Disk checks use a mapped image and its preferred base.
static uint8_t *pe;
static size_t length;
static uintptr_t image_base;
static image_section_t text_section, data_section, constants;
static uint32_t rva(const void *p) {
    return p ? (uint32_t)((const uint8_t *)p - pe) : 0;
}
static bool pe_read(uint32_t a, void *p, size_t n) {
    if (a > length || n > length - a) return false;
    memcpy(p, pe + a, n);
    return true;
}
#define PE_READ(a, v) pe_read(a, &(v), sizeof(v))
static uint32_t value(uint32_t a, int off, bool small) {
    uint32_t v = 0;
    if (a) pe_read(a + off, &v, small ? 1 : 4);
    return v;
}
static uint32_t unique(const char *pat) {
    return rva(image_scan_unique(text_section, pat));
}
static bool matches(uint32_t a, const char *p) {
    size_t n = (strlen(p) + 1) / 3;
    return a && a < length && n <= length - a && sig_scan(pe + a, n, p) == pe + a;
}
static uint32_t relative(uint32_t a, int off, int size) {
    return a && a + size <= length ? rva(image_rel32(pe + a + off, text_section, 1)) : 0;
}
static uint32_t global_at(uint32_t a) {
    return a && a + 7 <= length ? rva(image_rel32(pe + a + 3, data_section, 1)) : 0;
}
static uint32_t vtable(const char *name) {
    uint32_t desc = 0, table = 0;
    for (size_t i = 16; i + strlen(name) < data_section.size; i++) {
        uint8_t *p = data_section.base + i;
        if (*p == '.' && !memcmp(p, name, strlen(name) + 1)) {
            if (desc) return 0;
            desc = rva(p) - 16;
        }
    }
    if (!desc) return 0;
    for (size_t i = 0; i + 24 <= constants.size; i += 4) {
        uint32_t *col = (uint32_t *)(constants.base + i);
        if (col[0] != 1 || col[1] || col[3] != desc || col[5] != rva(col)) continue;
        for (size_t k = 0; k + 16 <= constants.size; k += 8) {
            uintptr_t *p = (uintptr_t *)(constants.base + k);
            if (*p == image_base + rva(col)) {
                if (table) return 0;
                table = rva(p) + 8;
            }
        }
    }
    return table;
}
#include "scene_scan.inc"

typedef struct {
    uint32_t start, end, root, unwind;
} range_t;
static range_t *ranges;
static size_t nr;
static uint32_t functions[Count];
static range_t *lookup(uint32_t a) {
    size_t lo = 0, hi = nr;
    while (lo < hi) {
        size_t mid = (lo + hi) / 2;
        if (ranges[mid].start > a)
            hi = mid;
        else if (ranges[mid].end <= a)
            lo = mid + 1;
        else
            return ranges + mid;
    }
    return NULL;
}
static uint32_t root(uint32_t a) {
    range_t *p = lookup(a);
    return p ? p->root : 0;
}
static bool load_ranges(void) {
    image_section_t pd = get_image_section(pe, length, ".pdata");
    nr = 0;
    ranges = calloc(pd.size / 12, sizeof(*ranges));
    if (!ranges) return false;
    for (size_t i = 0; i + 12 <= pd.size; i += 12) {
        RUNTIME_FUNCTION fn;
        memcpy(&fn, pd.base + i, 12);
        if (fn.BeginAddress >= fn.EndAddress || fn.BeginAddress < rva(text_section.base) ||
            fn.EndAddress > rva(text_section.base) + text_section.size)
            continue;
        if (nr && ranges[nr - 1].end > fn.BeginAddress) return false;
        ranges[nr++] = (range_t){fn.BeginAddress, fn.EndAddress, 0, fn.UnwindData};
    }
    for (size_t i = 0; i < nr; i++) {
        range_t *p = &ranges[i];
        for (int j = 0; p && j < 16; j++) {
            uint8_t h[4];
            if (!PE_READ(p->unwind, h)) break;
            if (!(h[0] & 32)) {
                ranges[i].root = p->start;
                break;
            }
            uint32_t next = 0;
            if (!PE_READ(p->unwind + 4 + ((h[2] + 1) & ~1) * 2, next)) break;
            if (next == p->start) {
                ranges[i].root = next;
                break;
            }
            p = lookup(next);
        }
    }
    return nr > 0;
}
static uint32_t scan_next(uint32_t start, uint32_t end, const char *pat) {
    return start >= end || end > length ? 0 : rva(sig_scan(pe + start, end - start, pat));
}
#define EACH(h, p)                                                                                                             \
    for (uint32_t h = scan_next(rva(text_section.base), rva(text_section.base) + (uint32_t)text_section.size, p); h;           \
         h = scan_next(h + 1, rva(text_section.base) + (uint32_t)text_section.size, p))
static uint32_t local_hit(uint32_t entry, const char *p, bool single) {
    uint32_t hit = 0;
    if (!entry) return 0;
    for (size_t i = 0; i < nr; i++)
        if (ranges[i].root == entry) {
            uint32_t a = scan_next(ranges[i].start, ranges[i].end, p);
            if (!a) continue;
            if (!single) return a;
            if (hit || scan_next(a + 1, ranges[i].end, p)) return 0;
            hit = a;
        }
    return hit;
}
#define HIT(role, p) local_hit(functions[role], p, true)
#define HAS(role, p) local_hit(functions[role], p, false)
#define COMMON "48 8B 0D ?? ?? ?? ?? 48 85 C9 0F 84 ?? ?? ?? ?? 45 33 C0 BA 8D 00 00 00 E8 ?? ?? ?? ??"
#define PIECE "48 8B 0D ?? ?? ?? ?? 45 33 C0 41 8D 50 58 E8 ?? ?? ?? ??"
static const char *find_functions(void) {
    memset(functions, 0, sizeof functions);
    for (size_t i = 0; i < _countof(RULES); i++) {
        const struct Rule *rule = &RULES[i];
        int role = rule->role;
        EACH(hit, rule->anchors[0].pattern) {
            uint32_t entry = root(hit);
            if (role == EventStorage) {
                entry = hit;
                if (!matches(entry + rule->anchors[1].offset, rule->anchors[1].pattern)) continue;
            } else {
                bool paired = false;
                EACH(second, rule->anchors[1].pattern) {
                    if (root(second) == entry) {
                        paired = true;
                        break;
                    }
                }
                if (!entry || !paired) continue;
            }
            if (rule->body && !matches(entry, rule->body)) continue;
            if (role == CommonParam && !local_hit(entry, COMMON, false)) continue;
            if (role == PieceParam && !local_hit(entry, PIECE, false)) continue;
            if (functions[role] && functions[role] != entry) return "ambiguous";
            functions[role] = entry;
        }
    }
    for (int i = 0; i < Count; i++)
        if (!functions[i]) return ROLE_NAMES[i];
    return NULL;
}
static bool calls(int from, int to) {
    for (size_t i = 0; i < _countof(RULES); i++) {
        const struct Rule *rule = &RULES[i];
        if (rule->role != from || !rule->body || !matches(functions[from], rule->body)) continue;
        for (unsigned j = 0; j < rule->callCount; j++)
            if (relative(functions[from] + rule->calls[j], 1, 5) == functions[to]) return true;
    }
    return false;
}
static bool uses_table(uint32_t fn, uint32_t vt) {
    if (!fn || !vt) return false;
    for (size_t i = 0; i < nr; i++)
        if (ranges[i].root == fn)
            for (uint32_t p = ranges[i].start; p + 7 <= ranges[i].end; p++)
                if ((pe[p] == 0x48 || pe[p] == 0x4c) && pe[p + 1] == 0x8d && (pe[p + 2] & 0xc7) == 5 &&
                    rva(image_rel32(pe + p + 3, constants, 8)) == vt)
                    return true;
    return false;
}

static const char *scan_game(GameBindings *g) {
    const char *failure = find_functions();
    if (failure) return failure;
    if (!calls(Submit, Allocate) || !calls(Allocate, PendingInsert) || !calls(Allocate, Retire) || !calls(Flush, Enqueue) ||
        !calls(Complete, Cleanup) || !calls(Convert, LegacyLookup))
        return "call graph";
    g->submit = functions[Submit];
    g->flush = functions[Flush];
    g->enqueue = functions[Enqueue];
    g->cancel = functions[Cancel];
    g->menu = global_at(unique("48 8B 0D ?? ?? ?? ?? 48 8B 49 08 E8 ?? ?? ?? ?? 48 8B D0 48 8B CE E8"));
    g->gameData = global_at(unique("48 8B 05 ?? ?? ?? ?? 48 85 C0 74 05 48 8B 40 58 C3 C3"));
    g->eventFlags = global_at(unique("48 8B 3D ?? ?? ?? ?? 48 85 FF ?? ?? 32 C0 E9"));
    g->field = global_at(
        unique("48 8B 0D ?? ?? ?? ?? 48 ?? ?? ?? 44 0F B6 61 ?? E8 ?? ?? ?? ?? 48 63 87 ?? ?? ?? ?? 48 ?? ?? ?? 48 85 C0"));
    g->manager = global_at(HIT(Cancel, "48 8B 15 ?? ?? ?? ?? 48 85 D2 74 ?? 48 8B 82 40 01 00 00"));
    g->retirePoolOwner = global_at(HIT(Complete, "48 8B 05 ?? ?? ?? ?? 0F B7 D1 4C 8B 00 49 8B 40 50 48 C1 E9 10"));
    uint32_t release =
        HIT(Cleanup, "48 8B 1D ?? ?? ?? ?? 48 8B D7 48 8B CB E8 ?? ?? ?? ?? 48 8B 57 28 48 8B 0B E8 ?? ?? ?? ??");
    g->allocator = global_at(HIT(AllocatorAnchor, "4C 8B 05 ?? ?? ?? ?? 4C 89 45 B7 41 8D 54 24 08 B9 B0 00 00 00"));
    if (!g->menu || !g->gameData || !g->eventFlags || !g->field || !g->manager || !g->allocator || !g->retirePoolOwner ||
        global_at(release) != g->retirePoolOwner || relative(release + 25, 1, 5) != functions[Retire] ||
        g->allocator != global_at(HIT(AllocatorAnchor, "48 8B 0D ?? ?? ?? ?? 48 89 4D 97 4C 89 6D 8F")))
        return "globals";
    uint32_t common = HIT(CommonParam, COMMON), piece = HIT(PieceParam, PIECE);
    g->repository = global_at(common);
    uint32_t getter = relative(common + 24, 1, 5);
    if (!g->repository || g->repository != global_at(piece) || getter != relative(piece + 14, 1, 5) ||
        !matches(getter, "81 FA ?? ?? ?? ?? 7D 24 48 63 D2 48 8D 04 D2 44 3B 84 C1 80 00 00 00 73 13 41 8B C0 48 8D 14 D2 48 "
                         "03 D0 48 8B 84 D1 88 00 00 00 C3 33 C0 C3"))
        return "repository";
    ERGameLayout *l = &g->layout;
    l->size = sizeof *l;
    l->repositoryGroups = value(getter, 2, false);
    if (l->repositoryGroups <= 141 || l->repositoryGroups > 4096 ||
        !uses_table(functions[ViewCtor], vtable(".?AVWorldMapViewModel@CS@@")) ||
        !uses_table(functions[GraceCtor], vtable(".?AVWorldMapWarpPinData@CS@@")))
        return "map RTTI";
    uint32_t creator = 0;
    EACH(a, "48 83 BB ?? ?? ?? ?? 00 75 ?? 4C 8B 05 ?? ?? ?? ?? 4C 89 44 24 40 BA 08 00 00 00 B9 ?? ?? ?? ?? E8 ?? ?? ?? ?? 48 "
            "89 44 24 48 48 85 C0 74 ?? 48 8B 93 ?? ?? ?? ?? 48 8B C8 E8 ?? ?? ?? ?? 90 48 89 83 ?? ?? ?? ??") {
        if (relative(a + 57, 1, 5) != functions[ViewCtor]) continue;
        if (creator || value(a, 3, false) != value(a, 66, false) || value(a, 28, false) < 0x3c8) return "creation";
        creator = root(a);
        l->ownerViewOffset = value(a, 3, false);
    }
    if (!creator || !l->ownerViewOffset || l->ownerViewOffset > 4096) return "view";
    const char *const owner_patterns[] = {"48 8B 4B ?? 48 85 C9 74 05 E8 ?? ?? ?? ?? 48 8B 4B 08 E8 ?? ?? ?? ??",
                                          "48 8B 8B ?? ?? ?? ?? 48 85 C9 74 05 E8 ?? ?? ?? ?? 48 8B 4B 08 E8 ?? ?? ?? ??"};
    for (int i = 0; i < 2; i++)
        EACH(p, owner_patterns[i]) {
            if (relative(p + (i ? 12 : 9), 1, 5) != creator) continue;
            uint32_t off = value(p, 3, !i);
            if (l->menuOwnerOffset && off != l->menuOwnerOffset) return "owner";
            l->menuOwnerOffset = off;
        }
    uint32_t menu_vt = vtable(".?AVCSMenuManImp@CS@@");
    EACH(p, "40 88 BB ?? ?? ?? ?? 48 8D 8B ?? ?? ?? ?? E8 ?? ?? ?? ?? 90 48 89 BB ?? ?? ?? ??") {
        if (!uses_table(root(p), menu_vt)) continue;
        if (l->menuInfoOffset) return "menu";
        l->menuInfoOffset = value(p, 10, false);
        uint32_t ctor = relative(p + 14, 1, 5);
        uint32_t a = scan_next(ctor, ctor + 49, "66 89 41 ??");
        uint32_t b = scan_next(ctor, ctor + 49, "66 89 81 ?? ?? ?? ??");
        if (!ctor || (!a && !b)) return "screen";
        l->screenStateOffset = l->menuInfoOffset + value(a ? a : b, 3, a != 0);
    }
    if (!l->menuOwnerOffset || !l->menuInfoOffset || l->screenStateOffset > 4096) return "loading";
    uint32_t stride = HAS(ViewCtor, "48 69 D7 ?? ?? ?? ?? 48 03 53 08");
    if (!stride) stride = HAS(ViewCtor, "48 69 D6 ?? ?? ?? ?? 48 03 57 08");
    l->graceStride = value(stride, 3, false);
    uint32_t normal = HAS(GraceCtor, "C6 86 ?? ?? ?? ?? 00 C7 86 ?? ?? ?? ?? FF FF FF FF C6 86 ?? ?? ?? ?? 01");
    l->graceNormalOffset =
        normal ? value(normal, 19, false)
               : value(HAS(GraceCtor, "41 C6 86 ?? ?? ?? ?? 00 41 C7 86 ?? ?? ?? ?? FF FF FF FF 41 C6 86 ?? ?? ?? ?? 01"), 22,
                       false);
    if (l->graceStride < 0x2d0 || l->graceStride > 4096 || l->graceNormalOffset + 8 != l->graceStride) return "grace";
    l->alternateIcons = !!HAS(GraceCtor, "89 86 C8 02 00 00");
    l->mapMask = HAS(ViewCtor, "BA 3D 00 00 00 44 8D 4A 03 44 8D 42 DF") ? 7 : 3;
    uint32_t reveal = HIT(ViewCtor, "0F B6 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 07");
    if (!reveal) reveal = HIT(ViewCtor, "0F B6 0D ?? ?? ?? ?? E8 ?? ?? ?? ?? 89 03");
    g->reveal = global_at(reveal);
    if (l->alternateIcons != !!HAS(GraceCtor, "89 86 08 03 00 00") || !HAS(ViewCtor, "BA 3C 00 00 00 44 8D 4A 04 44 8D 42 E0"))
        return "map layout";
    uint32_t inc = HAS(ViewCtor, "48 81 43 10 ?? ?? ?? ??");
    if (!inc) inc = HAS(ViewCtor, "48 81 47 10 ?? ?? ?? ??");
    if (l->graceStride != value(inc, 4, false)) return "grace stride";
    if (!g->reveal || relative(reveal + 7, 1, 5) != functions[PieceMasks]) return "map pieces";
#include "fields.inc"
    uint32_t limit = HAS(MarkerPlace, "FF C0 39 05 ?? ?? ?? ??");
    uint32_t *maximum = image_rel32(pe + limit + 4, data_section, 4);
    if (!maximum || *maximum != 5) return "beacon capacity";
    uint32_t factory = relative(HIT(Allocate, "49 8B CF E8 ?? ?? ?? ?? 48 85 C0 75 12") + 3, 1, 5);
    if (!factory || relative(factory + 0x59, 1, 5) != functions[RequestInit] ||
        !matches(
            factory,
            "40 57 48 83 EC 30 48 C7 44 24 20 FE FF FF FF 48 89 5C 24 40 48 89 74 24 58 48 8B F1 48 8B 3D ?? ?? ?? ?? 48 89 7C "
            "24 48 4C 8B C7 BA 08 00 00 00 B9 10 01 00 00 E8 ?? ?? ?? ?? 48 89 44 24 50 48 85 C0 74 0D 48 8B C8 E8 ?? ?? ?? ?? "
            "48 8B D8 EB 02 33 DB 48 8B D6 48 8B CB E8 ?? ?? ?? ?? 84 C0 75 22 48 85 DB 74 19 4C 8B 03 33 D2 48 8B CB 41 FF 50 "
            "30 4C 8B 07 48 8B D3 48 8B CF 41 FF 50 68 33 C0 EB 03 48 8B C3 48 8B 5C 24 40 48 8B 74 24 58 48 83 C4 30 5F C3"))
        return "request factory";
    return NULL;
}
const char *overlay_scan(uint8_t *image, size_t size, uintptr_t base, Addresses *scene, GameBindings *game) {
    pe = image;
    length = size;
    image_base = base;
    *scene = (Addresses){0};
    *game = (GameBindings){0};
    text_section = get_image_section(pe, size, ".text");
    data_section = get_image_section(pe, size, ".data");
    constants = get_image_section(pe, size, ".rdata");
    if (!text_section.size || !data_section.size || !constants.size || size > INT32_MAX) return "PE";
    const char *error = scan_scene(scene);
    if (error) return error;
    error = load_ranges() ? scan_game(game) : "unwind";
    free(ranges);
    ranges = NULL;
    return error;
}
