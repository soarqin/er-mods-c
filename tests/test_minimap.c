#include "map.h"
#define CHECK(x)                                                                                                               \
    do {                                                                                                                       \
        if (!(x)) {                                                                                                            \
            fprintf(stderr, "failed line %d: %s\n", __LINE__, #x);                                                             \
            return 1;                                                                                                          \
        }                                                                                                                      \
    } while (0)
static er_bytes load(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return (er_bytes){0};
    fseek(f, 0, SEEK_END);
    size_t n = ftell(f);
    rewind(f);
    uint8_t *p = malloc(n);
    if (!p || fread(p, 1, n, f) != n) exit(2);
    fclose(f);
    return (er_bytes){p, n};
}
int main(int argc, char **argv) {
    FILE *fp = fopen("minimap.ini", "r");
    CHECK(fp);
    read_config(fp);
    fclose(fp);
    CHECK(cfg.count == 3 && !cfg.list[2].zoom && cfg.graces == 'N' && cfg.cycle == 'M');
    er_box b = position(cfg.list, 1920, 1080);
    CHECK(b.x == 1565 && b.y == 10 && b.w == 345 && b.radius == 172.5f);
    fp = tmpfile();
    CHECK(fp);
    fputs("\xef\xbb\xbf  [controls]\ntoggle= CTRL + M \ncycle=F2\n[presets]\norder=a,b,a,missing\n[Preset.a]\nwidth=50%\nheight=0.8\nrotate="
          "true\nmargin_left=-5%\nmargin_bottom=24px\n[preset.b]\nzoom=0\n",
          fp);
    fprintf(fp, "zoom=1%4100sbad\n[controls]\ntoggle_landmarks=CTRL++\n", "");
    rewind(fp);
    read_config(fp);
    fclose(fp);
    CHECK(cfg.count == 2 && cfg.toggle == ((MOD_CONTROL << 8) | 'M') && cfg.cycle == VK_F2);
    CHECK(!cfg.list[1].zoom && cfg.landmarks == ((MOD_CONTROL << 8) | VK_OEM_PLUS));
    b = position(cfg.list, 1000, 1200);
    CHECK(b.w == 500 && b.h == 500 && fabsf(b.x + 50) < .001f && b.y == 676);
    catalog c;
    memset(&c, 0xaa, sizeof c);
    CHECK(!parse_icons(&c, (er_bytes){0}, (er_bytes){0}) && !c.count);
    if (argc == 3) {
        er_bytes gfx = load(argv[1]), layouts = load(argv[2]);
        CHECK(parse_icons(&c, gfx, layouts));
        unsigned count = 0;
        for (int i = 1; i < HOME; i++)
            count += !!c.icons[i];
        printf("frames with bitmaps %u atlases %u order", count, c.count);
        for (int i = 0; i < LAYERS; i++)
            printf(" %d", c.order[i]);
        puts("");
        CHECK(c.icons[HOST] && c.icons[ARROW] && c.icons[DEATH] && c.icons[HOME] && c.icons[BEARING] && c.icons[PIN] &&
              count > 80);
        CHECK(fabsf(c.icons[ARROW]->m.y + 87.4f) < .02f);
        free_catalog(&c);
        free((void *)gfx.data);
        free((void *)layouts.data);
    }
    return 0;
}
