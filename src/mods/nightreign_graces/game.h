/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include "rest.h"
#include <process/image.h>

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct asset_handle asset_handle_t;

typedef struct {
    _Alignas(16) float axes[4][4];
} transform_t;

typedef struct {
    void *bind_animations;
    void *set_binding;
    find_animation_fn find_animation;
    void *resolve;
    const void *grace_update_return;
    bool (*asset_loaded)(const asset_handle_t *);
    float *(*player_position)(const uint8_t *, float *);
    transform_t *(*asset_transform)(const asset_handle_t *, transform_t *);
    uint8_t **world_chr_man;
    uint32_t local_player_offset;
    uint8_t **game_mode;
    uint32_t *ignition_request;
    void (*reset_character)(void);
    void (*reset_magic_charges)(void);
    void (*restore_flasks)(const uint32_t *);
} grace_game_t;

bool resolve_grace_game(grace_game_t *game, image_section_t text, image_section_t data,
                        bool auto_ignite, bool auto_recover);
