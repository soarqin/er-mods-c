/*
 * Copyright (C) 2026, Soar Qin<soarchin@gmail.com>
 *
 * Use of this source code is governed by an MIT-style
 * license that can be found in the LICENSE file or at
 * https://opensource.org/licenses/MIT.
 */

#pragma once

#include <windows.h>
#include <stdbool.h>
#include <wchar.h>

typedef struct {
    bool auto_ignite;
    bool auto_recover;
    float ignite_distance_sq;
    float recover_distance_sq;
    float recover_reset_distance_sq;
} grace_config_t;

static inline bool read_grace_switch(const wchar_t *path, const wchar_t *key, bool fallback) {
    wchar_t value[8];
    if (!path || !GetPrivateProfileStringW(L"nightreign_graces", key, L"", value, ARRAYSIZE(value), path)) {
        return fallback;
    }
    if (!wcscmp(value, L"1") || !_wcsicmp(value, L"true")) {
        return true;
    }
    if (!wcscmp(value, L"0") || !_wcsicmp(value, L"false")) {
        return false;
    }
    return fallback;
}

static inline float read_grace_distance(const wchar_t *path, const wchar_t *key, float fallback) {
    wchar_t value[32], *end;
    DWORD n = path ? GetPrivateProfileStringW(L"nightreign_graces", key, L"", value, ARRAYSIZE(value), path) : 0;
    if (!n || n == ARRAYSIZE(value) - 1) {
        return fallback;
    }
    float meters = wcstof(value, &end);
    return !*end && meters >= 0.01f && meters <= 1000.0f ? meters : fallback;
}

static inline grace_config_t read_grace_config(const wchar_t *path) {
    float ignite = read_grace_distance(path, L"ignite_distance", 5.0f);
    float recover = read_grace_distance(path, L"recover_distance", 5.0f);
    float reset = read_grace_distance(path, L"recover_reset_distance", 7.0f);
    if (reset <= recover) {
        reset = recover + 2.0f;
    }
    return (grace_config_t){
        .auto_ignite = read_grace_switch(path, L"auto_ignite", true),
        .auto_recover = read_grace_switch(path, L"auto_recover", false),
        .ignite_distance_sq = ignite * ignite,
        .recover_distance_sq = recover * recover,
        .recover_reset_distance_sq = reset * reset,
    };
}
