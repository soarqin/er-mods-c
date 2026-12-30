// Run the production command recorder on WARP, independent of the game.
#include "../src/mods/er_overlay/src/render.c"
#include <dxgi1_4.h>
#include <stdio.h>
uintptr_t base;
LONG stop_requested;
unsigned stop_key;
wchar_t font_face[LF_FACESIZE] = L"Segoe UI";
float font_size = 20;
Addresses scene;
#define REQUIRE(x)                                                                                                             \
    do {                                                                                                                       \
        if (!(x)) {                                                                                                            \
            fprintf(stderr, "Failed at %d: %s\n", __LINE__, #x);                                                               \
            exit(1);                                                                                                           \
        }                                                                                                                      \
    } while (0)
#define OK(x) REQUIRE(SUCCEEDED(x))

static er_bytes test_atlas;
static DXGI_FORMAT convert_format(uint32_t code) {
    return (DXGI_FORMAT)code;
}
void draw_clients(er_layer layer, float w, float h) {
    if (test_atlas.size) {
        er_texture *atlas = dds(test_atlas);
        REQUIRE(atlas);
        retire(atlas);
        test_atlas.size = 0;
    }
    uint8_t bad_dds[140] = {'D', 'D', 'S', ' '};
    bad_dds[4] = 124;
    bad_dds[12] = 4;
    bad_dds[16] = 4;
    bad_dds[76] = 32;
    memcpy(bad_dds + 84, "DXT1", 4);
    REQUIRE(!dds((er_bytes){bad_dds, sizeof bad_dds})); // missing DDPF_FOURCC
    bad_dds[80] = 4;
    memcpy(bad_dds + 84, "DX10", 4);
    REQUIRE(!dds((er_bytes){bad_dds, sizeof bad_dds})); // truncated DX10 header
    quad(NULL, NULL);
    REQUIRE(begin_panel((er_box){0, 0, 64, 64, 32}));
    uint32_t pixels[4] = {0xff00ff00, 0xff00ff00, 0xff00ff00, 0xff00ff00};
    er_texture *t = rgba(pixels, 2, 2);
    REQUIRE(t);
    er_quad q = {0, 0, 64, 0, 0, 64, 0, 0, 1, 1, UINT_MAX};
    quad(&q, t);
    retire((er_texture *)((uintptr_t)t + 1));
    REQUIRE(valid_texture(t));
    quad(&q, t);
    retire(t);
    end_panel(.5f, 0, 0);
}
static void verify(ID3D12Device *d, ID3D12CommandQueue *queue, er_layer layer) {
    ID3D12Resource *target = NULL, *readback = NULL;
    ID3D12DescriptorHeap *heap = NULL;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1};
    OK(CALL(d, CreateDescriptorHeap, &hd, &IID_ID3D12DescriptorHeap, (void **)&heap));
    D3D12_CPU_DESCRIPTOR_HANDLE handle;
    CALL(heap, GetCPUDescriptorHandleForHeapStart, &handle);
    D3D12_RESOURCE_DESC tex = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                               .Width = 64,
                               .Height = 64,
                               .DepthOrArraySize = 1,
                               .MipLevels = 1,
                               .Format = RGBA8,
                               .SampleDesc = {1},
                               .Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    REQUIRE(resource(&tex, false, D3D12_RESOURCE_STATE_RENDER_TARGET, &target));
    CALL(d, CreateRenderTargetView, target, NULL, handle);
    D3D12_RESOURCE_DESC buf = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                               .Width = 64 * 64 * 4,
                               .Height = 1,
                               .DepthOrArraySize = 1,
                               .MipLevels = 1,
                               .SampleDesc = {1},
                               .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    D3D12_HEAP_PROPERTIES props = {.Type = D3D12_HEAP_TYPE_READBACK};
    OK(CALL(d, CreateCommittedResource, &props, 0, &buf, D3D12_RESOURCE_STATE_COPY_DEST, NULL, &IID_ID3D12Resource,
            (void **)&readback));
    ID3D12CommandAllocator *a = NULL;
    ID3D12GraphicsCommandList *cl = NULL;
    OK(CALL(d, CreateCommandAllocator, 0, &IID_ID3D12CommandAllocator, (void **)&a));
    OK(CALL(d, CreateCommandList, 0, 0, a, NULL, &IID_ID3D12GraphicsCommandList, (void **)&cl));
    float clear[] = {.5f, 0, 0, .5f};
    CALL(cl, ClearRenderTargetView, handle, clear, 0, NULL);
    OK(ID3D12GraphicsCommandList_Close(cl));
    ID3D12CommandList *list = (void *)cl;
    CALL(queue, ExecuteCommandLists, 1, &list);
    uint64_t expected = r.broken ? 1 : r.seq + 1;
    // Borrow the actual WARP queue, target and RTV through synthetic scene records.
    base = (uintptr_t)convert_format;
    scene = (Addresses){.renderViewVtable = 1, .textureVtable = 2, .viewportOffset = 8, .renderPostOffset = 8};
    uintptr_t texture[5] = {base + 2, 0, 0, 0, (uintptr_t)target};
    uintptr_t view[] = {base + 1, (uintptr_t)texture, handle.ptr, RGBA8};
    uintptr_t pointer = (uintptr_t)view, post[16] = {0}, swap[15] = {0};
    post[15] = (uintptr_t)&pointer;
    swap[1] = (uintptr_t)post;
    swap[14] = (uintptr_t)view;
    uintptr_t system = (uintptr_t)swap, backend = (uintptr_t)queue, environment = (uintptr_t)&backend;
    struct {
        uintptr_t env;
        D3D12_VIEWPORT vp;
    } context = {(uintptr_t)&environment, {0, 0, 64, 64, 0, 1}};
    render_scene((uintptr_t)&context, (uintptr_t)&system, layer, expected);
    REQUIRE(!r.broken && r.seq == expected);
    OK(CALL(cl, Reset, a, NULL));
    D3D12_RESOURCE_BARRIER barrier_desc = {
        .Transition = {target, 0, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_COPY_SOURCE}};
    CALL(cl, ResourceBarrier, 1, &barrier_desc);
    D3D12_TEXTURE_COPY_LOCATION src = {.pResource = target}, dest = {.pResource = readback,
                                                                     .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT,
                                                                     .PlacedFootprint = {.Footprint = {RGBA8, 64, 64, 1, 256}}};
    CALL(cl, CopyTextureRegion, &dest, 0, 0, 0, &src, NULL);
    OK(ID3D12GraphicsCommandList_Close(cl));
    CALL(queue, ExecuteCommandLists, 1, &list);
    OK(CALL(queue, Signal, r.fence, ++r.seq));
    OK(CALL(r.fence, SetEventOnCompletion, r.seq, NULL));
    uint8_t *pixels;
    OK(CALL(readback, Map, 0, NULL, (void **)&pixels));
    uint8_t *center = pixels + (32 * 64 + 32) * 4;
    printf("Layer %d center %d %d %d %d\n", layer, center[0], center[1], center[2], center[3]);
    REQUIRE(abs(pixels[0] - 128) <= 1 && pixels[1] == 0);
    if (layer == ER_BELOW_UI)
        REQUIRE(abs(center[0] - 128) <= 1 && abs(center[1] - 64) <= 1 && abs(center[3] - 64) <= 1);
    else
        REQUIRE(abs(center[0] - 64) <= 1 && abs(center[1] - 128) <= 1 && abs(center[3] - 192) <= 1);
    CALL(readback, Unmap, 0, NULL);
    DROP(a);
    DROP(cl);
    DROP(readback);
    DROP(target);
    DROP(heap);
}
int main(int argc, char **argv) {
    if (argc == 2) {
        FILE *f = fopen(argv[1], "rb");
        REQUIRE(f);
        fseek(f, 0, SEEK_END);
        size_t size = ftell(f);
        rewind(f);
        uint8_t *p = malloc(size);
        REQUIRE(p && fread(p, 1, size, f) == size);
        fclose(f);
        test_atlas = (er_bytes){p, size};
    }
    IDXGIFactory4 *factory = NULL;
    IDXGIAdapter *adapter = NULL;
    ID3D12Device *d = NULL;
    ID3D12CommandQueue *queue = NULL;
    OK(CreateDXGIFactory1(&IID_IDXGIFactory4, (void **)&factory));
    OK(CALL(factory, EnumWarpAdapter, &IID_IDXGIAdapter, (void **)&adapter));
    OK(D3D12CreateDevice((IUnknown *)adapter, D3D_FEATURE_LEVEL_11_0, &IID_ID3D12Device, (void **)&d));
    D3D12_COMMAND_QUEUE_DESC desc = {0};
    OK(CALL(d, CreateCommandQueue, &desc, &IID_ID3D12CommandQueue, (void **)&queue));
    REQUIRE(init(d, queue));
    for (int i = 0; i < 8; i++)
        verify(d, queue, i % 2 ? ER_BELOW_UI : ER_ABOVE_UI);
    uint64_t prior = generation();
    r.broken = true;
    ++r.seq; // Model a submission whose fence signal failed.
    verify(d, queue, ER_BELOW_UI);
    REQUIRE(generation() != prior);
    destroy_renderer();
    DROP(queue);
    DROP(d);
    DROP(adapter);
    DROP(factory);
    free((void *)test_atlas.data);
    return 0;
}
