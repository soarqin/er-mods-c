// Exercise the real file completion and tile selection paths with in-memory game containers.
#include "../src/mods/er_overlay/src/files.c"
#include "map.h"
#include <stdarg.h>
uintptr_t base;
GameBindings game = {.submit = 1};
static bool running = true;
bool frames_running(void) { return running; }
void diagnostic(const char *fmt, ...) {
}
#define CHECK(x)                                                                                                               \
    do {                                                                                                                       \
        if (!(x)) {                                                                                                            \
            fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                                                             \
            exit(1);                                                                                                           \
        }                                                                                                                      \
    } while (0)
static uint8_t index_data[512], mask_data[512], tpf[256];
static unsigned uploads, draws;
static wchar_t last_path[256];
static void put(uint8_t *p, uint32_t value) {
    memcpy(p, &value, 4);
}
static void container(uint8_t *p, const char *magic, const wchar_t *name, const char *contents) {
    memcpy(p, magic, 4);
    put(p + 12, 1);
    put(p + 16, 64);
    put(p + 32, 36);
    put(p + 72, (uint32_t)strlen(contents));
    put(p + 80, (uint32_t)strlen(contents));
    put(p + 88, 256);
    put(p + 96, 100);
    wcscpy((wchar_t *)(p + 100), name);
    strcpy((char *)p + 256, contents);
}
static er_file *take_request(const wchar_t *path, bool compressed, const wchar_t *const *names, size_t count) {
    er_file *f = request(path, compressed, names, count);
    CHECK(f && inbox == f);
    inbox = f->next;
    return f;
}
static er_file *fake_request(const wchar_t *path, bool compressed, const wchar_t *const *names, size_t count) {
    er_file *f = take_request(path, compressed, names, count);
    bool ok = false;
    if (wcsstr(path, L".tpfbhd")) {
        CHECK(!compressed);
        ok = extract(f, index_data, sizeof index_data);
    } else if (wcsstr(path, L".mtmskbnd")) {
        CHECK(compressed);
        ok = extract(f, mask_data, sizeof mask_data);
    } else if (wcsstr(path, L"menutpfbnd:")) {
        CHECK(compressed);
        wcscpy(last_path, f->path);
        ok = extract(f, tpf, sizeof tpf);
    }
    finish_file(f, ok ? 1 : -1);
    return f;
}
static er_texture *upload(er_bytes bytes) {
    CHECK(bytes.size == 148 && !memcmp(bytes.data, "DDS ", 4));
    uploads++;
    return (void *)1;
}
static void draw(const er_quad *q, er_texture *t) {
    CHECK(t == (void *)1);
    draws++;
}
static uint64_t device(void) {
    return 1;
}
static void drop(er_texture *t) {
}
static const er_overlay_api_t mock = {.request = fake_request,
                                      .release = release_file,
                                      .poll = poll,
                                      .dds = upload,
                                      .quad = draw,
                                      .generation = device,
                                      .retire = drop};
const er_overlay_api_t *api = &mock;
int main(int argc, char **argv) {
    container(index_data, "BHF4", L"menu\\MENU_MapTile_M10_L0_03_07_0000000F.tpf.dcx", "");
    container(mask_data, "BND4", L"MENU_MapTile_M10.xml",
              "<MapTileMaskList><Entry id=\"307\" mask=\"15\" exists=\"1\"/></MapTileMaskList>");
    memcpy(tpf, "TPF\0", 4);
    put(tpf + 8, 1);
    tpf[13] = 3;
    put(tpf + 16, 80);
    put(tpf + 20, 148);
    put(tpf + 28, 48);
    wcscpy((wchar_t *)(tpf + 48), L"DDS1");
    memcpy(tpf + 80, "DDS ", 4);
    const wchar_t *parts[] = {L"missing", L"DDS1"};
    er_bytes bytes;
    er_file *file = take_request(L"menu:/FILE", true, parts, 2);
    CHECK(file && !wcscmp(file->path, L"menu:/file"));
    CHECK(!poll(file, 0, &bytes));
    finish_file(file, extract(file, tpf, sizeof tpf) ? 1 : -1);
    CHECK(poll(file, 0, &bytes) < 0 && poll(file, 1, &bytes) == 1 && bytes.size == 148);
    release_file(file);
    CHECK(!active);
    for (int i = 0; i < 128; i++) {
        file = request(L"menu:/cancel", false, NULL, 0);
        CHECK(file);
        release_file(file);
    }
    CHECK(!request(L"menu:/overflow", false, NULL, 0));
    pump_files();
    CHECK(!active);
    update_resources();
    CHECK(terrain_ready());
    prepare();
    er_quad q = {0};
    draw_tile(2, 3, 7, 0, q);
    CHECK(!*last_path);
    draw_tile(2, 3, 7, UINT32_MAX, q);
    CHECK(!wcscmp(last_path, L"menutpfbnd:/71_maptile/menu_maptile_m10_l0_03_07_0000000f.tpf.dcx"));
    finish();
    prepare();
    draw_tile(2, 3, 7, 15, q);
    finish();
    prepare();
    draw_tile(2, 3, 7, 15, q);
    finish();
    CHECK(uploads == 1 && draws == 2);
    if (argc == 2) {
        FILE *fp = fopen(argv[1], "rb");
        CHECK(fp);
        fseek(fp, 0, SEEK_END);
        size_t n = ftell(fp);
        rewind(fp);
        uint8_t *buffer = malloc(n);
        CHECK(buffer && fread(buffer, 1, n, fp) == n);
        fclose(fp);
        const wchar_t *atlas = L"SB_MapCursor";
        er_file *images = take_request(L"menu:/hi/01_common.tpf.dcx", true, &atlas, 1);
        CHECK(images);
        finish_file(images, extract(images, buffer, n) ? 1 : -1);
        free(buffer);
        CHECK(poll(images, 0, &bytes) == 1 && bytes.size >= 128 && !memcmp(bytes.data, "DDS ", 4));
        printf("Atlas %u x %u, %zu bytes\n", read_u32(bytes.data + 16), read_u32(bytes.data + 12), bytes.size);
        release_file(images);
    }
    CHECK(!active);
    file = request(L"menu:/queued", false, NULL, 0);
    CHECK(file);
    pump_files();
    er_file *inflight = take_request(L"menu:/submitted", false, NULL, 0);
    release_file(inflight);
    running = false;
    pump_files();
    pump_files();
    CHECK(active == 2 && poll(file, 0, &bytes) == -1 && !bytes.data && !bytes.size);
    CHECK(!request(L"menu:/closed", false, NULL, 0));
    release_file(file);
    complete(0, inflight, NULL, 0);
    CHECK(!active);
    return 0;
}
