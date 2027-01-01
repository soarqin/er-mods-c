#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define COBJMACROS
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <er_overlay/detail/read.h>
#include "scan.h"
extern GameBindings game;
extern Addresses scene;
extern uintptr_t base;
bool visible(void);
void begin_map_frame(bool available);
bool map_state(ERMapState *, float *);
bool flag(uint32_t);
bool rows(uint32_t, er_row_fn, void *);
er_file *request(const wchar_t *, bool, const wchar_t *const *, size_t);
int poll(er_file *, size_t, er_bytes *);
void release_file(er_file *);
void pump_files(void);
bool frames_running(void);
void stop_frames(void);
void game_clients(float delta_seconds);
void draw_clients(er_layer, float, float);
unsigned draw_layers(void);
bool install_hooks(void);
bool create_frame_hooks(void);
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
