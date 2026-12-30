#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define COBJMACROS
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "scan.h"
extern GameBindings game;
extern Addresses scene;
extern uintptr_t base;
static inline uint32_t read_u32(const void *p) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
}
static inline bool copy_at(uintptr_t a, void *p, size_t n) {
    SIZE_T got = 0;
    return a && ReadProcessMemory(GetCurrentProcess(), (void *)a, p, n, &got) && got == n;
}
#define READ(a, v) copy_at(a, &(v), sizeof(v))
static inline uintptr_t ptr(uintptr_t a) {
    uintptr_t p = 0;
    return READ(a, p) ? p : 0;
}
bool visible(void);
bool map_state(ERMapState *, float *);
bool flag(uint32_t);
bool rows(uint32_t, er_row_fn, void *);
er_file *request(const wchar_t *, bool, const wchar_t *const *, size_t);
int poll(er_file *, size_t, er_bytes *);
void release_file(er_file *);
void pump_files(void);
void draw_clients(er_layer, float, float);
bool uses_layer(er_layer);
bool install_hooks(void);
uint64_t generation(void);
er_texture *dds(er_bytes);
er_texture *rgba(const void *, unsigned, unsigned);
void retire(er_texture *);
void quad(const er_quad *, er_texture *);
bool begin_panel(er_box);
void end_panel(float, uint32_t, float);
bool key(unsigned, bool);
void render_scene(uintptr_t ctx, uintptr_t system, er_layer layer, uint64_t frame);
extern wchar_t font_face[LF_FACESIZE];
extern float font_size;
extern unsigned stop_key;
extern LONG stop_requested;
void configure(HMODULE);
void report(const char *);
void stop_hooks(void);
void stop_renderer(void);
void label(const wchar_t *, float, float, float, uint32_t);
