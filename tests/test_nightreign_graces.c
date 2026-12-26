#define WIN32_LEAN_AND_MEAN
#include "game_image.h"
#include <mods/nightreign_graces/recovery.h>
#include <mods/nightreign_graces/game.h>

#include <math.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

// Deliberately space out the bindings. Only the IDs are stable across sets.
static int32_t lookup(const void *set, const uint32_t *id) {
    const int32_t *bindings = set;
    return *id >= 68000 && *id <= 68042 ? bindings[*id - 68000] : -1;
}

static int test_config(const wchar_t *path) {
    grace_config_t config = read_grace_config(path);
    CHECK(config.auto_ignite && !config.auto_recover);
    CHECK(config.ignite_distance_sq == 25 && config.recover_distance_sq == 25);
    CHECK(config.recover_reset_distance_sq == 49);

    // Existing INI files have only auto_recover.
    const wchar_t *section = L"nightreign_graces";
    CHECK(WritePrivateProfileStringW(section, L"auto_recover", L"1", path));
    config = read_grace_config(path);
    CHECK(config.auto_ignite && config.auto_recover);

    CHECK(WritePrivateProfileStringW(section, L"auto_ignite", L"0", path));
    CHECK(WritePrivateProfileStringW(section, L"ignite_distance", L"4.5", path));
    CHECK(WritePrivateProfileStringW(section, L"recover_distance", L"2.5", path));
    CHECK(WritePrivateProfileStringW(section, L"recover_reset_distance", L"6", path));
    config = read_grace_config(path);
    CHECK(!config.auto_ignite && config.auto_recover);
    CHECK(config.ignite_distance_sq == 20.25f && config.recover_distance_sq == 6.25f);
    CHECK(config.recover_reset_distance_sq == 36);

    CHECK(WritePrivateProfileStringW(section, L"auto_recover", L"false", path));
    CHECK(WritePrivateProfileStringW(section, L"recover_distance", L"6", path));
    config = read_grace_config(path);
    CHECK(!config.auto_ignite && !config.auto_recover);
    CHECK(config.recover_reset_distance_sq == 64);

    CHECK(WritePrivateProfileStringW(section, L"auto_ignite", L"invalid", path));
    CHECK(WritePrivateProfileStringW(section, L"ignite_distance", L"0", path));
    CHECK(WritePrivateProfileStringW(section, L"recover_distance", L"nan", path));
    CHECK(WritePrivateProfileStringW(section, L"recover_reset_distance", L"8m", path));
    config = read_grace_config(path);
    CHECK(config.auto_ignite && !config.auto_recover);
    CHECK(config.ignite_distance_sq == 25 && config.recover_distance_sq == 25);
    CHECK(config.recover_reset_distance_sq == 49);
    return 0;
}

static int test_recovery(void) {
    grace_recovery_t history = {0};
    grace_config_t config = read_grace_config(NULL);
    const float origin[] = {0, 0, 0}, boundary[] = {0, 3, 4};
    const float inside[] = {0, 6, 0}, reset[] = {0, 7, 0}, invalid[] = {NAN, 0, 0};
    CHECK(!enter_recovery_range(&history, &config, inside, 1, origin));
    CHECK(!enter_recovery_range(&history, &config, invalid, 1, origin));
    CHECK(enter_recovery_range(&history, &config, boundary, 1, origin));
    CHECK(!enter_recovery_range(&history, &config, inside, 1, origin));
    CHECK(!enter_recovery_range(&history, &config, origin, 1, origin));
    CHECK(enter_recovery_range(&history, &config, origin, 2, boundary));
    // No lit grace is loaded at the reset boundary. Only the first one rearms.
    CHECK(!enter_recovery_range(&history, &config, reset, 0, NULL));
    CHECK(history.count == 1 && history.entries[0].entity == 2);
    CHECK(!enter_recovery_range(&history, &config, origin, 2, boundary));
    CHECK(enter_recovery_range(&history, &config, origin, 1, origin));

    config.recover_distance_sq = 1000.f * 1000.f;
    config.recover_reset_distance_sq = 1002.f * 1002.f;
    for (uint32_t id = 3; id <= 32; ++id) {
        float pos[] = {id * 30.f, 0, 0};
        CHECK(enter_recovery_range(&history, &config, origin, id, pos));
        CHECK(!enter_recovery_range(&history, &config, origin, id, pos));
    }
    CHECK(history.count == 32);
    const float distant[] = {0, 0, 1200};
    CHECK(!enter_recovery_range(&history, &config, distant, 0, NULL));
    CHECK(history.count == 0);
    free(history.entries);
    return 0;
}

static int test_image(uint8_t *base, size_t size) {
    grace_game_t game;
    image_section_t text = get_image_section(base, size, ".text");
    image_section_t data = get_image_section(base, size, ".data");
    for (int mode = 0; mode < 4; ++mode) {
        bool ignite = (mode & 1) != 0;
        bool recover = (mode & 2) != 0;
        CHECK(resolve_grace_game(&game, text, data, ignite, recover));
        CHECK(game.bind_animations && game.set_binding && game.find_animation);
        CHECK(!!game.ignition_request == ignite);
        CHECK(!!game.reset_character == recover && !!game.reset_magic_charges == recover);
        CHECK(!!game.restore_flasks == recover);
        CHECK(!!game.resolve == (ignite || recover));
        if (game.resolve) {
            CHECK(game.grace_update_return && game.game_mode && game.world_chr_man);
            CHECK(game.player_position && game.asset_transform && game.asset_loaded);
            CHECK(game.local_player_offset && game.local_player_offset % sizeof(void *) == 0);
        }
    }
    // With missing globals only manual discovery may keep the animation hooks.
    image_section_t missing = {0};
    CHECK(resolve_grace_game(&game, text, missing, false, true));
    CHECK(game.bind_animations && game.set_binding && game.find_animation);
    CHECK(!game.resolve && !game.reset_character && !game.reset_magic_charges && !game.restore_flasks);
    CHECK(!resolve_grace_game(&game, text, missing, true, true));
    CHECK(!game.resolve && !game.ignition_request && !game.bind_animations && !game.set_binding);
    return 0;
}

int wmain(int argc, wchar_t **argv) {
    CHECK(!test_recovery());
    wchar_t temp[MAX_PATH], path[MAX_PATH];
    DWORD length = GetTempPathW(ARRAYSIZE(temp), temp);
    CHECK(length && length < ARRAYSIZE(temp));
    CHECK(GetTempFileNameW(temp, L"ng", 0, path));
    int result = test_config(path);
    CHECK(DeleteFileW(path));
    CHECK(result == 0);

    grace_game_t game;
    CHECK(!resolve_grace_game(&game, (image_section_t){0}, (image_section_t){0}, true, true));
    CHECK(!game.resolve && !game.bind_animations && !game.set_binding);

    int32_t set[43];
    memset(set, -1, sizeof(set));
    set[0] = 883;
    CHECK(!has_grace_animations(NULL, lookup));
    CHECK(!has_grace_animations(set, lookup));
    _Alignas(2) char discovery[] = "a000_068000";
    grace_clip_t touch = {.animation_name = (uintptr_t)discovery, .mode = CLIP_SINGLE_PLAY};
    CHECK(grace_binding(&touch, 883, set, lookup) == 883);
    CHECK(touch.enforced_duration > 0.0f && touch.enforced_duration < 0.004f);

    static const struct {
        int16_t start, loop, end;
        char group;
    } rests[] = {
        {886, 887, 888, '1'}, {889, 890, 891, '2'}, {897, 898, 899, '4'},
        {655, 661, 674, '1'}, {712, 719, 725, '2'}, {733, 734, 740, '4'},
    };
    _Alignas(2) char name[] = "a000_068010";
    for (size_t i = 0; i < ARRAYSIZE(rests); ++i) {
        name[9] = rests[i].group;
        int start = (name[9] - '0') * 10;
        set[start] = rests[i].start;
        set[start + 1] = rests[i].loop;
        set[start + 2] = rests[i].end;
        CHECK(has_grace_animations(set, lookup));
        for (int phase = 0; phase < 3; ++phase) {
            name[10] = (char)('0' + phase);
            grace_clip_t clip = {
                .animation_name = (uintptr_t)name | 1,
                .mode = phase == 1 ? CLIP_LOOPING : CLIP_SINGLE_PLAY,
            };
            int16_t binding = (int16_t)set[start + phase];
            int16_t result = grace_binding(&clip, binding, set, lookup);
            if (phase == 1) {
                CHECK(result == rests[i].end);
                CHECK(clip.mode == CLIP_USER_CONTROLLED && clip.time_fraction == 1.0f);
                CHECK(clip.enforced_duration == 0.0f);
                CHECK(grace_binding(&clip, binding, set, lookup) == result);
            } else {
                CHECK(result == binding && clip.mode == CLIP_SINGLE_PLAY);
                CHECK(clip.enforced_duration > 0.0f && clip.enforced_duration < 0.004f);
            }
        }
    }

    // Missing or invalid stand-up bindings leave the original loop intact.
    name[9] = '1';
    name[10] = '1';
    grace_clip_t loop = {.animation_name = (uintptr_t)name, .mode = CLIP_LOOPING};
    CHECK(grace_binding(&loop, 661, NULL, lookup) == 661);
    const int32_t invalid[] = {-1, 661, INT16_MAX + 1};
    for (size_t i = 0; i < ARRAYSIZE(invalid); ++i) {
        set[12] = invalid[i];
        CHECK(!has_grace_animations(set, lookup));
        CHECK(grace_binding(&loop, 661, set, lookup) == 661);
        CHECK(loop.mode == CLIP_LOOPING && loop.time_fraction == 0.0f);
    }
    set[10] = 886;
    set[11] = 887;
    set[12] = 888;

    // Dialogue, level-up, other clips, and mismatched animation sets pass through.
    static const struct {
        _Alignas(2) char name[14];
        int16_t binding;
        uint8_t mode;
    } native[] = {
        {"a000_068001", 884, CLIP_SINGLE_PLAY}, {"a000_068002", 885, CLIP_SINGLE_PLAY},
        {"a000_068000", 886, CLIP_SINGLE_PLAY}, {"a000_068000", 883, CLIP_LOOPING},
        {"a000_068201", 887, CLIP_LOOPING}, {"a000_068210", 886, CLIP_SINGLE_PLAY},
        {"a000_068023", 892, CLIP_SINGLE_PLAY}, {"a000_068041x", 898, CLIP_LOOPING},
        {"a000_068011", 890, CLIP_LOOPING}, {"a000_068011", -1, CLIP_LOOPING},
        {"a000_068011", 887, CLIP_SINGLE_PLAY}, {"a000_068010", 886, CLIP_LOOPING},
        {"a000_068011", 887, CLIP_USER_CONTROLLED}, {"a000_068011", 4196, CLIP_LOOPING},
        {"a000_0680", 883, CLIP_SINGLE_PLAY}, {"a000_06801", 886, CLIP_SINGLE_PLAY},
        {"a000_068031", 887, CLIP_LOOPING}, {"a000_0680/1", 887, CLIP_LOOPING},
        {"", 893, CLIP_LOOPING}, {"", 887, CLIP_LOOPING},
    };
    for (size_t i = 0; i < sizeof(native) / sizeof(native[0]); ++i) {
        grace_clip_t clip = {
            .animation_name = native[i].name[0] ? (uintptr_t)native[i].name : 0,
            .time_fraction = 0.5f,
            .mode = native[i].mode,
        };
        grace_clip_t before = clip;
        CHECK(grace_binding(&clip, native[i].binding, set, lookup) == native[i].binding);
        CHECK(memcmp(&clip, &before, sizeof(clip)) == 0);
    }
    return test_game_images(argc, argv, test_image);
}
