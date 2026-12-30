#include "map.h"

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_ONLY_ZLIB
#define STBI_SUPPORT_ZLIB
#include "stb_image.h"

enum { GRID = 41, TILE_COUNT = 512 };
typedef struct {
    bool exists;
    uint32_t bits;
} mask_entry;
typedef struct {
    er_bytes bytes;
    er_texture *texture;
    unsigned w, h;
    uint64_t touched;
} image;
static catalog icons;
static image atlas[512];
static mask_entry masks[3][GRID][GRID];
static uint64_t *keys;
static size_t key_count;
static LONG icons_ready, tiles_ready;
static uint64_t tile_key(int map, int x, int y, uint32_t variant) {
    return ((uint64_t)(map * 10000 + x * 100 + y) << 32) | variant;
}
static int compare(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
static bool index_entry(void *ctx, const wchar_t *path, er_bytes ignored) {
    const wchar_t *name = path;
    for (const wchar_t *p = path; *p; p++)
        if (*p == '/' || *p == '\\') name = p + 1;
    unsigned map, x, y, v;
    if (swscanf(name, L"MENU_MapTile_M%2u_L0_%2u_%2u_%8x", &map, &x, &y, &v) == 4 && (map <= 1 || map == 10) && x < GRID &&
        y < GRID)
        keys[key_count++] = tile_key(map == 10 ? 2 : map, x, y, v);
    return true;
}
static bool mask_tag(void *ctx, const wchar_t *tag, er_bytes b) {
    if (!wcscmp(tag, L"MapTileMaskList")) return true;
    unsigned id, mask, exists;
    if (!number(b, "id", &id) || !number(b, "mask", &mask) || !number(b, "exists", &exists) || exists > 1) return false;
    if (id / 100 < GRID && id % 100 < GRID) masks[*(int *)ctx][id / 100][id % 100] = (mask_entry){exists != 0, mask};
    return true;
}
static bool mask_file(void *ctx, const wchar_t *name, er_bytes b) {
    const wchar_t *p = wcsstr(name, L"MENU_MapTile_M");
    unsigned id;
    if (!p || swscanf(p, L"MENU_MapTile_M%2u", &id) != 1 || (id > 1 && id != 10)) return true;
    int map = id == 10 ? 2 : id;
    return fields(b, mask_tag, &map);
}
static bool directory(er_bytes index, er_bytes mask) {
    if (!index.data || !mask.data || index.size < 64) return false;
    unsigned count = read_u32(index.data + 12);
    if (!count || count > 65536) return false;
    free(keys);
    keys = calloc(count, sizeof *keys);
    key_count = 0;
    memset(masks, 0, sizeof masks);
    if (!keys || !binder(index, index_entry, NULL) || !key_count || !binder(mask, mask_file, NULL)) return false;
    bool found = false;
    for (int layer = 0; layer < 3; ++layer)
        for (int x = 0; x < GRID; ++x)
            for (int y = 0; y < GRID; ++y)
                found |= masks[layer][x][y].exists;
    if (!found) return false;
    qsort(keys, key_count, sizeof *keys, compare);
    return true;
}
static er_file *files[5];
static er_bytes metadata[4];
static const wchar_t *paths[] = {L"menu:/02_120_worldmap.gfx", L"menu:/hi/01_common.sblytbnd.dcx", L"menu:/71_maptile.tpfbhd",
                                 L"menu:/71_maptile.mtmskbnd.dcx", L"menu:/hi/01_common.tpf.dcx"};
static void release_pair(int first) {
    for (int i = first; i < first + 2; i++) {
        api->release(files[i]);
        files[i] = NULL;
        metadata[i] = (er_bytes){0};
    }
}
void update_resources(void) {
    static uint64_t retry[5];
    static bool parsed;
    uint64_t now = GetTickCount64();
    for (int i = 0; i < 4; i++) {
        if ((i < 2 ? parsed : tiles_ready) || metadata[i].data || now < retry[i]) continue;
        if (!files[i]) files[i] = api->request(paths[i], i % 2, NULL, 0);
        er_bytes b;
        int status = api->poll(files[i], 0, &b);
        if (status > 0) metadata[i] = b;
        if (status < 0) {
            diagnostic("Read failed: %ls\n", paths[i]);
            api->release(files[i]);
            files[i] = NULL;
            retry[i] = now + 2000;
        }
    }
    if (metadata[0].data && metadata[1].data) {
        parsed = parse_icons(&icons, metadata[0], metadata[1]);
        release_pair(0);
        retry[0] = retry[1] = now + 5000;
        diagnostic("GFX layouts: %d, atlases: %u\n", parsed, icons.count);
    }
    if (metadata[2].data && metadata[3].data) {
        bool ok = directory(metadata[2], metadata[3]);
        release_pair(2);
        retry[2] = retry[3] = now + 5000;
        if (ok) InterlockedExchange(&tiles_ready, 1);
        diagnostic("Map directory: %d, variants: %zu\n", ok, key_count);
    }
    if (parsed && !icons_ready && now >= retry[4]) {
        if (!files[4]) files[4] = api->request(paths[4], true, (const wchar_t *const *)icons.names, icons.count);
        unsigned loaded = 0;
        for (unsigned i = 0; i < icons.count; i++) {
            er_bytes b;
            int status = api->poll(files[4], i, &b);
            if (!status) return;
            if (status < 0 || b.size < 128 || memcmp(b.data, "DDS ", 4)) continue;
            atlas[i] = (image){b, NULL, read_u32(b.data + 16), read_u32(b.data + 12)};
            loaded++;
        }
        if (loaded)
            InterlockedExchange(&icons_ready, 1);
        else {
            api->release(files[4]);
            files[4] = NULL;
            retry[4] = now + 2000;
        }
        diagnostic("Atlas images available: %u\n", loaded);
    }
}
typedef struct {
    uint32_t id;
    matrix m;
    unsigned w, h;
    uint8_t *pixels;
    er_texture *texture;
    uint64_t touched;
} runtime;
static runtime imported[MFG_MAP_MAX_ICONS];
static LONG imported_count;
void update_runtime(const MfgMapAPI *b) {
    unsigned used = 0;
    size_t budget = 64u << 20;
    for (unsigned i = 0; i < b->icon_count && used < MFG_MAP_MAX_ICONS; i++) {
        MfgMapIcon icon;
        if (b->get_icon(i, &icon) || !icon.lossless2 || !icon.matrix || icon.matrix_size > 64 || icon.lossless2_size < 9 ||
            icon.lossless2_size > 1048576)
            continue;
        const uint8_t *p = icon.lossless2;
        unsigned kind = p[2], w = u16(p + 3), h = u16(p + 5);
        matrix m;
        if ((kind != 3 && kind != 5) || !w || !h || w > 1024 || h > 1024 || 4 * w * h > budget ||
            !gfx_matrix((er_bytes){icon.matrix, icon.matrix_size}, &m))
            continue;
        unsigned palette = kind == 3 ? (p[7] + 1) * 4 : 0, offset = kind == 3 ? 8 : 7,
                 stride = kind == 3 ? (w + 3) & ~3u : w * 4;
        int size = palette + stride * h;
        uint8_t *raw = malloc(size), *dst = calloc(w * h, 4);
        if (!raw || !dst ||
            stbi_zlib_decode_buffer((char *)raw, size, (const char *)p + offset, icon.lossless2_size - offset) != size) {
            free(raw);
            free(dst);
            continue;
        }
        for (unsigned y = 0; y < h; y++)
            for (unsigned x = 0; x < w; x++) {
                unsigned off = palette ? raw[palette + stride * y + x] * 4 : y * stride + 4 * x;
                if (palette && off >= palette) continue;
                const uint8_t *src = raw + off;
                unsigned alpha = src[palette ? 3 : 0];
                uint8_t *pixel = dst + (y * w + x) * 4;
                pixel[3] = (uint8_t)alpha;
                for (unsigned j = 0; j < 3 && alpha; j++) {
                    unsigned v = (src[j + !palette] * 255 + alpha / 2) / alpha;
                    pixel[j] = (uint8_t)(v > 255 ? 255 : v);
                }
            }
        free(raw);
        budget -= w * h * 4;
        imported[used++] = (runtime){icon.source_icon_id, m, w, h, dst};
    }
    InterlockedExchange(&imported_count, used);
    diagnostic("MapForGoblins icons: %u\n", used);
}
typedef struct {
    uint64_t key, touched, frame, retry;
    er_file *file;
    er_texture *texture;
    size_t bytes;
} tile;
static tile tiles[TILE_COUNT];
static unsigned pending, uploads;
static size_t resident;
static uint64_t tick, now, device;
static void discard(tile *t) {
    if (t->file) {
        api->release(t->file);
        pending--;
    }
    if (t->texture) api->retire(t->texture);
    resident -= t->bytes;
    *t = (tile){0};
}
const catalog *prepare(void) {
    uint64_t generation = api->generation();
    if (device != generation) {
        device = generation;
        for (unsigned i = 0; i < TILE_COUNT; i++) {
            tiles[i].texture = NULL;
            discard(&tiles[i]);
        }
        if (InterlockedCompareExchange(&icons_ready, 0, 0))
            for (unsigned i = 0; i < icons.count; i++)
                atlas[i].texture = NULL;
        unsigned count = InterlockedCompareExchange(&imported_count, 0, 0);
        for (unsigned i = 0; i < count; i++)
            imported[i].texture = NULL;
    }
    now = GetTickCount64();
    tick++;
    uploads = 0;
    return InterlockedCompareExchange(&icons_ready, 0, 0) ? &icons : NULL;
}
static er_bytes tile_dds(er_bytes b) {
    if (!b.data || b.size < 36 || memcmp(b.data, "TPF\0", 4) || read_u32(b.data + 8) != 1 || b.data[12] || b.data[13] != 3)
        return (er_bytes){0};
    unsigned i = b.data[15] & 1 ? 48 : 16;
    if (b.size < i + 20 || b.data[i + 9]) return (er_bytes){0};
    size_t offset = read_u32(b.data + i), size = read_u32(b.data + i + 4);
    if (offset < i + 20 || size < 128 || size > (32u << 20) || offset + size > b.size) return (er_bytes){0};
    return (er_bytes){b.data + offset, size};
}
void draw_tile(int map, int x, int y, uint32_t mask, er_quad q) {
    if ((unsigned)map >= 3 || (unsigned)x >= GRID || (unsigned)y >= GRID || !terrain_ready())
        return;
    mask_entry entry = masks[map][x][y];
    if (!entry.exists) return;
    mask &= entry.bits;
    uint64_t key = tile_key(map, x, y, mask);
    if (!bsearch(&key, keys, key_count, sizeof key, compare)) return;
    tile *t = NULL, *oldest = NULL;
    for (unsigned i = 0; i < TILE_COUNT; i++) {
        tile *v = tiles + i;
        if (v->frame && v->key == key) {
            t = v;
            break;
        }
        if (v->frame != tick && (!oldest || oldest->frame > v->frame)) oldest = v;
    }
    if (!t) {
        if (!oldest || pending >= 8) return;
        t = oldest;
        discard(t);
        t->key = key;
    }
    t->frame = tick;
    t->touched = now;
    if (t->texture) {
        api->quad(&q, t->texture);
        return;
    }
    if (!t->file) {
        if (now < t->retry || pending >= 8) return;
        wchar_t path[128];
        swprintf(path, 128, L"menutpfbnd:/71_maptile/menu_maptile_m%02d_l0_%02d_%02d_%08x.tpf.dcx", map == 2 ? 10 : map, x, y,
                 mask);
        t->file = api->request(path, true, NULL, 0);
        if (t->file) pending++;
        return;
    }
    if (uploads >= 4) return;
    er_bytes b;
    int result = api->poll(t->file, 0, &b);
    if (!result) return;
    if (result > 0) {
        er_bytes pixels = tile_dds(b);
        if (pixels.data && (t->texture = api->dds(pixels))) {
            t->bytes = (pixels.size + 65535) & ~(size_t)65535;
            resident += t->bytes;
            uploads++;
            api->quad(&q, t->texture);
        }
    }
    api->release(t->file);
    t->file = NULL;
    pending--;
    if (!t->texture) {
        t->retry = now + 1500;
        diagnostic("Tile failed: %d %d %d %08x\n", map, x, y, mask);
    }
}
void finish(void) {
    if (InterlockedCompareExchange(&icons_ready, 0, 0))
        for (unsigned i = 0; i < icons.count; i++) {
            image *a = atlas + i;
            if (a->texture && now - a->touched >= 10000) {
                api->retire(a->texture);
                a->texture = NULL;
            }
        }
    unsigned count = InterlockedCompareExchange(&imported_count, 0, 0);
    for (unsigned i = 0; i < count; i++) {
        runtime *a = imported + i;
        if (a->texture && now - a->touched >= 10000) {
            api->retire(a->texture);
            a->texture = NULL;
        }
    }
    for (unsigned i = 0; i < TILE_COUNT; i++) {
        tile *t = &tiles[i];
        if (t->frame && t->frame != tick && (t->file || now - t->touched >= 10000 || resident > (64u << 20))) discard(t);
    }
}
static void sprite_quad(er_texture *texture, er_quad q, matrix m, unsigned w, unsigned h, float x, float y, float size,
                        float angle) {
    if (!texture) return;
    float c = cosf(angle) * size, s = sinf(angle) * size;
    q.x = x + m.x * c - m.y * s;
    q.y = y + m.x * s + m.y * c;
    q.ax = w * (m.a * c - m.b * s);
    q.ay = w * (m.a * s + m.b * c);
    q.bx = h * (m.c * c - m.d * s);
    q.by = h * (m.c * s + m.d * c);
    api->quad(&q, texture);
}
void draw_icon(unsigned id, bool external, float x, float y, float size, float angle) {
    if (size <= 0 || !isfinite(size)) return;
    if (external) {
        unsigned n = InterlockedCompareExchange(&imported_count, 0, 0);
        for (unsigned i = 0; i < n; i++) {
            runtime *v = imported + i;
            if (v->id != id) continue;
            v->touched = now;
            if (!v->texture) v->texture = api->rgba(v->pixels, v->w, v->h);
            sprite_quad(v->texture, (er_quad){.du = 1, .dv = 1, .color = UINT_MAX}, v->m, v->w, v->h, x, y, size, angle);
            break;
        }
        return;
    }
    if (id >= _countof(icons.icons) || !InterlockedCompareExchange(&icons_ready, 0, 0)) return;
    for (sprite *s = icons.icons[id]; s; s = s->next) {
        image *a = &atlas[s->atlas];
        if (!a->bytes.data || !a->w || !a->h || s->x > a->w || s->w > a->w - s->x || s->y > a->h || s->h > a->h - s->y)
            continue;
        a->touched = now;
        if (!a->texture) a->texture = api->dds(a->bytes);
        er_quad q = {.u = (float)s->x / a->w,
                     .v = (float)s->y / a->h,
                     .du = (float)s->w / a->w,
                     .dv = (float)s->h / a->h,
                     .color = UINT32_MAX,
                     .transform = s->transform};
        sprite_quad(a->texture, q, s->m, s->w, s->h, x, y, size, angle);
    }
}
bool terrain_ready(void) {
    return !!InterlockedCompareExchange(&tiles_ready, 0, 0);
}
