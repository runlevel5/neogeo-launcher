/* Host renderer for a game port's objects (experimental, --port-render). The native drawing code of a game
 * (port_mslugx.c: y_pass) hands every sprite column it shows to pr_column; between pr_begin and pr_end that is
 * one frame's draw list. The video chip emulation skips the sprites the list stands for (pr_frame_start:
 * video_host_spr) and calls pr_line for every picture line, which draws the columns of the list in their
 * place: above the chip's own sprites (the background) and below the text layer.
 *
 * The chip shows at most 96 sprites per line and drops the rest; the host has no such limit. With
 * --port-render-limit it applies the same limit, so that its picture can be compared with the chip's. */
#include "port.h"
#include "ngcd.h"
#include <string.h>

int ngl_port_render, ngl_port_render_limit;
extern uint8_t video_host_spr[512];
extern void (*video_host_line)(int vpos, uint16_t *pix, uint16_t *own, int nchip);
const uint8_t *video_sprite_tile(uint16_t lo, uint16_t attr);
int video_sprite_pixel(const uint8_t *tile, int x, int y);

typedef struct {
    uint16_t spr;            /* hardware sprite it stands for: drawing order, and whether it is still shown */
    uint16_t scb3;           /* what the game wrote for it: Y and height */
    int16_t x, y, rows, n;   /* n = tiles */
    uint16_t xw, attr;       /* xw = the X word as written */
    uint16_t tile[32];
} PrColumn;
#define PR_MAX 1024
static PrColumn build[PR_MAX], shown[PR_MAX], next[PR_MAX];
static int nbuild, nshown, nnext = -1;
static bool building;
static unsigned long long st_frames, st_columns, st_over_lines, st_over_frames, st_dropped;
static int st_max_line;
static unsigned long long st_chip;

void pr_begin(void) { nbuild = 0; building = true; }

void pr_column(int spr, uint16_t x_word, uint16_t scb3, uint16_t attr, const uint16_t *tiles, int n, bool flip_v)
{
    if (!building || nbuild >= PR_MAX || n < 1) return;
    PrColumn *c = &build[nbuild++];
    c->spr = (uint16_t)spr; c->scb3 = scb3;
    c->x = (int16_t)(x_word >> 7); c->xw = x_word;
    c->y = (int16_t)((0x200 - (scb3 >> 7)) & 0x1FF);
    c->rows = (int16_t)(scb3 & 0x3F);
    c->attr = attr;
    if (n > 32) n = 32;
    c->n = (int16_t)n;
    memset(c->tile, 0, sizeof c->tile);
    for (int i = 0; i < n; i++) c->tile[flip_v ? n - 1 - i : i] = tiles[i];
}

/* the frame's list is complete: it is shown from the next picture on */
void pr_end(void)
{
    if (!building) return;
    building = false;
    /* drawing order of the chip: by sprite number (insertion sort, the lists are nearly sorted) */
    for (int i = 1; i < nbuild; i++) {
        PrColumn c = build[i]; int k = i;
        while (k > 0 && build[k - 1].spr > c.spr) { build[k] = build[k - 1]; k--; }
        build[k] = c;
    }
    memcpy(next, build, sizeof *build * (size_t)nbuild);
    nnext = nbuild;
}

static void pr_line(int vpos, uint16_t *pix, uint16_t *own, int nchip)
{
    int on = 0;
    for (int i = 0; i < nshown; i++) {
        const PrColumn *c = &shown[i];
        int sline = (vpos - c->y) & 0x1FF;
        if (sline >= c->rows * 16) continue;
        if (!video_host_spr[c->spr]) continue;                 /* left to the chip, see pr_frame_start */
        on++;
        if (ngl_port_render_limit && nchip + on > 96) { st_dropped++; continue; }
        uint16_t lo = c->tile[(sline >> 4) & 31];
        const uint8_t *td = video_sprite_tile(lo, c->attr);
        if (!td) continue;
        int row = sline & 15;
        if (c->attr & 2) row ^= 15;
        uint16_t pbase = (uint16_t)((c->attr >> 8) << 4);
        for (int k = 0; k < 16; k++) {
            int px = (c->x + k) & 0x1FF;
            if (px >= SCREEN_W && !ngl_wide) continue;
            if (own[px] > c->spr) continue;                   /* a sprite of the chip with a higher number is in front */
            int v = video_sprite_pixel(td, (c->attr & 1) ? 15 - k : k, row);
            if (v) { pix[px] = (uint16_t)(pbase | v); own[px] = c->spr; }
        }
    }
    if (vpos >= FIRST_VIS_LINE && vpos < FIRST_VIS_LINE + SCREEN_H) {
        if (nchip + on > st_max_line) st_max_line = nchip + on;
        if (nchip + on > 96) st_over_lines++;
    }
}

/* start of an emulated frame: the list finished in the last vertical blank is shown now. The chip leaves out
   exactly the sprites the list stands for, as long as the video RAM holds for them what the list says (Y, X,
   full size, tiles, attributes): a sprite the game draws in another way (the scaled variants, still original
   code), has hidden since, or has not given its tiles yet (the first frames of a scene, before the tile pass
   has caught up) stays with the chip. The chip tells which of its sprites is at every pixel, so the two kinds overlap by sprite number as
   on the hardware. */
void pr_frame_start(void)
{
    static unsigned long long over0;
    if (!ngl_port_render) return;
    if (st_over_lines != over0) { st_over_frames++; over0 = st_over_lines; }
    if (nnext >= 0) { memcpy(shown, next, sizeof *next * (size_t)nnext); nshown = nnext; nnext = -1; }
    memset(video_host_spr, 0, sizeof video_host_spr);
    for (int i = 0; i < nshown; i++) {
        const PrColumn *c = &shown[i];
        bool same = c->spr < 381 && ng->vram[0x8200 + c->spr] == c->scb3 && ng->vram[0x8400 + c->spr] == c->xw &&
                    ng->vram[0x8000 + c->spr] == 0xFFFF;
        for (int r = 0; same && r < c->n; r++)
            same = ng->vram[c->spr * 64 + 2 * r] == c->tile[r] && ng->vram[c->spr * 64 + 2 * r + 1] == c->attr;
        if (same) video_host_spr[c->spr] = 1; else st_chip++;
    }
    video_host_line = pr_line;
    st_frames++; st_columns += (unsigned long long)nshown;
}

void pr_stats(void)
{
    if (!ngl_port_render || !st_frames) return;
    port_log("port render: %llu frames, %.1f object columns per frame, most sprites on one line %d\n", st_frames,
             (double)st_columns / (double)st_frames, st_max_line);
    port_log("port render: %llu lines in %llu frames with more than the chip's 96 sprites%s\n", st_over_lines, st_over_frames,
             ngl_port_render_limit ? " (limit applied)" : " (all drawn)");
    if (ngl_port_render_limit) port_log("port render: %llu columns dropped by the limit\n", st_dropped);
    port_log("port render: %.2f columns per frame left to the chip (video RAM differs from the list)\n", (double)st_chip / (double)st_frames);
}
