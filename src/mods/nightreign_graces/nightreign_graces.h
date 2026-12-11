#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

uint8_t *ng_scan(const char *pattern);
bool ng_hook(void *target, void *detour, void **original);

static inline void *ng_rel32_target(uint8_t *displacement) {
    int32_t offset;
    memcpy(&offset, displacement, sizeof(offset));
    return displacement + sizeof(offset) + offset;
}

bool ng_proximity_install(bool auto_recover);
bool ng_rest_install(void);
bool ng_recovery_init(void);
bool ng_recover(uint32_t bonfire_entity_id);
