#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct {
    uint64_t generation;
    uint32_t rawMapId;
    int32_t mapId;
    float x;
    float y;
    int32_t underground;
    float oriDeg;
    uint32_t activeMasks[3];
    bool deathValid;
    float deathX;
    float deathY;
    int32_t deathMapId;
    // Only access the native view during the update that sampled it.
    uintptr_t viewModel;
} ERMapState;

typedef struct {
    bool loadingOrLogo;
    bool fullScreenMap;
} ERDisplayState;

// CPU layout validated at startup. A zero mapMask indicates unavailable map bindings.
typedef struct {
    uint32_t size;
    uint32_t menuOwnerOffset;
    uint32_t ownerViewOffset;
    uint32_t menuInfoOffset;
    uint32_t screenStateOffset;
    uint32_t graceStride;
    uint32_t graceNormalOffset;
    uint32_t alternateIcons;
    uint32_t mapMask; // Bit 0: M00/m60, bit 1: M01, bit 2: M10/m61.
    uint32_t repositoryGroups;
} ERGameLayout;

typedef struct er_file er_file;
typedef struct er_texture er_texture;
typedef struct er_frame er_frame;
typedef struct {
    const uint8_t *data;
    size_t size;
} er_bytes;
typedef struct {
    float x, y, w, h, radius;
} er_box;
typedef struct {
    // Origin and two edge vectors in pixels. UVs normalized. Colors are ABGR.
    float x, y, ax, ay, bx, by;
    float u, v, du, dv;
    uint32_t color;
    float radius, stroke;
    // Optional 4 multipliers followed by 4 normalized offsets (RGBA).
    const float *transform;
} er_quad;
typedef enum { ER_BELOW_UI, ER_ABOVE_UI } er_layer;
typedef struct {
    er_layer layer;
    int priority;
    void *user;
    // 60 Hz worker. May overlap draw. Neither callback may change registrations.
    void (*update)(void *user);
    void (*draw)(void *user, er_frame *frame, float width, float height);
} er_overlay_client;
typedef void (*er_row_fn)(void *user, uint32_t id, const uint8_t *row, size_t size);
typedef struct {
    uint32_t api_version;
    size_t size;
    // Client descriptor copied. Unregister outside DllMain before unloading code.
    uint64_t (*subscribe)(const er_overlay_client *client);
    void (*unsubscribe)(uint64_t token);

    // Worker callbacks only, except visible() which is also safe during draw.
    // Row data is borrowed just for the row callback. Groups use native PARAM indices.
    bool (*map_state)(ERMapState *state, float *camera);
    bool (*visible)(void);
    const ERGameLayout *(*layout)(void);
    bool (*flag)(uint32_t id);
    bool (*rows)(uint32_t group, er_row_fn fn, void *user);
    // Both callback types may request files. The owner serializes poll and release.
    // Borrowed bytes last until release. Named parts select TPF entries by index.
    er_file *(*request)(const wchar_t *path, bool decompress, const wchar_t *const *names, size_t count);
    int (*poll)(er_file *, size_t part, er_bytes *out); // 0 pending, 1 ready, -1 failed
    void (*release)(er_file *);

    // Draw callbacks only. Textures survive frames. Invalid after device replacement.
    uint64_t (*generation)(void);
    er_texture *(*dds)(er_bytes bytes);
    er_texture *(*rgba)(const void *pixels, unsigned w, unsigned h);
    void (*retire)(er_texture *);
    void (*quad)(const er_quad *, er_texture *); // NULL texture selects solid color
    bool (*begin_panel)(er_box screen);          // local coordinates until end_panel, no nesting
    void (*end_panel)(float opacity, uint32_t border, float thickness);
    // Low byte is VK, next byte uses Win32 MOD_* flags.
    bool (*key)(unsigned chord, bool pressed);
    void (*text)(const wchar_t *, float center_x, float center_y, float size, uint32_t color);
    // Shared metadata, available from worker and draw callbacks.
    uint64_t (*game_version)(void);
    const wchar_t *(*module_folder)(void);
    const wchar_t *(*game_language)(void);
    bool (*dlc_installed)(void);
} er_overlay_api_t;
typedef const er_overlay_api_t *(*er_overlay_api_get_t)(void);
