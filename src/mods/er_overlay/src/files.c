#include "internal.h"
#include <string.h>
#include <wchar.h>
#ifdef ER_OVERLAY_PROBE
#include "probe_io.h"
#else
#define TRACE_IO(...) ((void)0)
#endif

typedef struct {
    const wchar_t *path;
    void *allocator;
    uint64_t alignment;
    void (*complete)(uint32_t, void *, void *, uint64_t);
    void *stage, *context;
    uint32_t flags;
    uint16_t parameter, pad;
    uint32_t priority, tail;
} native_request;
_Static_assert(sizeof(native_request) == 64, "FD4 request");
typedef struct {
    wchar_t *name;
    er_bytes data;
} part;
struct er_file {
    er_file *next;
    wchar_t *path;
    void *allocator;
    volatile LONG status;
    bool decompress;
    size_t count;
    part parts[];
};
enum { RELEASED = -2 };
static LONG active;
static SRWLOCK inbox_lock = SRWLOCK_INIT;
static er_file *inbox;
static void destroy(er_file *f) {
    for (size_t i = 0; i < f->count; i++) {
        free(f->parts[i].name);
        free((void *)f->parts[i].data.data);
    }
    free(f->path);
    free(f);
    InterlockedDecrement(&active);
}
er_file *request(const wchar_t *path, bool decompress, const wchar_t *const *names, size_t count) {
    if (!frames_running() || !game.submit || !path || !*path || wcslen(path) > 1024 || count > 4096 || (count && !names))
        return NULL;
    size_t parts = count ? count : 1;
    er_file *f = InterlockedIncrement(&active) <= 128 ? calloc(1, sizeof *f + parts * sizeof(part)) : NULL;
    if (!f) {
        InterlockedDecrement(&active);
        return NULL;
    }
    f->count = parts;
    f->path = _wcsdup(path);
    if (!f->path) {
        destroy(f);
        return NULL;
    }
    wchar_t *colon = wcschr(f->path, ':');
    if (colon && colon > f->path + 1)
        for (wchar_t *s = f->path; *s; s++) {
            if (*s == '\\')
                *s = '/';
            else if (*s >= 'A' && *s <= 'Z')
                *s += 32;
        }
    for (size_t i = 0; i < count; i++)
        if (!names[i] || wcslen(names[i]) > 4096 || !(f->parts[i].name = _wcsdup(names[i]))) {
            destroy(f);
            return NULL;
        }
    f->decompress = decompress;
    AcquireSRWLockExclusive(&inbox_lock);
    if (!frames_running()) {
        ReleaseSRWLockExclusive(&inbox_lock);
        destroy(f);
        return NULL;
    }
    f->next = inbox;
    inbox = f;
    ReleaseSRWLockExclusive(&inbox_lock);
    return f;
}
static bool duplicate(er_bytes *b, const void *data, size_t n) {
    void *p = n ? malloc(n) : NULL;
    if (!p) return false;
    memcpy(p, data, n);
    *b = (er_bytes){p, n};
    return true;
}
static bool extract(er_file *f, const uint8_t *p, size_t n) {
    size_t budget = 256u << 20;
    if (!f->parts[0].name) return n <= budget && duplicate(&f->parts[0].data, p, n);
    if (n < 16 || memcmp(p, "TPF\0", 4) || p[12] || p[13] != 3) return false;
    size_t pos = p[15] & 1 ? 48 : 16;
    unsigned count = read_u32(p + 8);
    if (!count || count > 4096) return false;
    for (unsigned i = 0; i < count; i++) {
        if (pos + 20 > n || p[pos + 9]) return false;
        size_t off = read_u32(p + pos), len = read_u32(p + pos + 4), name = read_u32(p + pos + 12),
               extra = read_u32(p + pos + 16);
        if (off + len > n || name >= n || name % 2 || extra > 4096) return false;
        for (size_t j = 0; j < f->count; j++) {
            part *entry = &f->parts[j];
            size_t bytes = (wcslen(entry->name) + 1) * 2;
            if (bytes <= n - name && !memcmp(p + name, entry->name, bytes)) {
                if (entry->data.data || entry->data.size) {
                    free((void *)entry->data.data);
                    entry->data = (er_bytes){NULL, 1};
                } else if (len <= budget && duplicate(&entry->data, p + off, len))
                    budget -= len;
            }
        }
        pos += 20;
        while (extra--) {
            if (pos + 8 > n) return false;
            pos += (size_t)8 + read_u32(p + pos + 4);
            if (pos > n) return false;
        }
    }
    return true;
}
// The last of client release and IO completion owns destruction, even after the worker stops.
static void finish_file(er_file *f, LONG status) {
    if (InterlockedExchange(&f->status, status)) destroy(f);
}
static void complete(uint32_t status, void *ctx, void *buf, uint64_t size) {
    er_file *f = ctx;
    TRACE_IO("complete", f, status, size, f->allocator);
    bool ok = status == 1 && buf && size && InterlockedCompareExchange(&f->status, 0, 0) != RELEASED &&
              extract(f, buf, size);
    if (buf) {
        void (*dispose)(void *, void *) = (*(void ***)f->allocator)[13];
        dispose(f->allocator, buf);
        TRACE_IO("dispose", f, status, size, f->allocator);
    }
    finish_file(f, ok ? 1 : -1);
}
int poll(er_file *f, size_t index, er_bytes *out) {
    if (!out) return -1;
    *out = (er_bytes){0};
    if (!f || index >= f->count) return -1;
    LONG status = InterlockedCompareExchange(&f->status, 0, 0);
    if (status != 1) return status;
    if (!f->parts[index].data.data) return -1;
    *out = f->parts[index].data;
    return 1;
}
void release_file(er_file *f) {
    if (!f) return;
    TRACE_IO("release", f, 0, 0, 0);
    finish_file(f, RELEASED);
}
// Serialized by frame_lock. The last drain runs after new requests are disabled.
void pump_files(void) {
    static er_file *pending;
    AcquireSRWLockExclusive(&inbox_lock);
    while (inbox) {
        er_file *f = inbox;
        inbox = f->next;
        f->next = pending;
        pending = f;
    }
    ReleaseSRWLockExclusive(&inbox_lock);
    if (!pending) return;
    uintptr_t manager = frames_running() ? ptr(base + game.manager) : 0;
    void *allocator = manager ? (void *)ptr(base + game.allocator) : NULL;
    uint8_t ending;
    bool ready = allocator && READ(manager + 0xe38, ending) && !ending;
    int (*submit)(uintptr_t, uint64_t *, const native_request *) = (void *)(base + game.submit);
    void (*flush)(uintptr_t) = (void *)(base + game.flush);
    bool submitted = false;
    for (er_file **p = &pending; *p;) {
        er_file *f = *p;
        if (!frames_running() || InterlockedCompareExchange(&f->status, 0, 0) == RELEASED) {
            *p = f->next;
            finish_file(f, -1);
        } else if (ready) {
            *p = f->next;
            f->allocator = allocator;
            uint64_t id;
            native_request req = {f->path, allocator, 128, complete, NULL, f, f->decompress ? 64u : 0u};
            TRACE_IO("submit", f, manager, allocator, 0);
            if (submit(manager, &id, &req)) {
                TRACE_IO("rejected", f, 0, 0, 0);
                finish_file(f, -1);
            } else
                submitted = true;
        } else
            p = &f->next;
    }
    if (submitted) {
        TRACE_IO("flush", manager, 0, 0, 0);
        flush(manager);
    }
}
