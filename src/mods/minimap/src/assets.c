#include "map.h"
#include <ctype.h>

bool binder(er_bytes b, entry_fn visit, void *context) {
    const uint8_t *p = b.data;
    if (!p || !visit || b.size < 64) return false;
    bool index = !memcmp(p, "BHF4", 4);
    size_t count = read_u32(p + 12);
    if ((!index && memcmp(p, "BND4", 4)) || count > 65536 || count > (b.size - 64) / 36 || read_u32(p + 16) != 64 ||
        read_u32(p + 32) != 36)
        return false;
    for (size_t i = 0; i < count; i++) {
        const uint8_t *e = p + 64 + i * 36;
        size_t off = read_u32(e + 24), name = read_u32(e + 32), len = read_u32(e + 8);
        if (name % 2 || name >= b.size || !wmemchr((const wchar_t *)(p + name), 0, (b.size - name) / 2)) return false;
        if (!index && (read_u32(e + 12) || len != read_u32(e + 16) || read_u32(e + 20) || off + len > b.size)) return false;
        if (!visit(context, (const wchar_t *)(p + name), index ? (er_bytes){0} : (er_bytes){p + off, len})) return false;
    }
    return true;
}
// Bounded scan of the two flat, attribute-only game XML formats. No entity expansion.
bool fields(er_bytes b, entry_fn visit, void *ctx) {
    if (!b.data || !visit || !b.size || b.size > 4194304) return false;
    const uint8_t *p = b.data, *end = p + b.size;
    char *utf8 = NULL;
    if (b.size >= 2 && ((p[0] == 255 && p[1] == 254) || p[1] == 0)) {
        if (b.size % 2) return false;
        int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, (const wchar_t *)p, (int)b.size / 2, NULL, 0, NULL, NULL);
        if (!n || !(utf8 = malloc(n))) return false;
        if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, (const wchar_t *)p, (int)b.size / 2, utf8, n, NULL, NULL) != n) {
            free(utf8);
            return false;
        }
        p = (uint8_t *)utf8;
        end = p + n;
    }
    bool ok = true;
    while (p < end && (p = memchr(p, '<', end - p))) {
        p++;
        const uint8_t *close = memchr(p, '>', end - p);
        if (!close) {
            ok = false;
            break;
        }
        if (p < close && isalpha(*p)) {
            wchar_t name[64];
            size_t n = 0;
            while (p < close && !isspace(*p) && *p != '/' && n < 63)
                name[n++] = *p++;
            name[n] = 0;
            if (!visit(ctx, name, (er_bytes){p, close - p})) {
                ok = false;
                break;
            }
        }
        p = close + 1;
    }
    free(utf8);
    return ok;
}
bool attribute(er_bytes b, const char *key, char *out, size_t cap) {
    const uint8_t *p = b.data, *end = p + b.size;
    while (p < end) {
        while (p < end && isspace(*p))
            p++;
        const uint8_t *name = p;
        while (p < end && *p != '=' && !isspace(*p))
            p++;
        size_t len = p - name;
        while (p < end && isspace(*p))
            p++;
        if (p == end || *p++ != '=') return false;
        while (p < end && isspace(*p))
            p++;
        if (p == end || (*p != '"' && *p != '\'')) return false;
        int quote = *p++;
        const uint8_t *q = memchr(p, quote, end - p);
        if (!q) return false;
        if (len == strlen(key) && !memcmp(name, key, len)) {
            if ((size_t)(q - p) >= cap || memchr(p, 0, q - p)) return false;
            memcpy(out, p, q - p);
            out[q - p] = 0;
            return true;
        }
        p = q + 1;
    }
    return false;
}
bool number(er_bytes b, const char *k, unsigned *v) {
    char buf[16], *end;
    if (!attribute(b, k, buf, sizeof buf) || !isdigit((unsigned char)buf[0])) return false;
    unsigned long long u = strtoull(buf, &end, 10);
    if (*end || u > UINT32_MAX) return false;
    *v = (unsigned)u;
    return true;
}
