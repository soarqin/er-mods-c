// Offline instrumentation for the inspected Steam 1.17.2 image only.
// No rendering hooks from the provider and no writes to game objects.
#include "internal.h"
#include "map.h"
#include "probe_io.h"
#include <process/image.h>
#include <MinHook.h>
#include <bcrypt.h>
#include <intrin.h>

uintptr_t base;
GameBindings game;
Addresses scene;
settings cfg = {.beacon = true};

void diagnostic(const char *fmt, ...) { (void)fmt; }
void update_resources(void) {}
void update_runtime(const MfgMapAPI *bridge) { (void)bridge; }
static const ERGameLayout *layout(void) { return &game.layout; }
static unsigned row_calls, row_errors;
static bool read_rows(uint32_t group, er_row_fn fn, void *ctx) {
    row_calls++;
    if (rows(group, fn, ctx))
        return true;
    row_errors++;
    return false;
}
static bool frame_visible;
static bool cached_visible(void) { return frame_visible; }
static const er_overlay_api_t sample_api = {
    .layout = layout,
    .rows = read_rows,
    .visible = cached_visible,
    .map_state = map_state,
    .flag = flag,
};
const er_overlay_api_t *api = &sample_api;

// Commit each fixed-size record last. Readers may inspect a live trace.
// No disk formatting or application locks on the update and completion paths.
typedef struct {
    LONG committed;
    DWORD thread;
    int64_t tick;
    char event[16];
    uint64_t a, b, c, d;
} record_t;
_Static_assert(sizeof(record_t) == 64, "trace ABI");
enum { CAPACITY = 1 << 20 };
static record_t *records;
static LONG next_slot = -1, sampling, destroying, revision, io_closed, io_stopped;
static LONG64 frames, published;
static LARGE_INTEGER frequency;
static int64_t now(void) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}
void trace_io(const char *event, uintptr_t a, uintptr_t b, uintptr_t c, uintptr_t d) {
    unsigned i = (unsigned)InterlockedIncrement(&next_slot);
    if (i >= CAPACITY)
        return;
    record_t *r = records + i;
    r->thread = GetCurrentThreadId();
    r->tick = now();
    size_t n = strlen(event);
    memcpy(r->event, event, n < sizeof r->event ? n : sizeof r->event);
    r->a = a;
    r->b = b;
    r->c = c;
    r->d = d;
    InterlockedExchange(&r->committed, 1);
}
static bool open_trace(HMODULE module) {
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(module, path, MAX_PATH);
    if (!n || n >= MAX_PATH || !wcsrchr(path, L'\\'))
        return false;
    wchar_t *name = wcsrchr(path, L'\\') + 1;
    if (swprintf(name, MAX_PATH - (name - path), L"probe-%lu.bin", GetCurrentProcessId()) < 0)
        return false;
    HANDLE file =
        CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_NEW, 0, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    HANDLE m = CreateFileMappingW(file, NULL, PAGE_READWRITE, 0, CAPACITY * sizeof(record_t), NULL);
    CloseHandle(file);
    if (!m)
        return false;
    records = MapViewOfFile(m, FILE_MAP_WRITE, 0, 0, 0);
    CloseHandle(m);
    return records != NULL;
}
static bool match_build(void) {
    const unsigned char expected[] = {0xf9, 0x11, 0x8f, 0xea, 0x2c, 0xfd, 0x8f, 0xa3, 0x90, 0x1e, 0x80,
                                      0x60, 0xbf, 0xad, 0xb1, 0x55, 0x2c, 0xb2, 0x47, 0x17, 0x71, 0xde,
                                      0xd8, 0xa5, 0xb6, 0x62, 0xc4, 0xe2, 0x98, 0xff, 0xb3, 0x28};
    wchar_t path[MAX_PATH];
    DWORD n = GetModuleFileNameW(NULL, path, MAX_PATH);
    if (!n || n >= MAX_PATH)
        return false;
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE)
        return false;
    LARGE_INTEGER size;
    bool ok = GetFileSizeEx(f, &size) && size.QuadPart == 86973008;
    HANDLE m = ok ? CreateFileMappingW(f, NULL, PAGE_READONLY, 0, 0, NULL) : NULL;
    CloseHandle(f);
    if (!m)
        return false;
    unsigned char *bytes = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0), hash[32];
    BCRYPT_ALG_HANDLE alg;
    ok = false;
    if (bytes && BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) >= 0) {
        ok = BCryptHash(alg, NULL, 0, bytes, size.LowPart, hash, sizeof hash) >= 0 &&
             !memcmp(hash, expected, sizeof hash);
        BCryptCloseAlgorithmProvider(alg, 0);
    }
    if (bytes)
        UnmapViewOfFile(bytes);
    CloseHandle(m);
    return ok;
}
static LONG read_long(LONG *p) { return InterlockedCompareExchange(p, 0, 0); }
bool frames_running(void) { return !read_long(&io_closed) && !read_long(&io_stopped); }
static LONG64 read_counter(LONG64 *p) { return InterlockedCompareExchange64(p, 0, 0); }

typedef struct {
    uintptr_t scheduler;
    uint64_t id;
    int barriers, finished;
} pass;
static __declspec(thread) pass *local_pass;
static __declspec(thread) int depth;
static uintptr_t (*original_gate)(uintptr_t, uintptr_t, uintptr_t);
static void (*original_wait)(uintptr_t);
static void (*original_scene)(uintptr_t, uintptr_t);
static void (*original_menu)(uintptr_t, uintptr_t);
static void observe_wait(uintptr_t pool) {
    uintptr_t from = (uintptr_t)_ReturnAddress();
    original_wait(pool);
    if (from != base + game.joined)
        return;
    pass *p = local_pass;
    if (!p) {
        TRACE_IO("orphan", 0, 0, 0, 0);
        return;
    }
    uintptr_t executor = ptr(p->scheduler + 0x40);
    uintptr_t tasks = executor ? ptr(executor + 0x78) : 0;
    int stage = -2, status = -1;
    if (tasks && READ(tasks + 0x18, stage) && READ(tasks + 0x1c, status) && stage == -1 && status == 4)
        p->finished++;
    p->barriers++;
    TRACE_IO("join", p->id, status, stage, depth);
}
static void observe_scene(uintptr_t sys, uintptr_t queue) {
    TRACE_IO("scene", read_counter(&published), read_counter(&frames), 0, 0);
    original_scene(sys, queue);
}
static void observe_menu(uintptr_t menu, uintptr_t args) {
    original_menu(menu, args);
    TRACE_IO("menu", read_counter(&frames), menu, read_long(&sampling), 0);
}

// All diagnostic requests are owned on the scheduler thread. Abandon half
// after submission to exercise the provider's late-completion path.
static er_file *requests[8];
static unsigned batches;
static uint64_t due;
static void service_files(bool valid) {
    static bool started;
    uint64_t ms = GetTickCount64();
    bool stop = read_long(&io_stopped) || read_long(&io_closed);
    if (valid && !started && !stop) {
        started = true;
        due = ms;
    }
    if (stop && started) {
        TRACE_IO("stop", batches, 0, 0, 0);
        started = false;
    }
    for (unsigned i = 0; i < 8; i++) {
        if (!requests[i])
            continue;
        er_bytes bytes;
        int status = poll(requests[i], 0, &bytes);
        if (status || stop) {
            if (status) TRACE_IO("poll", requests[i], status, bytes.size, 0);
            release_file(requests[i]);
            requests[i] = NULL;
        }
    }
    if (stop) {
        pump_files();
        return;
    }
    uintptr_t manager = ptr(base + game.manager);
    if (!manager || !valid || ms < due || batches >= 4)
        return;
    for (unsigned i = 0; i < 8; i++) {
        if (requests[i])
            continue;
        requests[i] =
            request(i & 2 ? L"menu:/hi/01_common.sblytbnd.dcx" : L"menu:/02_120_worldmap.gfx", !!(i & 2), NULL, 0);
        TRACE_IO("request", requests[i], i, batches, manager);
    }
    pump_files();
    for (unsigned i = 1; i < 8; i += 2) {
        release_file(requests[i]);
        requests[i] = NULL;
    }
    batches++;
    due = ms + 2000;
}
static void sample(uint64_t id) {
    if (InterlockedCompareExchange(&sampling, 1, 0)) {
        TRACE_IO("parallel", id, 0, 0, 0);
        return;
    }
    LONG before = read_long(&revision);
    if (read_long(&destroying)) {
        TRACE_IO("blocked", id, before, 0, 0);
    } else {
        int64_t begin = now();
        row_calls = row_errors = 0;
        frame_visible = visible();
        begin_map_frame(frame_visible);
        update_map(NULL, 0);
        snapshot current;
        acquire_snapshot(&current);
        release_snapshot();
        int64_t elapsed = now() - begin;
        uintptr_t menu = ptr(base + game.menu), data = ptr(base + game.gameData);
        uintptr_t owner = menu ? ptr(menu + game.layout.menuOwnerOffset) : 0;
        uintptr_t view = owner ? ptr(owner + game.layout.ownerViewOffset) : 0;
        uintptr_t player = data ? ptr(data + 0x58) : 0;
        TRACE_IO("roots", id, menu, view, player);
        TRACE_IO("managers", id, ptr(base + game.eventFlags), ptr(base + game.repository), ptr(base + game.manager));
        TRACE_IO("sample", id, elapsed, current.valid, current.state.generation);
        TRACE_IO("map", id, current.state.rawMapId, current.count, (uint64_t)row_errors << 32 | row_calls);
        if (read_long(&revision) != before || read_long(&destroying))
            TRACE_IO("overlap", id, before, read_long(&revision), 0);
        else {
            InterlockedExchange64(&published, id);
            int64_t io = now();
            service_files(current.valid);
            TRACE_IO("io_ticks", id, now() - io, batches, 0);
        }
    }
    InterlockedExchange(&sampling, 0);
}
static uintptr_t observe_gate(uintptr_t scheduler, uintptr_t arg, uintptr_t frame) {
    pass p = {.scheduler = scheduler, .id = InterlockedIncrement64(&frames)};
    pass *prior = local_pass;
    local_pass = &p;
    ++depth;
    uint8_t busy = 255;
    READ(scheduler + 0x38, busy);
    uint32_t dt = 0;
    if (frame)
        READ(frame + 8, dt);
    TRACE_IO("enter", p.id, (uintptr_t)_ReturnAddress() - base, depth, dt);
    uintptr_t result = original_gate(scheduler, arg, frame);
    TRACE_IO("exit", p.id, p.barriers, p.finished, busy);
    if (!prior && !busy && p.barriers == 1 && p.finished == 1)
        sample(p.id);
    --depth;
    local_pass = prior;
    return result;
}
static void lifetime(const char *name, int entering) {
    if (entering)
        InterlockedIncrement(&destroying);
    InterlockedIncrement(&revision);
    TRACE_IO(name, entering, read_long(&sampling), read_counter(&frames), ptr(base + game.manager));
    if (!entering)
        InterlockedDecrement(&destroying);
}
#define WATCH(name, stop)                                                                                              \
    static uintptr_t (*original_##name)(uintptr_t);                                                                    \
    static uintptr_t observe_##name(uintptr_t a) {                                                                     \
        if (stop) {                                                                                                    \
            InterlockedExchange(&io_closed, 1);                                                                        \
            pump_files();                                                                                              \
        }                                                                                                              \
        lifetime(#name, 1);                                                                                            \
        uintptr_t ret = original_##name(a);                                                                            \
        lifetime(#name, 0);                                                                                            \
        return ret;                                                                                                    \
    }
WATCH(view_free, 0)
WATCH(menu_free, 0)
WATCH(flags_free, 0)
WATCH(data_free, 0)
WATCH(repo_free, 0)
WATCH(file_finish, 1)
WATCH(file_close, 1)
WATCH(heap_finish, 1)

#define HOOK(name, addr, bytes) {0x##addr, 0x##bytes##ULL, (void *)observe_##name, (void **)&original_##name}
static DWORD WINAPI run(void *module) {
    if (!open_trace(module))
        return 1;
    QueryPerformanceFrequency(&frequency);
    TRACE_IO("clock", frequency.QuadPart, 1, 0, 0);
    if (!match_build()) {
        TRACE_IO("wrong_build", 0, 0, 0, 0);
        return 1;
    }
    size_t size = 0;
    base = (uintptr_t)get_module_image_base(NULL, &size);
    const char *err = overlay_scan((void *)base, size, base, &scene, &game);
    if (err || scene.submit != 0x19ee390 || game.manager != 0x48641c0 || !game.layout.mapMask ||
        game.scheduler != 0x2659310 || game.join != 0x26a44b0 || game.joined != 0x26908ca || game.fileFinish != 0x1f8170) {
        TRACE_IO("scan_error", scene.submit, game.manager, game.layout.mapMask, 0);
        return 1;
    }
    struct hook {
        uint32_t rva;
        uint64_t first;
        void *detour;
        void **original;
    };
    const struct hook hooks[] = {
        HOOK(gate, 2659310, 83485708245c8948),       HOOK(wait, 26a44b0, 798020ec83485640),
        HOOK(scene, 19ee390, 00009b840fd28548),      HOOK(menu, 767cb0, 4157565355c48b48),
        HOOK(view_free, 7eeac0, 8b4820ec83485740),   HOOK(menu_free, df1d10, 8b4820ec83485640),
        HOOK(flags_free, 679b10, bd0d8b4828ec8348),  HOOK(data_free, 255d80, 0097b7e828ec8348),
        HOOK(repo_free, d234e0, 83485708245c8948),   HOOK(file_finish, 1f8170, c74830ec83485740),
        HOOK(file_close, 26ed060, c74830ec83485740), HOOK(heap_finish, e1bd30, 74894808245c8948)};
    if (MH_Initialize() != MH_OK) {
        TRACE_IO("init_error", 0, 0, 0, 0);
        return 1;
    }
    for (size_t i = 0; i < _countof(hooks); i++) {
        const struct hook *h = hooks + i;
        uintptr_t target = base + h->rva;
        uint64_t bytes = 0;
        // A chained unwind range can start after the stack frame was created.
        // Only hook primary function entries, never those continuation ranges.
        DWORD64 image = 0;
        PRUNTIME_FUNCTION fn = RtlLookupFunctionEntry(target, &image, NULL);
        uint8_t unwind = 0;
        if (!fn || image != base || fn->BeginAddress != h->rva ||
            !READ(image + fn->UnwindData, unwind) || (unwind & 0x20) ||
            !READ(target, bytes) || bytes != h->first ||
            MH_CreateHook((void *)target, h->detour, h->original) != MH_OK) {
            TRACE_IO("hook_error", h->rva, bytes, h->first, 0);
            MH_Uninitialize();
            return 1;
        }
    }
    if (MH_EnableHook(MH_ALL_HOOKS) != MH_OK) {
        TRACE_IO("enable_error", 0, 0, 0, 0);
        return 1;
    }
    TRACE_IO("ready", base, game.layout.mapMask, 0, 0);
    unsigned last = 0, mark = 0;
    for (;;) {
        Sleep(60);
        DWORD pid = 0;
        GetWindowThreadProcessId(GetForegroundWindow(), &pid);
        if (pid != GetCurrentProcessId())
            continue;
        unsigned keys = ((GetAsyncKeyState(VK_F6) & 0x8000) ? 1 : 0) | ((GetAsyncKeyState(VK_F8) & 0x8000) ? 2 : 0);
        if (keys & ~last & 1)
            TRACE_IO("mark", ++mark, read_counter(&frames), 0, 0);
        if (keys & ~last & 2)
            InterlockedExchange(&io_stopped, 1);
        last = keys;
    }
}
BOOL WINAPI DllMain(HMODULE module, DWORD reason, void *reserved) {
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN, (LPCWSTR)module,
                                &module))
            return FALSE;
        HANDLE t = CreateThread(NULL, 0, run, module, 0, NULL);
        if (!t)
            return FALSE;
        CloseHandle(t);
    }
    return TRUE;
}
