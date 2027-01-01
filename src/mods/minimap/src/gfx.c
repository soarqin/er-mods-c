#include "map.h"

// Decode only the GFX timelines reachable from map marker layers.
// Source slices are borrowed until the compact sprite catalog is published.
typedef struct {
    const uint8_t *p;
    size_t left;
    unsigned bit;
    bool bad;
} reader;
static const uint8_t *take(reader *r, size_t n) {
    if (n > r->left) {
        r->bad = true;
        return NULL;
    }
    const uint8_t *p = r->p;
    r->p += n;
    r->left -= n;
    return p;
}
static unsigned get(reader *r, unsigned n) {
    const uint8_t *p = take(r, n);
    if (!p) return 0;
    return n == 4 ? read_u32(p) : n == 2 ? u16(p) : *p;
}
static unsigned bits(reader *r, unsigned n) {
    unsigned v = 0;
    while (n--) {
        if (!r->left) {
            r->bad = true;
            return 0;
        }
        v = v * 2 + ((*r->p >> (7 - r->bit)) & 1);
        if (++r->bit == 8) {
            r->bit = 0;
            take(r, 1);
        }
    }
    return v;
}
static void align_bits(reader *r) {
    if (r->bit) take(r, 1);
    r->bit = 0;
}
static float signed_bits(reader *r, unsigned n, float divisor) {
    if (!n) return 0;
    unsigned v = bits(r, n), sign = 1u << (n - 1);
    return (int32_t)((v ^ sign) - sign) / divisor;
}
static const matrix identity = {1, 0, 0, 1};
static matrix read_matrix(reader *r) {
    matrix m = identity;
    if (bits(r, 1)) {
        unsigned n = bits(r, 5);
        m.a = signed_bits(r, n, 65536);
        m.d = signed_bits(r, n, 65536);
    }
    if (bits(r, 1)) {
        unsigned n = bits(r, 5);
        m.b = signed_bits(r, n, 65536);
        m.c = signed_bits(r, n, 65536);
    }
    unsigned n = bits(r, 5);
    m.x = signed_bits(r, n, 20);
    m.y = signed_bits(r, n, 20);
    align_bits(r);
    return m;
}
bool gfx_matrix(er_bytes b, matrix *out) {
    if (!out || (!b.data && b.size)) return false;
    reader r = {b.data, b.size};
    *out = read_matrix(&r);
    return !r.bad;
}
static matrix mul(matrix a, matrix b) {
    return (matrix){a.a * b.a + a.c * b.b, a.b * b.a + a.d * b.b,       a.a * b.c + a.c * b.d,
                    a.b * b.c + a.d * b.d, a.a * b.x + a.c * b.y + a.x, a.b * b.x + a.d * b.y + a.y};
}
static const char *text(reader *r) {
    const uint8_t *q = memchr(r->p, 0, r->left);
    if (!q) {
        r->bad = true;
        return "";
    }
    return (const char *)take(r, q - r->p + 1);
}
typedef struct {
    unsigned id, depth;
    const char *name;
    matrix m;
    float scale[4], add[4];
    bool hidden;
} placement;
typedef struct {
    placement *items;
    unsigned n;
} display;
typedef struct {
    display *frames;
    unsigned n;
    char *image;
} character;
typedef struct {
    char *name;
    sprite s;
} region;
typedef struct {
    catalog *cat;
    character *chars;
    unsigned item, atlas, count, alloc, placements;
    region *regions;
} movie;
static void basename(char *name) {
    char *s = name;
    for (char *p = name; *p; p++)
        if (*p == '/' || *p == '\\') s = p + 1;
    char *dot = strrchr(s, '.');
    if (dot) *dot = 0;
    if (s != name) memmove(name, s, strlen(s) + 1);
}
static bool layout_tag(void *ctx, const wchar_t *tag, er_bytes b) {
    movie *m = ctx;
    catalog *c = m->cat;
    char name[512];
    if (!wcscmp(tag, L"TextureAtlas")) {
        if (!attribute(b, "imagePath", name, sizeof name)) return false;
        basename(name);
        wchar_t w[512];
        if (!MultiByteToWideChar(CP_UTF8, 0, name, -1, w, 512)) return false;
        unsigned i = 0;
        while (i < c->count && wcscmp(c->names[i], w))
            i++;
        if (i == 512) return false;
        if (i == c->count) {
            if (!(c->names[i] = _wcsdup(w))) return false;
            c->count++;
        }
        m->atlas = i;
    } else if (!wcscmp(tag, L"SubTexture")) {
        unsigned half = 0;
        sprite s = {.atlas = m->atlas};
        if (!attribute(b, "name", name, sizeof name) || !number(b, "x", &s.x) || !number(b, "y", &s.y) ||
            !number(b, "width", &s.w) || !number(b, "height", &s.h) || !s.w || !s.h || s.atlas >= c->count)
            return false;
        if (number(b, "half", &half) && half) return true;
        if (m->count >= 65536) return false;
        if (m->count == m->alloc) {
            unsigned alloc = m->alloc ? m->alloc * 2 : 256;
            region *p = realloc(m->regions, alloc * sizeof *p);
            if (!p) return false;
            m->regions = p;
            m->alloc = alloc;
        }
        basename(name);
        region *e = &m->regions[m->count++];
        e->s = s;
        e->name = _strdup(name);
        if (!e->name) return false;
    }
    return true;
}
static bool layout(void *ctx, const wchar_t *name, er_bytes b) {
    ((movie *)ctx)->atlas = UINT_MAX;
    return fields(b, layout_tag, ctx);
}
static bool place(reader *r, unsigned code, display *d) {
    unsigned flags = code == 28 ? 0 : get(r, 1), extra = code == 70 ? get(r, 1) : 0, depth = get(r, 2);
    unsigned i = 0;
    while (i < d->n && d->items[i].depth < depth)
        i++;
    bool present = i < d->n && d->items[i].depth == depth;
    if (code == 28) {
        if (present) {
            d->n--;
            memmove(d->items + i, d->items + i + 1, (d->n - i) * sizeof(placement));
        }
        return !r->bad;
    }
    if (!present) {
        if (d->n >= 4096 || flags & 1) return false;
        placement *p = realloc(d->items, (d->n + 1) * sizeof(*p));
        if (!p) return false;
        d->items = p;
        memmove(p + i + 1, p + i, (d->n - i) * sizeof *p);
        d->n++;
    }
    placement *p = d->items + i;
    if (!(flags & 1)) *p = (placement){.depth = depth, .m = identity, .scale = {1, 1, 1, 1}};
    // In the game's GFX PlaceObject3, HasImage alone can be followed
    // immediately by the character ID. Only HasClassName consumes a string.
    if (extra & 8) text(r);
    if (flags & 2) p->id = get(r, 2);
    if (flags & 4) p->m = read_matrix(r);
    if (flags & 8) {
        unsigned add = bits(r, 1), mult = bits(r, 1), n = bits(r, 4);
        for (int j = 0; j < 4; j++)
            p->scale[j] = mult ? signed_bits(r, n, 256) : 1;
        for (int j = 0; j < 4; j++)
            p->add[j] = add ? signed_bits(r, n, 1) : 0;
        align_bits(r);
    }
    if (flags & 16) get(r, 2);
    if (flags & 32) p->name = text(r);
    if (flags & 64) get(r, 2);
    if (!(extra & 1)) {
        if (extra & 2) get(r, 1);
        if (extra & 4) get(r, 1);
        if (extra & 32) p->hidden = !get(r, 1);
    }
    return !r->bad;
}
static bool timeline(movie *m, reader r, unsigned id, unsigned frames, unsigned depth) {
    character *ch = m->chars + id;
    if (depth > 32 || frames > 4096 || ch->frames || ch->image || m->placements + frames > 262144) return false;
    m->placements += frames;
    ch->frames = calloc(frames ? frames : 1, sizeof(display));
    if (!ch->frames) return false;
    display d = {0};
    bool ok = false;
    while (r.left >= 2) {
        unsigned header = get(&r, 2), code = header >> 6, n = header & 63;
        if (n == 63) n = get(&r, 4);
        reader t = {take(&r, n), n};
        if (r.bad) break;
        if (!code) {
            ok = ch->n == frames;
            break;
        }
        if (code == 1009) {
            unsigned key = get(&t, 4);
            take(&t, 6);
            unsigned len = get(&t, 1);
            const uint8_t *name = take(&t, len);
            if (t.bad || !key || key >= 65536 || m->chars[key].image || m->chars[key].frames) break;
            char *str = calloc(len + 1, 1);
            if (!str) break;
            memcpy(str, name, len);
            basename(str);
            m->chars[key].image = str;
        } else if (code == 39) {
            unsigned key = get(&t, 2), count = get(&t, 2);
            if (t.bad || !timeline(m, t, key, count, depth + 1)) break;
        } else if (code == 26 || code == 70 || code == 28) {
            if (!place(&t, code, &d)) break;
        } else if (code == 1) {
            if (ch->n >= frames || (m->placements += d.n) > 262144) break;
            display *f = &ch->frames[ch->n++];
            if (d.n) {
                f->items = malloc(d.n * sizeof(placement));
                if (!f->items) break;
                memcpy(f->items, d.items, d.n * sizeof(placement));
                f->n = d.n;
            }
        } else if (code == 76) {
            unsigned count = get(&t, 2);
            for (unsigned i = 0; i < count && !t.bad; i++) {
                unsigned key = get(&t, 2);
                if (!strcmp(text(&t), "WorldMapItem")) m->item = key;
            }
            if (t.bad) break;
        }
    }
    free(d.items);
    return ok;
}
static placement *named(movie *m, unsigned id, const char *path) {
    character *ch = &m->chars[id];
    if (!ch->n) return NULL;
    display d = ch->frames[0];
    const char *slash = strchr(path, '/');
    size_t n = slash ? (size_t)(slash - path) : strlen(path);
    for (unsigned i = 0; i < d.n; i++) {
        placement *p = &d.items[i];
        if (p->name && strlen(p->name) == n && !memcmp(p->name, path, n)) return slash ? named(m, p->id, slash + 1) : p;
    }
    return NULL;
}
static sprite **flatten(movie *m, sprite **out, placement a, unsigned frame, unsigned depth, unsigned *budget) {
    if (depth > 32 || !*budget) return out;
    --*budget;
    character *ch = &m->chars[a.id];
    if (ch->image) {
        for (unsigned i = 0; i < m->count; i++)
            if (!strcmp(m->regions[i].name, ch->image)) {
                sprite *s = malloc(sizeof *s);
                if (!s) {
                    *budget = 0;
                    return out;
                }
                *s = m->regions[i].s;
                s->m = a.m;
                for (unsigned j = 0; j < 4; j++) {
                    s->transform[j] = a.scale[j];
                    s->transform[4 + j] = a.add[j] / 255.f;
                }
                *out = s;
                return &s->next;
            }
    } else if (frame < ch->n) {
        display d = ch->frames[frame];
        for (unsigned i = 0; i < d.n && *budget; i++) {
            placement p = d.items[i];
            if (p.hidden) continue;
            p.m = mul(a.m, p.m);
            for (int j = 0; j < 4; j++) {
                p.add[j] = a.add[j] + a.scale[j] * p.add[j];
                p.scale[j] *= a.scale[j];
            }
            out = flatten(m, out, p, 0, depth + 1, budget);
        }
    }
    return out;
}
static bool resolve(movie *m) {
    catalog *c = m->cat;
    placement *base = named(m, 0, "Body/_/Base"), *icon = named(m, m->item, "Icon_0");
    if (!base || !icon || !m->item || !m->chars[base->id].n) return false;
    const char *layers[] = {"AreaList", "ItemList", "WarpList", "MemoList", "MarkerList", "Dead", "Player"};
    display d = m->chars[base->id].frames[0];
    unsigned n = 0, seen = 0;
    for (unsigned i = 0; i < d.n; i++)
        for (unsigned j = 0; j < LAYERS; j++)
            if (!(seen & (1u << j)) && d.items[i].name && !strcmp(d.items[i].name, layers[j])) {
                seen |= 1u << j;
                c->order[n++] = j;
            }
    if (n != LAYERS) return false;
    unsigned budget = 65536;
    placement a = {.id = icon->id, .m = identity, .scale = {1, 1, 1, 1}};
    for (unsigned i = 0; i < m->chars[a.id].n; i++)
        flatten(m, &c->icons[i + 1], a, i, 0, &budget);
    const char *special[] = {
        "Home", "Player/Rotate", "Dead", NULL, NULL, NULL, "MarkerList/Item_0/Icon_0", "MemoList/Item_0/Icon_0"};
    for (unsigned i = 0; i < _countof(special); i++) {
        if (!special[i]) continue;
        placement *p = named(m, base->id, special[i]);
        if (!p) continue;
        a.id = p->id;
        a.m = identity;
        if (i + HOME == ARROW) a.m.a = a.m.d = 2;
        for (unsigned j = 0; j < (i + HOME == STAMP ? 10u : 1u); j++)
            flatten(m, &c->icons[HOME + i + j], a, j, 0, &budget);
    }
    placement *cleared = named(m, m->item, "Cleared");
    if (cleared) flatten(m, &c->icons[CLEARED], *cleared, 0, 0, &budget);
    for (unsigned i = 1; i < 65536; i++) {
        char *image = m->chars[i].image;
        if (!image) continue;
        unsigned key = !strcmp(image, "MENU_MAP_Host") ? HOST : !strcmp(image, "MENU_MAP_Bearing") ? BEARING : 0;
        if (!key || c->icons[key]) continue;
        a.id = i;
        a.m = identity;
        flatten(m, &c->icons[key], a, 0, 0, &budget);
        sprite *s = c->icons[key];
        if (s) {
            s->m.x = -.5f * s->w;
            s->m.y = -.5f * s->h;
        }
    }
    // Keep only atlases actually used, in binder order.
    unsigned remap[512] = {0};
    for (unsigned i = 0; i < _countof(c->icons); i++)
        for (sprite *s = c->icons[i]; s; s = s->next)
            remap[s->atlas] = 1;
    n = 0;
    for (unsigned i = 0; i < c->count; i++) {
        if (remap[i]) {
            remap[i] = n;
            c->names[n++] = c->names[i];
        } else
            free(c->names[i]);
    }
    c->count = n;
    for (unsigned i = 0; i < _countof(c->icons); i++)
        for (sprite *s = c->icons[i]; s; s = s->next)
            s->atlas = remap[s->atlas];
    return budget && n && c->icons[HOST] && c->icons[ARROW];
}
void free_catalog(catalog *c) {
    for (unsigned i = 0; i < c->count; i++)
        free(c->names[i]);
    for (unsigned i = 0; i < _countof(c->icons); i++) {
        sprite *s = c->icons[i];
        while (s) {
            sprite *next = s->next;
            free(s);
            s = next;
        }
    }
    *c = (catalog){0};
}
bool parse_icons(catalog *c, er_bytes gfx, er_bytes layouts) {
    if (!c) return false;
    *c = (catalog){0};
    if (!gfx.data || gfx.size < 12 || memcmp(gfx.data, "GFX\x0b", 4)) return false;
    size_t n = read_u32(gfx.data + 4);
    if (n > gfx.size || n < 12) return false;
    reader r = {gfx.data + 8, n - 8};
    unsigned width = bits(&r, 5);
    for (int i = 0; i < 4; i++)
        bits(&r, width);
    align_bits(&r);
    take(&r, 2);
    unsigned frames = get(&r, 2);
    movie m = {.cat = c, .chars = calloc(65536, sizeof(character))};
    if (!m.chars) return false;
    bool ok = !r.bad && binder(layouts, layout, &m) && timeline(&m, r, 0, frames, 0) && resolve(&m);
    for (unsigned i = 0; i < 65536; i++) {
        character ch = m.chars[i];
        for (unsigned j = 0; j < ch.n; j++)
            free(ch.frames[j].items);
        free(ch.frames);
        free(ch.image);
    }
    for (unsigned i = 0; i < m.count; i++)
        free(m.regions[i].name);
    free(m.regions);
    free(m.chars);
    if (!ok) free_catalog(c);
    return ok;
}
