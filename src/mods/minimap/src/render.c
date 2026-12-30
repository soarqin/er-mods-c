#include "map.h"

typedef struct {
    float x, y;
} point;
typedef struct {
    point center, player;
    float zoom, angle, c, s, decor, actor;
} transform;
static point project(transform t, float x, float y) {
    x = (x - t.player.x) * t.zoom;
    y = (y - t.player.y) * t.zoom;
    return (point){t.center.x + x * t.c - y * t.s, t.center.y + x * t.s + y * t.c};
}
static void terrain(transform t, const snapshot *s, int map, bool circle) {
    float dx = (t.center.x + 1) / t.zoom, dy = (t.center.y + 1) / t.zoom;
    float edge = 256 * t.zoom;
    uint32_t mask = cfg.full ? UINT32_MAX : s->state.activeMasks[map];
    for (int y = 0; y < 41; y++) {
        float top = y * 256.f;
        if (top > t.player.y + dy || top + 256 < t.player.y - dy) continue;
        for (int x = 0; x < 41; x++) {
            float left = x * 256.f;
            if (left > t.player.x + dx || left + 256 < t.player.x - dx) continue;
            if (circle) {
                float ax = fmaxf(left, fminf(left + 256, t.player.x)) - t.player.x;
                float ay = fmaxf(top, fminf(top + 256, t.player.y)) - t.player.y;
                if (ax * ax + ay * ay > dx * dx) continue;
            }
            point p = project(t, left, top);
            er_quad q = {p.x, p.y, t.c * edge, t.s * edge, -t.s * edge, t.c * edge, 0, 0, 1, 1, UINT32_MAX};
            draw_tile(map, x, 40 - y, mask, q);
        }
    }
}
static void player(transform t, const snapshot *s) {
    draw_icon(HOST, false, t.center.x, t.center.y, t.actor * .5f, 0);
    draw_icon(ARROW, false, t.center.x, t.center.y, t.actor * .5f, s->state.oriDeg * RAD + t.angle);
}
static void draw_layer(layer group, transform t, const snapshot *s, const catalog *c) {
    if (group == PLAYER) {
        player(t, s);
        return;
    }
    if (group == DEAD) {
        if (cfg.death && s->state.deathValid && s->state.deathMapId == (s->map == 2 ? 10 : s->map)) {
            point p = project(t, s->state.deathX, s->state.deathY);
            draw_icon(DEATH, false, p.x, p.y, t.actor, t.angle);
        }
        return;
    }
    bool saved = group == BEACON || group == MEMO;
    size_t n = saved ? s->placed : s->count;
    const marker *items = saved ? s->saved : s->items;
    for (size_t i = 0; i < n; i++) {
        const marker *m = items + i;
        if (m->group != group) continue;
        if (!saved && !(group == WARP ? cfg.grace : m->other ? cfg.others : cfg.landmark)) continue;
        point p = project(t, m->x, m->y);
        if (p.x < -200 || p.y < -200 || p.x > 2 * t.center.x + 200 || p.y > 2 * t.center.y + 200) continue;
        if (group == BEACON) {
            if (t.actor <= 0) continue;
            draw_icon(PIN, false, p.x, p.y, t.actor, 0);
            wchar_t digit[2] = {(wchar_t)('0' + m->icon), 0};
            api->text(digit, p.x + 16 * t.actor, p.y + 3 * t.actor, 18 * t.actor, UINT_MAX);
        } else {
            float size = group == AREA ? t.zoom : t.decor;
            float angle = saved ? 0 : t.angle + m->angle;
            draw_icon(m->icon, m->runtime, p.x, p.y, size, angle);
            if (m->cleared && size > 0) {
                if (c->icons[CLEARED])
                    draw_icon(CLEARED, false, p.x, p.y, size, angle);
                else {
                    float r = 6 * size;
                    er_quad dot = {.x = p.x + r, .y = p.y + r, .ax = r * 2, .by = r * 2, .radius = r, .color = 0xff66dafd};
                    api->quad(&dot, NULL);
                }
            }
        }
    }
}
static void content(const preset *p, er_box box, const snapshot *s, const catalog *c) {
    transform t = {.center = {box.w * .5f, box.h * .5f},
                   .player = {s->state.x, s->state.y},
                   .zoom = fmaxf(.01f, fminf(p->zoom * p->terrain, 16)),
                   .angle = p->rotate ? s->camera : 0};
    t.c = cosf(t.angle);
    t.s = sinf(t.angle);
    t.decor = .5f * p->decoration * t.zoom;
    t.actor = .9f * p->player * t.zoom;
    if (s->home) {
        draw_icon(HOME, false, t.center.x, t.center.y, t.zoom, t.angle);
        draw_icon(s->home_icon, false, t.center.x, t.center.y, t.decor, t.angle);
        player(t, s);
    } else if (s->map >= 0) {
        if (s->map == 1) terrain(t, s, 0, p->circle || p->rotate);
        terrain(t, s, s->map, p->circle || p->rotate);
        if (c)
            for (unsigned i = 0; i < LAYERS; i++)
                draw_layer(c->order[i], t, s, c);
    } else
        player(t, s);
    if (c && p->rotate && p->compass > 0 && c->icons[BEARING]) {
        float size = box.w * .4f * p->compass;
        draw_icon(BEARING, false, box.w - size * .5f, size * .5f, size / c->icons[BEARING]->w, t.angle);
    }
}
void draw_map(void *unused, float w, float h) {
    static bool show = true;
    static unsigned index;
    const catalog *c = prepare();
    bool toggle = cfg.toggle != cfg.cycle && api->key(cfg.toggle, true);
    bool cycle = api->key(cfg.cycle, true);
    bool graces = api->key(cfg.graces, true);
    bool landmarks = api->key(cfg.landmarks, true);
    if (!api->visible()) goto done;
    if (toggle) show = !show;
    if (!show) goto done;
    if (cycle) index = (index + 1) % cfg.count;
    const preset *p = &cfg.list[index];
    if (!p->zoom) goto done;
    if (graces) cfg.grace = !cfg.grace;
    if (landmarks) cfg.landmark = !cfg.landmark;
    er_box box = position(p, w, h);
    AcquireSRWLockShared(&snapshot_lock);
    if (current.valid && api->begin_panel(box)) {
        if (p->alpha > 0) {
            content(p, box, &current, c);
            if (!c || !terrain_ready()) api->text(L"Loading map...", box.w * .5f, 24, 0, UINT_MAX);
        }
        api->end_panel(p->alpha, cfg.color, cfg.border);
    }
    ReleaseSRWLockShared(&snapshot_lock);
done:
    finish();
}
