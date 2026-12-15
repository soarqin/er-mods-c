#include <mods/nightreign_graces/rest.h>

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

static int calls;

static void capture(grace_clip_t *clip, void *context) {
    ++calls;
    *(grace_clip_t *)context = *clip;
}

int main(void) {
    static const struct {
        int16_t binding;
        char group;
    } rests[] = {{887, '1'}, {890, '2'}, {898, '4'}};
    _Alignas(2) char name[] = "a000_068010";
    grace_clip_t seen;
    for (size_t i = 0; i < sizeof(rests) / sizeof(rests[0]); ++i) {
        name[9] = rests[i].group;
        for (int phase = 0; phase < 3; ++phase) {
            name[10] = (char)('0' + phase);
            grace_clip_t clip = {
                .animation_name = (uintptr_t)name | 1,
                .mode = phase == 1 ? CLIP_LOOPING : CLIP_SINGLE_PLAY,
                .binding = (int16_t)(rests[i].binding + phase - 1),
            };
            int16_t binding = clip.binding;
            calls = 0;
            activate_grace_clip(&clip, &seen, capture);
            CHECK(calls == 1 && clip.binding == binding);
            CHECK(seen.animation_name == clip.animation_name);
            if (phase == 1) {
                CHECK(seen.binding == binding + 1);
                CHECK(seen.mode == CLIP_USER_CONTROLLED && seen.time_fraction == 1.0f);
                CHECK(seen.enforced_duration == 0.0f);
                // Reusing the same instance must still resolve the standing pose.
                activate_grace_clip(&clip, &seen, capture);
                CHECK(calls == 2 && clip.binding == binding && seen.binding == binding + 1);
            } else {
                CHECK(seen.binding == binding && seen.mode == CLIP_SINGLE_PLAY);
                CHECK(seen.enforced_duration > 0.0f && seen.enforced_duration < 0.004f);
            }
        }
    }

    // Dialogue, level-up, other clips, and mismatched animation sets pass through.
    static const struct {
        _Alignas(2) char name[14];
        int16_t binding;
        uint8_t mode;
    } native[] = {
        {"a000_068201", 887, CLIP_LOOPING}, {"a000_068210", 886, CLIP_SINGLE_PLAY},
        {"a000_068023", 892, CLIP_SINGLE_PLAY}, {"a000_068041x", 898, CLIP_LOOPING},
        {"a000_068011", 890, CLIP_LOOPING}, {"a000_068011", -1, CLIP_LOOPING},
        {"a000_068011", 887, CLIP_SINGLE_PLAY}, {"a000_068010", 886, CLIP_LOOPING},
        {"a000_068011", 887, CLIP_USER_CONTROLLED}, {"a000_068011", 4196, CLIP_LOOPING},
        {"", 893, CLIP_LOOPING}, {"", 887, CLIP_LOOPING},
    };
    for (size_t i = 0; i < sizeof(native) / sizeof(native[0]); ++i) {
        grace_clip_t clip = {
            .animation_name = native[i].name[0] ? (uintptr_t)native[i].name : 0,
            .time_fraction = 0.5f,
            .mode = native[i].mode,
            .binding = native[i].binding,
        };
        grace_clip_t before = clip;
        calls = 0;
        activate_grace_clip(&clip, &seen, capture);
        CHECK(calls == 1 && memcmp(&seen, &before, sizeof(seen)) == 0);
        CHECK(memcmp(&clip, &before, sizeof(clip)) == 0);
    }
    return 0;
}
