#include "internal.h"
#include <initguid.h>
#include <d3d12.h>
#include <string.h>
#include "vs.h"
#include "ps.h"

#define CALL(o, fn, ...) (o)->lpVtbl->fn((o), __VA_ARGS__)
#define DROP(o)                                                                                                                \
    do {                                                                                                                       \
        if (o) {                                                                                                               \
            (o)->lpVtbl->Release(o);                                                                                           \
            (o) = NULL;                                                                                                        \
        }                                                                                                                      \
    } while (0)
#define RGBA8 DXGI_FORMAT_R8G8B8A8_UNORM
enum { SLOTS = 1024, FRAMES = 6 };
struct er_texture {
    ID3D12Resource *resource, *staging;
    uint64_t uploaded, last;
    bool retired;
};
static struct {
    ID3D12Device *device;
    ID3D12CommandQueue *queue;
    ID3D12Fence *fence;
    ID3D12CommandAllocator *alloc[FRAMES];
    ID3D12GraphicsCommandList *list;
    ID3D12DescriptorHeap *heap, *rtv;
    ID3D12RootSignature *root;
    ID3D12PipelineState *pipeline[2][2];
    D3D12_CPU_DESCRIPTOR_HANDLE cpu, rt;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu;
    unsigned step, rt_step;
    er_texture textures[SLOTS];
    uint64_t seq, surface_used;
    bool broken, dirty, panel;
    er_texture *surface;
    unsigned sw, sh;
    er_box box;
    D3D12_CPU_DESCRIPTOR_HANDLE target;
    D3D12_VIEWPORT screen;
    er_layer layer;
    DXGI_FORMAT format;
    float w, h;
} r;
static uint64_t epoch;
static SRWLOCK lock = SRWLOCK_INIT;
uint64_t generation(void) {
    return epoch;
}

static bool destroy_renderer(void) {
    if (r.fence && ID3D12Fence_GetCompletedValue(r.fence) < r.seq) {
        // A failed queue signal leaves submitted work without a completion point.
        if ((r.broken && FAILED(CALL(r.queue, Signal, r.fence, r.seq))) ||
            FAILED(ID3D12Fence_SetEventOnCompletion(r.fence, r.seq, NULL))) {
            if (SUCCEEDED(ID3D12Device_GetDeviceRemovedReason(r.device))) return false;
        }
    }
    for (int i = 0; i < SLOTS; i++) {
        DROP(r.textures[i].resource);
        DROP(r.textures[i].staging);
    }
    for (int i = 0; i < FRAMES; i++)
        DROP(r.alloc[i]);
    for (int i = 0; i < 2; i++)
        for (int j = 0; j < 2; j++)
            DROP(r.pipeline[i][j]);
    DROP(r.list);
    DROP(r.fence);
    DROP(r.heap);
    DROP(r.rtv);
    DROP(r.root);
    DROP(r.queue);
    DROP(r.device);
    memset(&r, 0, sizeof r);
    return true;
}
static bool pipelines(void) {
    D3D12_DESCRIPTOR_RANGE range = {D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1};
    D3D12_ROOT_PARAMETER param[2] = {0};
    param[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    param[0].Constants.Num32BitValues = 29;
    param[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    param[1].DescriptorTable = (D3D12_ROOT_DESCRIPTOR_TABLE){1, &range};
    param[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    D3D12_STATIC_SAMPLER_DESC sampler = {.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR,
                                         .AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                         .AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                         .AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP,
                                         .MaxAnisotropy = 1,
                                         .ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS,
                                         .MaxLOD = D3D12_FLOAT32_MAX,
                                         .ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL};
    D3D12_ROOT_SIGNATURE_DESC desc = {2, param, 1, &sampler};
    ID3DBlob *blob = NULL;
    if (FAILED(D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &blob, NULL))) return false;
    HRESULT hr = CALL(r.device, CreateRootSignature, 0, blob->lpVtbl->GetBufferPointer(blob), blob->lpVtbl->GetBufferSize(blob),
                      &IID_ID3D12RootSignature, (void **)&r.root);
    DROP(blob);
    if (FAILED(hr)) return false;
    D3D12_GRAPHICS_PIPELINE_STATE_DESC p = {
        .pRootSignature = r.root,
        .VS = {shader_vs, sizeof shader_vs},
        .PS = {shader_ps, sizeof shader_ps},
        .SampleMask = UINT_MAX,
        .RasterizerState = {.FillMode = D3D12_FILL_MODE_SOLID, .CullMode = D3D12_CULL_MODE_NONE, .DepthClipEnable = TRUE},
        .PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE,
        .NumRenderTargets = 1,
        .SampleDesc = {1, 0}};
    for (int below = 0; below < 2; below++)
        for (int ten = 0; ten < 2; ten++) {
            // Native UI stores remaining transmittance in destination alpha.
            p.BlendState.RenderTarget[0] = (D3D12_RENDER_TARGET_BLEND_DESC){TRUE,
                                                                            FALSE,
                                                                            below ? D3D12_BLEND_DEST_ALPHA : D3D12_BLEND_ONE,
                                                                            below ? D3D12_BLEND_ONE : D3D12_BLEND_INV_SRC_ALPHA,
                                                                            D3D12_BLEND_OP_ADD,
                                                                            below ? D3D12_BLEND_ZERO : D3D12_BLEND_ONE,
                                                                            D3D12_BLEND_INV_SRC_ALPHA,
                                                                            D3D12_BLEND_OP_ADD,
                                                                            D3D12_LOGIC_OP_NOOP,
                                                                            D3D12_COLOR_WRITE_ENABLE_ALL};
            p.RTVFormats[0] = ten ? DXGI_FORMAT_R10G10B10A2_UNORM : RGBA8;
            if (FAILED(CALL(r.device, CreateGraphicsPipelineState, &p, &IID_ID3D12PipelineState,
                            (void **)&r.pipeline[below][ten])))
                return false;
        }
    return true;
}
static bool init(ID3D12Device *d, ID3D12CommandQueue *q) {
    r.device = d;
    r.queue = q;
    ID3D12Device_AddRef(d);
    ID3D12CommandQueue_AddRef(q);
    if (!pipelines() || FAILED(CALL(d, CreateFence, 0, 0, &IID_ID3D12Fence, (void **)&r.fence))) return false;
    for (int i = 0; i < FRAMES; i++)
        if (FAILED(CALL(d, CreateCommandAllocator, 0, &IID_ID3D12CommandAllocator, (void **)&r.alloc[i]))) return false;
    if (FAILED(CALL(d, CreateCommandList, 0, 0, r.alloc[0], NULL, &IID_ID3D12GraphicsCommandList, (void **)&r.list)) ||
        FAILED(ID3D12GraphicsCommandList_Close(r.list)))
        return false;
    D3D12_DESCRIPTOR_HEAP_DESC hd = {D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, SLOTS, D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE};
    if (FAILED(CALL(d, CreateDescriptorHeap, &hd, &IID_ID3D12DescriptorHeap, (void **)&r.heap))) return false;
    r.step = CALL(d, GetDescriptorHandleIncrementSize, hd.Type);
    CALL(r.heap, GetCPUDescriptorHandleForHeapStart, &r.cpu);
    CALL(r.heap, GetGPUDescriptorHandleForHeapStart, &r.gpu);
    hd.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    hd.Flags = 0;
    if (FAILED(CALL(d, CreateDescriptorHeap, &hd, &IID_ID3D12DescriptorHeap, (void **)&r.rtv))) return false;
    r.rt_step = CALL(d, GetDescriptorHandleIncrementSize, hd.Type);
    CALL(r.rtv, GetCPUDescriptorHandleForHeapStart, &r.rt);
    D3D12_SHADER_RESOURCE_VIEW_DESC null_view = {.Format = RGBA8,
                                                 .ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D,
                                                 .Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING,
                                                 .Texture2D = {.MipLevels = 1}};
    CALL(d, CreateShaderResourceView, NULL, &null_view, r.cpu);
    epoch++;
    return true;
}
static void barrier(er_texture *t, D3D12_RESOURCE_STATES a, D3D12_RESOURCE_STATES b) {
    D3D12_RESOURCE_BARRIER x = {.Transition = {t->resource, D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, a, b}};
    CALL(r.list, ResourceBarrier, 1, &x);
    r.dirty = true;
    t->last = r.seq + 1;
}
static bool resource(D3D12_RESOURCE_DESC *desc, bool upload, D3D12_RESOURCE_STATES state, ID3D12Resource **out) {
    D3D12_HEAP_PROPERTIES hp = {
        .Type = upload ? D3D12_HEAP_TYPE_UPLOAD : D3D12_HEAP_TYPE_DEFAULT, .CreationNodeMask = 1, .VisibleNodeMask = 1};
    return SUCCEEDED(CALL(r.device, CreateCommittedResource, &hp, 0, desc, state, NULL, &IID_ID3D12Resource, (void **)out));
}
static er_texture *make_texture(unsigned w, unsigned h, DXGI_FORMAT fmt, const uint8_t *pixels, unsigned pitch, unsigned rows) {
    if (!w || !h || w > 16384 || h > 16384) return NULL;
    unsigned i = 1;
    while (i < SLOTS && r.textures[i].resource)
        i++;
    if (i == SLOTS) return NULL;
    er_texture *t = &r.textures[i];
    D3D12_RESOURCE_DESC desc = {.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D,
                                .Width = w,
                                .Height = h,
                                .DepthOrArraySize = 1,
                                .MipLevels = 1,
                                .Format = fmt,
                                .SampleDesc = {1},
                                .Flags = pixels ? 0 : D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET};
    if (!resource(&desc, false, pixels ? D3D12_RESOURCE_STATE_COPY_DEST : D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,
                  &t->resource))
        return NULL;
    D3D12_CPU_DESCRIPTOR_HANDLE cpu = {r.cpu.ptr + i * r.step};
    CALL(r.device, CreateShaderResourceView, t->resource, NULL, cpu);
    if (!pixels) {
        D3D12_CPU_DESCRIPTOR_HANDLE dst = {r.rt.ptr + i * r.rt_step};
        CALL(r.device, CreateRenderTargetView, t->resource, NULL, dst);
        return t;
    }
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT layout;
    UINT num;
    UINT64 bytes, total;
    CALL(r.device, GetCopyableFootprints, &desc, 0, 1, 0, &layout, &num, &bytes, &total);
    D3D12_RESOURCE_DESC buffer = {.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER,
                                  .Width = total,
                                  .Height = 1,
                                  .DepthOrArraySize = 1,
                                  .MipLevels = 1,
                                  .SampleDesc = {1},
                                  .Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR};
    uint8_t *dst;
    D3D12_RANGE empty = {0};
    if (bytes != pitch || rows != num || !resource(&buffer, true, D3D12_RESOURCE_STATE_GENERIC_READ, &t->staging) ||
        FAILED(CALL(t->staging, Map, 0, &empty, (void **)&dst))) {
        DROP(t->staging);
        DROP(t->resource);
        return NULL;
    }
    for (unsigned y = 0; y < num; y++)
        memcpy(dst + (size_t)y * layout.Footprint.RowPitch, pixels + (size_t)y * pitch, pitch);
    CALL(t->staging, Unmap, 0, NULL);
    D3D12_TEXTURE_COPY_LOCATION src = {
        .pResource = t->staging, .Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT, .PlacedFootprint = layout};
    D3D12_TEXTURE_COPY_LOCATION target = {.pResource = t->resource, .Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    CALL(r.list, CopyTextureRegion, &target, 0, 0, 0, &src, NULL);
    barrier(t, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    t->uploaded = t->last;
    return t;
}
er_texture *rgba(const void *p, unsigned w, unsigned h) {
    return p ? make_texture(w, h, RGBA8, p, 4 * w, h) : NULL;
}
er_texture *dds(er_bytes b) {
    uint32_t a[37] = {0};
    if (!b.data || b.size < 128 || memcmp(b.data, "DDS ", 4)) return NULL;
    memcpy(a, b.data, b.size >= 148 ? 148 : 128);
    unsigned w = a[4], h = a[3], fmt = 0, off = 128;
    if (a[1] != 124 || a[19] != 32 || !(a[20] & 4) || a[6] > 1 || a[28] || !w || !h || w > 16384 || h > 16384) return NULL;
    switch (a[21]) {
    case 0x30315844:
        if (b.size < 148 || a[33] != 3 || (a[34] & 4) || a[35] != 1) return NULL;
        fmt = a[32];
        off = 148;
        break;
    case 0x31545844:
        fmt = DXGI_FORMAT_BC1_UNORM;
        break;
    case 0x33545844:
        fmt = DXGI_FORMAT_BC2_UNORM;
        break;
    case 0x35545844:
        fmt = DXGI_FORMAT_BC3_UNORM;
        break;
    default:
        return NULL;
    }
    unsigned block;
    switch (fmt) {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        block = 0;
        break;
    case DXGI_FORMAT_BC1_UNORM:
    case DXGI_FORMAT_BC1_UNORM_SRGB:
        block = 8;
        break;
    case DXGI_FORMAT_BC2_UNORM:
    case DXGI_FORMAT_BC2_UNORM_SRGB:
    case DXGI_FORMAT_BC3_UNORM:
    case DXGI_FORMAT_BC3_UNORM_SRGB:
    case DXGI_FORMAT_BC7_UNORM:
    case DXGI_FORMAT_BC7_UNORM_SRGB:
        block = 16;
        break;
    default:
        return NULL;
    }
    // The panel draws at one selected map level. Keep only the top mip resident.
    unsigned pitch = block ? ((w + 3) / 4) * block : w * 4, rows = block ? (h + 3) / 4 : h;
    if (b.size < off + (size_t)pitch * rows) return NULL;
    return make_texture(w, h, fmt, b.data + off, pitch, rows);
}
static bool valid_texture(const er_texture *t) {
    uintptr_t offset = (uintptr_t)t - (uintptr_t)r.textures;
    return offset >= sizeof *t && offset < sizeof r.textures && !(offset % sizeof *t) && t->resource && !t->retired;
}
void retire(er_texture *t) {
    if (valid_texture(t)) t->retired = true;
}

static void bind(D3D12_CPU_DESCRIPTOR_HANDLE target, float w, float h, bool panel) {
    r.w = w;
    r.h = h;
    D3D12_VIEWPORT vp = {0, 0, w, h, 0, 1};
    D3D12_RECT rect = {0, 0, (LONG)w, (LONG)h};
    CALL(r.list, SetPipelineState, r.pipeline[!panel && r.layer == ER_BELOW_UI][!panel && r.format != RGBA8]);
    CALL(r.list, RSSetViewports, 1, &vp);
    CALL(r.list, RSSetScissorRects, 1, &rect);
    CALL(r.list, OMSetRenderTargets, 1, &target, FALSE, NULL);
}
static void emit(const er_quad *q, er_texture *t, unsigned mode, float alpha) {
    if (!q || (t && !valid_texture(t)) || !isfinite(q->x) || !isfinite(q->y) || !isfinite(q->ax) || !isfinite(q->ay) ||
        !isfinite(q->bx) || !isfinite(q->by))
        return;
    if (t) t->last = r.seq + 1;
    uint32_t c = q->color;
    struct {
        float data[20];
        float transform[8];
        uint32_t mode;
    } constants = {{q->x,
                    q->y,
                    q->ax,
                    q->ay,
                    q->bx,
                    q->by,
                    r.w,
                    r.h,
                    q->u,
                    q->v,
                    q->du,
                    q->dv,
                    (c & 255) / 255.f,
                    ((c >> 8) & 255) / 255.f,
                    ((c >> 16) & 255) / 255.f,
                    (c >> 24) / 255.f * alpha,
                    hypotf(q->ax, q->ay),
                    hypotf(q->bx, q->by),
                    q->radius,
                    q->stroke},
                   {1, 1, 1, 1},
                   mode};
    if (q->transform) memcpy(constants.transform, q->transform, sizeof constants.transform);
    D3D12_GPU_DESCRIPTOR_HANDLE gpu = {r.gpu.ptr + (t ? (t - r.textures) * r.step : 0)};
    CALL(r.list, SetGraphicsRoot32BitConstants, 0, 29, &constants, 0);
    CALL(r.list, SetGraphicsRootDescriptorTable, 1, gpu);
    CALL(r.list, DrawInstanced, 4, 1, 0, 0);
    r.dirty = true;
}
void quad(const er_quad *q, er_texture *t) {
    emit(q, t, t ? 1 : 0, 1);
}
bool begin_panel(er_box box) {
    if (r.panel || !isfinite(box.x) || !isfinite(box.y) || !isfinite(box.radius) ||
        !(box.w >= 1 && box.w <= 16384 && box.h >= 1 && box.h <= 16384))
        return false;
    unsigned w = (unsigned)box.w, h = (unsigned)box.h;
    if (!r.surface || w != r.sw || h != r.sh) {
        retire(r.surface);
        r.sw = w;
        r.sh = h;
        r.surface = make_texture(w, h, RGBA8, NULL, 0, 0);
        if (!r.surface) return false;
    }
    r.surface_used = GetTickCount64();
    r.box = box;
    r.panel = true;
    barrier(r.surface, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_RENDER_TARGET);
    D3D12_CPU_DESCRIPTOR_HANDLE handle = {r.rt.ptr + (r.surface - r.textures) * r.rt_step};
    float clear[4] = {0};
    CALL(r.list, ClearRenderTargetView, handle, clear, 0, NULL);
    bind(handle, (float)w, (float)h, true);
    return true;
}
void end_panel(float opacity, uint32_t color, float stroke) {
    if (!r.panel) return;
    r.panel = false;
    if (!isfinite(opacity) || opacity < 0)
        opacity = 0;
    else if (opacity > 1)
        opacity = 1;
    barrier(r.surface, D3D12_RESOURCE_STATE_RENDER_TARGET, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    bind(r.target, r.screen.Width, r.screen.Height, false);
    er_box b = r.box;
    er_quad q = {b.x, b.y, b.w, 0, 0, b.h, 0, 0, 1, 1, UINT32_MAX, b.radius};
    bool border = stroke > 0 && isfinite(stroke) && (color >> 24);
    er_quad edge = q;
    edge.color = color;
    edge.stroke = stroke;
    if (border && r.layer == ER_BELOW_UI) quad(&edge, NULL);
    emit(&q, r.surface, 2, opacity);
    if (border && r.layer == ER_ABOVE_UI) quad(&edge, NULL);
}

// Sample only requested keys. A chord is edge-triggered even when its
// final transition is a modifier. Multiple callbacks see the same edge.
static uint64_t input_frame;
static bool focused;
static unsigned mods;
static bool held(unsigned vk) {
    return (GetAsyncKeyState(vk) & 0x8000) != 0;
}
static void input(uint64_t frame) {
    if (input_frame == frame) return;
    input_frame = frame;
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    focused = pid == GetCurrentProcessId();
    mods = (held(VK_CONTROL) ? MOD_CONTROL : 0) | (held(VK_SHIFT) ? MOD_SHIFT : 0) | (held(VK_MENU) ? MOD_ALT : 0) |
           ((held(VK_LWIN) || held(VK_RWIN)) ? MOD_WIN : 0);
}
bool key(unsigned chord, bool edge) {
    static struct {
        uint64_t frame;
        bool down, pressed;
    } states[4096];
    if (!chord || chord >= 4096) return false;
    unsigned vk = chord & 255, want = chord >> 8;
    if (vk == VK_LCONTROL || vk == VK_RCONTROL) want |= MOD_CONTROL;
    if (vk == VK_LMENU || vk == VK_RMENU) want |= MOD_ALT;
    if (vk == VK_LWIN || vk == VK_RWIN) want |= MOD_WIN;
    if (vk == VK_LSHIFT || vk == VK_RSHIFT) want |= MOD_SHIFT;
    if (states[chord].frame != input_frame) {
        bool down = focused && mods == want && (!vk || held(vk));
        states[chord].pressed = down && !states[chord].down;
        states[chord].down = down;
        states[chord].frame = input_frame;
    }
    return edge ? states[chord].pressed : states[chord].down;
}
static void frame(ID3D12Device *d, ID3D12CommandQueue *q, D3D12_VIEWPORT screen, D3D12_CPU_DESCRIPTOR_HANDLE target,
                  DXGI_FORMAT format, er_layer layer, uint64_t seq) {
    if (r.device != d || r.queue != q || r.broken) {
        if (!destroy_renderer()) return;
        if (!init(d, q)) {
            destroy_renderer();
            return;
        }
    }
    if (r.surface && GetTickCount64() - r.surface_used > 10000) {
        retire(r.surface);
        r.surface = NULL;
    }
    uint64_t done = ID3D12Fence_GetCompletedValue(r.fence);
    if (done == UINT64_MAX || r.seq >= done + FRAMES) return;
    for (int i = 1; i < SLOTS; i++) {
        er_texture *t = &r.textures[i];
        if (!t->resource) continue;
        if (t->uploaded <= done) DROP(t->staging);
        if (t->retired && t->last <= done) {
            DROP(t->resource);
            *t = (er_texture){0};
        }
    }
    ID3D12CommandAllocator *a = r.alloc[r.seq % FRAMES];
    if (FAILED(ID3D12CommandAllocator_Reset(a)) || FAILED(CALL(r.list, Reset, a, NULL))) {
        r.broken = true;
        return;
    }
    r.format = format;
    r.layer = layer;
    r.screen = screen;
    r.target = target;
    r.dirty = false;
    CALL(r.list, SetGraphicsRootSignature, r.root);
    CALL(r.list, SetDescriptorHeaps, 1, &r.heap);
    CALL(r.list, IASetPrimitiveTopology, D3D_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    bind(target, screen.Width, screen.Height, false);
    input(seq);
    if (stop_key && key(stop_key, true)) InterlockedExchange(&stop_requested, 1);
    draw_clients(layer, screen.Width, screen.Height);
    if (FAILED(ID3D12GraphicsCommandList_Close(r.list))) {
        r.broken = true;
        return;
    }
    if (!r.dirty) return;
    ID3D12CommandList *list = (ID3D12CommandList *)r.list;
    CALL(q, ExecuteCommandLists, 1, &list);
    if (FAILED(CALL(q, Signal, r.fence, ++r.seq))) r.broken = true;
}
void render_scene(uintptr_t ctx, uintptr_t system, er_layer layer, uint64_t seq) {
    uintptr_t swap = system ? ptr(system + scene.swapChainsOffset) : 0;
    uintptr_t post = swap && layer == ER_BELOW_UI ? ptr(swap + scene.renderPostOffset) : 0;
    uintptr_t slot = post ? ptr(post + 0x78) : 0;
    uintptr_t view = layer == ER_BELOW_UI ? (slot ? ptr(slot) : 0) : (swap ? ptr(swap + 0x70) : 0);
    uintptr_t texture = view ? ptr(view + 8) : 0;
    ID3D12Resource *res = texture ? (void *)ptr(texture + 0x20) : NULL;
    uintptr_t env = ctx ? ptr(ctx + scene.contextEnvironmentOffset) : 0;
    uintptr_t backend = env ? ptr(env + scene.backendOffset) : 0;
    ID3D12CommandQueue *q = backend ? (void *)ptr(backend + scene.queueOffset) : NULL;
    D3D12_VIEWPORT screen;
    D3D12_CPU_DESCRIPTOR_HANDLE target;
    uint32_t code;
    if (!res || !q || ptr(view) != base + scene.renderViewVtable || ptr(texture) != base + scene.textureVtable ||
        !READ(view + 16, target) || !target.ptr || !READ(view + 24, code) || !READ(ctx + scene.viewportOffset, screen))
        return;
    D3D12_RESOURCE_DESC desc;
    D3D12_COMMAND_QUEUE_DESC queue;
    CALL(res, GetDesc, &desc);
    CALL(q, GetDesc, &queue);
    if (desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D || desc.SampleDesc.Count != 1 || desc.Width > 16384 ||
        desc.Height > 16384 || screen.TopLeftX || screen.TopLeftY ||
        !(screen.Width > 0 && screen.Height > 0 && screen.Width <= desc.Width && screen.Height <= desc.Height) ||
        queue.Type != D3D12_COMMAND_LIST_TYPE_DIRECT)
        return;
    DXGI_FORMAT (*convert)(uint32_t) = (void *)(base + scene.pixelFormat);
    DXGI_FORMAT fmt = convert(code);
    if (fmt != RGBA8 && fmt != DXGI_FORMAT_R10G10B10A2_UNORM) return;
    ID3D12Device *device = NULL;
    if (FAILED(CALL(res, GetDevice, &IID_ID3D12Device, (void **)&device))) return;
    AcquireSRWLockExclusive(&lock);
    if (!InterlockedCompareExchange(&stop_requested, 0, 0)) frame(device, q, screen, target, fmt, layer, seq);
    ReleaseSRWLockExclusive(&lock);
    DROP(device);
}
void stop_renderer(void) {
    AcquireSRWLockExclusive(&lock);
    destroy_renderer();
    ReleaseSRWLockExclusive(&lock);
}
// Small LRU of monochrome GDI masks. Rasterization runs only on cache misses.
typedef struct {
    wchar_t text[128];
    unsigned w, h;
    er_texture *tex;
    uint64_t used;
} glyph_run;
static bool rasterize(glyph_run *g, const wchar_t *text) {
    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return false;
    HFONT font = CreateFontW(-32, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, font_face);
    HGDIOBJ original = SelectObject(dc, font);
    SIZE extent = {0};
    int n = (int)wcslen(text);
    HBITMAP bitmap = NULL;
    if (GetTextExtentPoint32W(dc, text, n, &extent) && extent.cx > 0 && extent.cy > 0) {
        g->w = extent.cx + 4;
        g->h = extent.cy + 4;
        BITMAPINFO info = {.bmiHeader = {sizeof(BITMAPINFOHEADER), (LONG)g->w, -(LONG)g->h, 1, 32, BI_RGB}};
        uint32_t *pixels = NULL;
        bitmap = CreateDIBSection(dc, &info, DIB_RGB_COLORS, (void **)&pixels, NULL, 0);
        if (bitmap) {
            HGDIOBJ old = SelectObject(dc, bitmap);
            memset(pixels, 0, g->w * g->h * 4);
            SetTextColor(dc, RGB(255, 255, 255));
            SetBkMode(dc, TRANSPARENT);
            TextOutW(dc, 2, 2, text, n);
            GdiFlush();
            for (unsigned i = 0; i < g->w * g->h; i++)
                pixels[i] = 0xffffff | (pixels[i] << 24);
            g->tex = rgba(pixels, g->w, g->h);
            SelectObject(dc, old);
            DeleteObject(bitmap);
        }
    }
    SelectObject(dc, original);
    DeleteObject(font);
    DeleteDC(dc);
    return g->tex != NULL;
}
void label(const wchar_t *text, float x, float y, float height, uint32_t color) {
    static glyph_run runs[32];
    static uint64_t device;
    if (!height) height = font_size;
    if (!text || !*text || wcslen(text) >= 128 || !(height > 0 && isfinite(height)) || !(color >> 24)) return;
    if (epoch != device) {
        memset(runs, 0, sizeof runs);
        device = epoch;
    }
    glyph_run *g = runs;
    for (int i = 0; i < 32; i++) {
        if (!wcscmp(runs[i].text, text)) {
            g = runs + i;
            break;
        }
        if (runs[i].used < g->used) g = runs + i;
    }
    if (wcscmp(g->text, text)) {
        retire(g->tex);
        *g = (glyph_run){0};
        if (!rasterize(g, text)) return;
        wcscpy(g->text, text);
    }
    g->used = r.seq + 1;
    float w = g->w * height / 32, h = g->h * height / 32;
    er_quad q = {x - w * .5f, y - h * .5f, w, 0, 0, h, 0, 0, 1, 1, color};
    er_quad shadow = q;
    shadow.x++;
    shadow.y++;
    shadow.color = ((color >> 24) * 224 / 255) << 24;
    bool front_first = !r.panel && r.layer == ER_BELOW_UI;
    quad(front_first ? &q : &shadow, g->tex);
    quad(front_first ? &shadow : &q, g->tex);
}
