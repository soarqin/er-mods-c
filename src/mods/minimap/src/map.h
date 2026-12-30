#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <er_overlay/er_overlay_api.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "mfg_map_api.h"
#define RAD 0.01745329252f
extern const er_overlay_api_t *api;
typedef struct {
    float value;
    bool ratio, set;
} margin;
typedef struct {
    char name[65];
    float w, h, zoom, alpha, terrain, decoration, player, compass;
    margin left, right, top, bottom, radius;
    bool center, rotate, circle, rounded;
} preset;
typedef struct {
    unsigned toggle, cycle, graces, landmarks;
    bool grace, landmark, death, beacon, others, full;
    uint32_t color;
    float border;
    preset list[65];
    unsigned count;
} settings;
extern settings cfg;
void read_config(FILE *);
er_box position(const preset *, float, float);
void diagnostic(const char *, ...);
typedef enum { AREA, ITEM, WARP, MEMO, BEACON, DEAD, PLAYER, LAYERS } layer;
typedef struct {
    uint64_t id;
    unsigned icon;
    float x, y, angle;
    layer group;
    bool other, cleared, runtime;
} marker;
typedef struct {
    ERMapState state;
    float camera;
    int map;
    bool valid, home;
    unsigned home_icon;
    marker *items;
    size_t count;
    marker saved[105];
    unsigned placed;
} snapshot;
void update_map(void *);
extern SRWLOCK snapshot_lock;
extern snapshot current;
enum { HOME = 4097, ARROW, DEATH, HOST, BEARING, CLEARED, PIN, STAMP };
typedef struct {
    float a, b, c, d, x, y;
} matrix;
typedef struct sprite {
    struct sprite *next;
    matrix m;
    unsigned atlas, x, y, w, h;
    float transform[8];
} sprite;
typedef struct {
    unsigned count;
    wchar_t *names[512];
    sprite *icons[STAMP + 11];
    layer order[LAYERS];
} catalog;
bool parse_icons(catalog *, er_bytes, er_bytes);
void free_catalog(catalog *);
void update_resources(void);
void update_runtime(const MfgMapAPI *);
void draw_map(void *, er_frame *, float, float);
void draw_icon(unsigned id, bool runtime, float x, float y, float size, float angle);
void draw_tile(int layer, int x, int y, uint32_t mask, er_quad q);
const catalog *prepare(void);
void finish(void);
static inline unsigned u16(const uint8_t *p) {
    return p[0] + 256u * p[1];
}
static inline uint32_t u32(const uint8_t *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
typedef bool (*entry_fn)(void *, const wchar_t *, er_bytes);
bool binder(er_bytes, entry_fn, void *);
bool fields(er_bytes, entry_fn, void *);
bool attribute(er_bytes, const char *, char *, size_t);
bool number(er_bytes, const char *, unsigned *);
bool gfx_matrix(er_bytes, matrix *);

bool terrain_ready(void);
