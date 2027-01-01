#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// er_overlay.dll C API v1. See ../../API.md for registration and examples.
// Consume a sample only when map_state succeeds. The view can change between updates.
typedef struct {
    uint64_t generation; // Changes on context replacement or visibility recovery, unrelated to GPU textures.
    uint32_t rawMapId;   // Native map identifier from the view.
    int32_t mapId;       // World map ID (0 for base game, 10 for DLC in minimap).
    float x;             // x/y in native map coordinates, not viewport pixels.
    float y;
    int32_t underground; // 0 or 1.
    float oriDeg;        // Player heading in degrees.
    uint32_t activeMasks[3]; // Revealed pieces for M00, M01, M10, in that order.
    bool deathValid;     // Only then use deathX, deathY and deathMapId.
    float deathX;
    float deathY;
    int32_t deathMapId;
    // Borrowed only during the game_update that sampled it. Never publish to another thread.
    uintptr_t viewModel;
} ERMapState;

// CPU layout validated at startup. A zero mapMask indicates unavailable map bindings.
typedef struct {
    uint32_t size; // Layout size in bytes. Check before reading the remaining fields.
    // Native byte offsets: menu -> owner -> view, menu -> info / screen state.
    uint32_t menuOwnerOffset;
    uint32_t ownerViewOffset;
    uint32_t menuInfoOffset;
    uint32_t screenStateOffset;
    uint32_t graceStride;       // Bytes per native grace record.
    uint32_t graceNormalOffset; // Normal variant flag within that record, in bytes.
    uint32_t alternateIcons;    // Nonzero if alternate icon fields are available.
    uint32_t mapMask; // Bit 0: M00/m60, bit 1: M01, bit 2: M10/m61.
    uint32_t repositoryGroups; // Exclusive upper bound for rows(group, ...).
} ERGameLayout;

typedef struct er_file er_file;       // Release once with release().
typedef struct er_texture er_texture; // Retire in draw while its generation is current.
typedef struct {
    const uint8_t *data;
    size_t size; // Byte count. poll() lends data until release().
} er_bytes;
typedef struct {
    // Top-left screen position, dimensions and corner radius, all in pixels.
    float x, y, w, h, radius;
} er_box;
typedef struct {
    // Pixel origin and two edge vectors. +x right, +y down.
    float x, y, ax, ay, bx, by;
    // Normalized UV origin and spans. Use (0, 0, 1, 1) for the entire texture.
    float u, v, du, dv;
    uint32_t color; // Straight-alpha 0xAABBGGRR tint. White preserves the texture.
    float radius, stroke; // Corner radius and inner stroke width in pixels. Zero stroke fills.
    // NULL for identity, else 4 RGBA multipliers then 4 normalized offsets, copied by quad().
    const float *transform;
} er_quad;
// Direct draws below UI composite front to back. Above UI and panels draw back to front.
typedef enum { ER_BELOW_UI, ER_ABOVE_UI } er_layer;
typedef struct {
    size_t size;    // Required. Set to sizeof(er_overlay_client) before subscribing.
    er_layer layer; // Selects the draw pass only.
    int priority;   // Lower runs earlier. Ties preserve registration order.
    void *user;     // Client-owned, may be NULL. Keep valid until unsubscribe returns.
    // Supply at least one callback. None may change registrations. Synchronize
    // shared data: game_update, worker_update and draw run on separate paths.
    // After a verified outer game dispatch, even when hidden. Unavailable with
    // missing game bindings or after file shutdown. Copy game data here. Never wait for
    // the worker or renderer. delta_seconds is the game's step, possibly zero.
    void (*game_update)(void *user, float delta_seconds);
    // Independent ~60 Hz worker for decoding and other non-game work.
    void (*worker_update)(void *user);
    // Render callback. width and height are viewport dimensions in pixels.
    void (*draw)(void *user, float width, float height);
} er_overlay_client;
// Synchronous within rows(). Check size in bytes before reading. Copy anything needed later.
typedef void (*er_row_fn)(void *user, uint32_t id, const uint8_t *row, size_t size);
typedef struct {
    uint32_t api_version; // Check >= 1 and size >= sizeof(er_overlay_api_t) for this header.
    size_t size;          // API table size in bytes.
    // Copies a non-NULL descriptor. Returns 0 on a size mismatch, invalid layer,
    // missing callbacks or allocation failure. Otherwise returns a nonzero token.
    // Initialize user data before subscribing. Success does not imply the renderer is ready.
    uint64_t (*subscribe)(const er_overlay_client *client);
    // Waits for active dispatch. Call outside callbacks and DllMain before unloading.
    void (*unsubscribe)(uint64_t token);

    // game_update only. state is required. Optional camera receives yaw in radians
    // (0 if unavailable). Skip false samples, including uninitialized map IDs.
    bool (*map_state)(ERMapState *state, float *camera);
    // Any callback. Cached at the game tick. False during loading, logos,
    // world map, before the first sample, after file shutdown or when the context is unavailable.
    bool (*visible)(void);
    // Any callback. Borrowed immutable layout. mapMask == 0 means no map bindings.
    const ERGameLayout *(*layout)(void);
    // game_update only. True only for a readable, set event flag.
    bool (*flag)(uint32_t id);
    // game_update only. Native PARAM group index, required callback. False may follow partial delivery.
    bool (*rows)(uint32_t group, er_row_fn fn, void *user);

    // Any callback. Copies game path and names. Native submission runs after
    // game_update. No new requests after file shutdown. Set decompress for DCX.
    // NULL, 0 selects the whole file. Otherwise part i selects TPF name names[i].
    // Returns NULL if invalid or unavailable. Serialize access per request.
    er_file *(*request)(const wchar_t *path, bool decompress, const wchar_t *const *names, size_t count);
    // Zero-based part. out is required. Only 1 yields borrowed bytes. Retry 0 next tick.
    int (*poll)(er_file *, size_t part, er_bytes *out); // 0 pending, 1 ready, -1 failed
    // Release once, even on failure or abandonment. Invalidates all parts immediately.
    void (*release)(er_file *);

    // draw only. Textures survive frames. On generation change discard all old
    // handles without retiring them, then recreate from source data.
    uint64_t (*generation)(void);
    // Upload the top mip of a supported 2D DDS. Both uploads copy input and return NULL on failure.
    er_texture *(*dds)(er_bytes bytes);
    // Tightly packed straight-alpha RGBA8, w and h in 1..16384 pixels.
    er_texture *(*rgba)(const void *pixels, unsigned w, unsigned h);
    // End client use immediately. The renderer defers GPU resource reclamation.
    void (*retire)(er_texture *);
    void (*quad)(const er_quad *, er_texture *); // NULL texture selects solid color
    // No nesting. Only on true, draw in local pixels and call end_panel once in this draw.
    bool (*begin_panel)(er_box screen);
    // Composite at opacity 0..1. Border has independent ABGR alpha and pixel thickness.
    void (*end_panel)(float opacity, uint32_t border, float thickness);
    // Low byte VK, next byte exact Win32 MOD_* flags (see keys.h). Query every frame.
    // pressed=true tests the down edge, false tests held state. Requires focus.
    bool (*key)(unsigned chord, bool pressed);
    // Centered wide text, 1..127 UTF-16 units. Pixel size 0 uses configured font size.
    // Color is 0xAABBGGRR, as for quad().
    void (*text)(const wchar_t *, float center_x, float center_y, float size, uint32_t color);
} er_overlay_api_t;
// Resolve "er_overlay_api_get" with GetProcAddress. The provider owns the table.
typedef const er_overlay_api_t *(*er_overlay_api_get_t)(void);
