#include "internal.h"
#include <string.h>
#include <wchar.h>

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
    uint64_t id;
    volatile LONG status;
    volatile LONG released;
    bool queued, decompress;
    size_t count;
    part parts[];
};
static er_file *pending;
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
}
er_file *request(const wchar_t *path, bool decompress, const wchar_t *const *names, size_t count) {
    if (!game.submit || !path || !*path || wcslen(path) > 1024 || InterlockedCompareExchange(&active, 0, 0) >= 128 ||
        count > 4096 || (count && !names))
        return NULL;
    er_file *f = calloc(1, sizeof *f + (count ? count : 1) * sizeof(part));
    if (!f) return NULL;
    f->count = count ? count : 1;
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
    f->queued = true;
    AcquireSRWLockExclusive(&inbox_lock);
    if (InterlockedCompareExchange(&active, 0, 0) >= 128) {
        ReleaseSRWLockExclusive(&inbox_lock);
        destroy(f);
        return NULL;
    }
    f->next = inbox;
    inbox = f;
    InterlockedIncrement(&active);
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
            pos += 8 + read_u32(p + pos + 4);
            if (pos > n) return false;
        }
    }
    return true;
}
static void complete(uint32_t status, void *ctx, void *buf, uint64_t size) {
    er_file *f = ctx;
    bool ok = status == 1 && buf && size && extract(f, buf, size);
    if (buf) {
        void (*dispose)(void *, void *) = (*(void ***)f->allocator)[13];
        dispose(f->allocator, buf);
    }
    // Last access from game IO. Provider stays resident for the process lifetime.
    InterlockedExchange(&f->status, ok ? 1 : -1);
}
int poll(er_file *f, size_t index, er_bytes *out) {
    if (!f || !out || index >= f->count || f->released) return -1;
    LONG status = InterlockedCompareExchange(&f->status, 0, 0);
    if (status != 1) return status;
    *out = f->parts[index].data;
    return out->data ? 1 : -1;
}
void release_file(er_file *f) {
    if (f) InterlockedExchange(&f->released, 1);
}
void pump_files(void) {
    AcquireSRWLockExclusive(&inbox_lock);
    while (inbox) {
        er_file *f = inbox;
        inbox = f->next;
        f->next = pending;
        pending = f;
    }
    ReleaseSRWLockExclusive(&inbox_lock);
    if (!pending) return;
    uintptr_t manager = ptr(base + game.manager);
    void *allocator = (void *)ptr(base + game.allocator);
    uint8_t ending;
    bool ready = manager && allocator && READ(manager + 0xe38, ending) && !ending;
    int (*submit)(uintptr_t, uint64_t *, const native_request *) = (void *)(base + game.submit);
    void (*flush)(uintptr_t) = (void *)(base + game.flush);
    bool submitted = false;
    for (er_file **p = &pending; *p;) {
        er_file *f = *p;
        if (InterlockedCompareExchange(&f->released, 0, 0) && (f->queued || InterlockedCompareExchange(&f->status, 0, 0))) {
            *p = f->next;
            destroy(f);
            InterlockedDecrement(&active);
            continue;
        }
        if (f->queued && ready) {
            f->queued = false;
            f->allocator = allocator;
            native_request req = {f->path, allocator, 128, complete, NULL, f, f->decompress ? 64u : 0u};
            if (submit(manager, &f->id, &req))
                InterlockedExchange(&f->status, -1);
            else
                submitted = true;
        }
        p = &f->next;
    }
    if (submitted) flush(manager);
}
