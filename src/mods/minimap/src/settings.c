#include "map.h"
#include <ctype.h>
#include <stdarg.h>
#include <er_overlay/keys.h>
settings cfg;
static FILE *log_file;
void diagnostic(const char *fmt, ...) {
    if (!log_file) return;
    va_list args;
    va_start(args, fmt);
    vfprintf(log_file, fmt, args);
    va_end(args);
    fflush(log_file);
}
static char *trim(char *v) {
    while (isspace((unsigned char)*v))
        v++;
    size_t n = strlen(v);
    while (n && isspace((unsigned char)v[n - 1]))
        v[--n] = 0;
    return v;
}
#define IS(a, b) (!_stricmp(a, b))
static bool yes(const char *v, bool def) {
    if (IS(v, "1") || IS(v, "true") || IS(v, "yes") || IS(v, "on")) return true;
    if (IS(v, "0") || IS(v, "false") || IS(v, "no") || IS(v, "off")) return false;
    return def;
}
static bool measure(char *v, margin *out, bool pixels) {
    char *end;
    float f = strtof(v, &end);
    if (v == end || !isfinite(f)) return false;
    end = trim(end);
    bool percent = !strcmp(end, "%");
    if (*end && !percent && !(pixels && IS(end, "px"))) return false;
    *out = (margin){percent ? f * .01f : f, percent, true};
    return true;
}
static preset defaults(void) {
    return (preset){.w = .3f,
                    .h = .3f,
                    .zoom = .75f,
                    .alpha = .8f,
                    .terrain = 1,
                    .decoration = 1,
                    .player = 1,
                    .compass = 1,
                    .radius = {.2f, true, true}};
}
static void field(preset *p, char *k, char *v) {
    margin m;
    if (IS(k, "position"))
        p->center = IS(v, "center");
    else if (IS(k, "rotate"))
        p->rotate = yes(v, false);
    else if (IS(k, "shape")) {
        p->circle = IS(v, "circle");
        p->rounded = IS(v, "rounded");
    } else if (IS(k, "margin_left"))
        measure(v, &p->left, true);
    else if (IS(k, "margin_right"))
        measure(v, &p->right, true);
    else if (IS(k, "margin_top"))
        measure(v, &p->top, true);
    else if (IS(k, "margin_bottom"))
        measure(v, &p->bottom, true);
    else if (IS(k, "rounding")) {
        if (measure(v, &m, true) && m.value >= 0) p->radius = m;
    } else if (measure(v, &m, false) && m.value >= 0) {
        if (IS(k, "width")) p->w = m.value;
        if (IS(k, "height")) p->h = m.value;
        if (IS(k, "zoom")) p->zoom = m.value;
        if (IS(k, "opacity") && m.value <= 1) p->alpha = m.value;
        if (IS(k, "map_scale")) p->terrain = m.value;
        if (IS(k, "player_scale")) p->player = m.value;
        if (IS(k, "decoration_scale")) p->decoration = m.value;
        if (IS(k, "compass_scale")) p->compass = m.value;
    }
}
void read_config(FILE *fp) {
    cfg = (settings){'M', 'M', 'N', 'N', true, true, true, true, false, false, 0x64ffffff, 1.5f};
    preset candidates[64];
    unsigned count = 0;
    char order[4096] = "", section[128] = "", line[4096];
    bool first = true;
    while (fp && fgets(line, sizeof line, fp)) {
        size_t len = strlen(line);
        if (len == sizeof line - 1 && line[len - 1] != '\n') {
            int ch;
            while ((ch = fgetc(fp)) != EOF && ch != '\n')
                ;
        }
        char *k = line;
        if (first && !strncmp(k, "\xef\xbb\xbf", 3)) k += 3;
        first = false;
        k = trim(k);
        if (!*k || *k == '#' || *k == ';') continue;
        if (*k == '[') {
            char *end = strchr(k, ']');
            section[0] = 0;
            if (end) {
                *end = 0;
                snprintf(section, sizeof section, "%s", trim(k + 1));
            }
            continue;
        }
        char *v = strchr(k, '=');
        if (!v) continue;
        *v++ = 0;
        k = trim(k);
        v = trim(v);
        if (IS(section, "controls")) {
            if (IS(k, "toggle")) cfg.toggle = er_overlay_chord(v);
            if (IS(k, "cycle")) cfg.cycle = er_overlay_chord(v);
            if (IS(k, "toggle_graces")) cfg.graces = er_overlay_chord(v);
            if (IS(k, "toggle_landmarks")) cfg.landmarks = er_overlay_chord(v);
        } else if (IS(section, "map") && IS(k, "full_map"))
            cfg.full = yes(v, false);
        else if (IS(section, "markers")) {
            if (IS(k, "graces")) cfg.grace = yes(v, true);
            if (IS(k, "landmarks")) cfg.landmark = yes(v, true);
            if (IS(k, "death")) cfg.death = yes(v, true);
            if (IS(k, "beacons")) cfg.beacon = yes(v, true);
            if (IS(k, "others")) cfg.others = yes(v, false);
        } else if (IS(section, "border")) {
            unsigned a, b, c, d;
            char extra;
            margin m;
            if (IS(k, "color") && sscanf(v, "%u ,%u ,%u ,%u %c", &a, &b, &c, &d, &extra) == 4 && (a | b | c | d) < 256)
                cfg.color = a | (b << 8) | (c << 16) | (d << 24);
            if (IS(k, "width") && measure(v, &m, false) && !m.ratio && m.value >= 0) cfg.border = m.value;
        } else if (IS(section, "presets") && IS(k, "order"))
            strcpy(order, v);
        else if (!_strnicmp(section, "preset.", 7)) {
            char *name = section + 7;
            if (!*name || strlen(name) > 64 ||
                strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != strlen(name))
                continue;
            unsigned j = 0;
            while (j < count && strcmp(candidates[j].name, name))
                j++;
            if (j == 64) continue;
            if (j == count) {
                candidates[count++] = defaults();
                strcpy(candidates[j].name, name);
            }
            field(candidates + j, k, v);
        } else if (IS(section, "diagnostics") && IS(k, "log_file") && *v && !log_file) {
            wchar_t path[1024];
            if (MultiByteToWideChar(CP_UTF8, 0, v, -1, path, 1024)) log_file = _wfopen(path, L"a");
        }
    }
    if (!*order) strcpy(order, "compact,large");
    char *ctx = NULL;
    for (char *s = strtok_s(order, ",", &ctx); s; s = strtok_s(NULL, ",", &ctx)) {
        for (unsigned i = 0; i < count; i++)
            if (!strcmp(trim(s), candidates[i].name) && *candidates[i].name) {
                cfg.list[cfg.count++] = candidates[i];
                candidates[i].name[0] = 0;
                break;
            }
    }
    if (!cfg.count) {
        cfg.list[0] = cfg.list[1] = defaults();
        cfg.list[1].w = cfg.list[1].h = .9f;
        cfg.list[1].zoom = 1.5f;
        cfg.list[1].alpha = .6f;
        cfg.list[1].center = true;
        cfg.count = 2;
    }
    if (cfg.toggle && cfg.cycle == cfg.toggle) {
        for (unsigned i = 0; i < cfg.count; i++)
            if (!cfg.list[i].zoom) return;
        cfg.count++;
    }
}
static float pixels(margin m, float span) {
    return m.ratio ? span * m.value : m.value;
}
er_box position(const preset *p, float w, float h) {
    float ref = fminf(w, h);
    er_box b = {0, 0, floorf(ref * p->w), floorf(ref * p->h)};
    float small = fminf(b.w, b.h);
    if (p->circle || p->rotate) {
        b.w = b.h = small;
        b.radius = small * .5f;
    } else if (p->rounded)
        b.radius = fminf(small * .5f, pixels(p->radius, small * .5f));
    b.x = p->center ? (w - b.w) * .5f : p->left.set ? pixels(p->left, ref) : w - b.w - pixels(p->right, ref);
    b.y = p->center ? (h - b.h) * .5f : p->top.set || !p->bottom.set ? pixels(p->top, ref) : h - b.h - pixels(p->bottom, ref);
    return b;
}
