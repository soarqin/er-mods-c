#pragma once
#include <er_overlay/er_overlay_api.h>
typedef struct Addresses {
    uint32_t submit, enqueue, consume, pixelFormat;
    uint32_t renderViewVtable, textureVtable;
    uint32_t swapChainsOffset, viewportOffset, contextEnvironmentOffset;
    uint32_t backendOffset, queueOffset;
    uint32_t composite, renderPostOffset;
    uint32_t queueIndexOffset, queuesOffset;
} Addresses;
typedef struct GameBindings {
    uint32_t submit, flush, enqueue, cancel;
    uint32_t manager, allocator, retirePoolOwner;
    uint32_t menu, gameData, eventFlags, field, repository, reveal;
    ERGameLayout layout;
} GameBindings;
const char *overlay_scan(uint8_t *image, size_t size, uintptr_t base, Addresses *scene, GameBindings *game);
