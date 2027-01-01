#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include "scan.h"
int wmain(int argc, wchar_t **argv) {
    Addresses s;
    GameBindings g;
    if (argc == 1) return overlay_scan(NULL, 0, 0, &s, &g) == NULL;
    int failed = 0;
    for (int i = 1; i < argc; i++) {
        HANDLE file = CreateFileW(argv[i], GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (file == INVALID_HANDLE_VALUE) return 2;
        HANDLE m = CreateFileMappingW(file, NULL, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, NULL);
        CloseHandle(file);
        if (!m) return 3;
        uint8_t *p = MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
        CloseHandle(m);
        if (!p) return 4;
        IMAGE_NT_HEADERS64 *h = (void *)(p + ((IMAGE_DOS_HEADER *)p)->e_lfanew);
        const char *err = overlay_scan(p, h->OptionalHeader.SizeOfImage, h->OptionalHeader.ImageBase, &s, &g);
        printf("%ls %s scene=%x composite=%x file=%x menu=%x owner=%x view=%x mask=%x "
               "scheduler=%x join=%x joined=%x finish=%x\n", argv[i], err ? err : "ok", s.submit,
               s.composite, g.submit, g.menu, g.layout.menuOwnerOffset, g.layout.ownerViewOffset, g.layout.mapMask,
               g.scheduler, g.join, g.joined, g.fileFinish);
        fflush(stdout);
        if (err) failed++;
        UnmapViewOfFile(p);
    }
    return failed;
}
