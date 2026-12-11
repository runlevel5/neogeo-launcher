/* LSPC model: line-based renderer for sprites (incl. zoom, sticky chains, auto animation) and the FIX layer,
 * plus VRAM port and raster timer. VRAM layout:
 *   $0000-$6FFF SCB1  tile numbers/attributes (64 words per sprite)
 *   $7000-$74FF FIX map (40 columns x 32 rows, column-wise)
 *   $8000       SCB2  zoom ($8000+n: bits 11-8 horizontal, 7-0 vertical)
 *   $8200       SCB3  Y/sticky/height
 *   $8400       SCB4  X */
#include "ngcd.h"
#include <string.h>
#include <stdlib.h>
#include "m68k.h"
static int watch_vram = -1;
/* diagnostics: NGL_LSPCLOG=prefix:F[:N] records frame F (and the next N-1) for the LSPC simulation (tools/lspc_sim): prefix.vram
   (VRAM at the start of the frame), prefix.lo (zoom table), prefix.wr (LSPC register writes with line and
   pixel) and prefix.spr (the sprites drawn per line) */
static FILE *lspclog_wr, *lspclog_spr, *lspclog_pix;
static long lspclog_frame = -1, lspclog_frames = 1;
static char lspclog_prefix[512];
static int lspclog_vpos(void) { return ng->vpos + 264 * (int)((long)ng->frame - lspclog_frame); }
static int vram_log(uint16_t a, int pos);
static void vram_retime(int idx, int pos);

#define MAX_SPRITES      381
#define MAX_PER_LINE     96

/* byte k of a tile row -> bit plane spr_plane[k]; can be overridden via NGL_SPR_PLANES (diagnostics) */
static int spr_plane[4] = { 1, 0, 3, 2 };  /* NGCD: words byte-swapped compared to the cartridge format */

static uint32_t color_lut[0x10000];
static uint8_t  hzoom_mask[16][16];  /* [zoom][source pixel] = visible? */

/* order in which pixels are added when zooming horizontally. */
static const uint8_t hzoom_order[16] = { 8, 4, 12, 2, 14, 6, 10, 0, 9, 3, 15, 7, 13, 1, 11, 5 };

uint32_t video_color(uint16_t c)
{
    return color_lut[c];
}

static void build_color_lut(void)
{
    for (int c = 0; c < 0x10000; c++) {
        int r = ((c >> 8) & 0xF) << 1 | ((c >> 14) & 1);
        int g = ((c >> 4) & 0xF) << 1 | ((c >> 13) & 1);
        int b = ((c >> 0) & 0xF) << 1 | ((c >> 12) & 1);
        int dark = (c >> 15) & 1;
        /* 5 bits + dark bit -> 6-bit intensity -> 8 bits */
        r = (r << 1 | !dark); g = (g << 1 | !dark); b = (b << 1 | !dark);
        r = r * 255 / 63; g = g * 255 / 63; b = b * 255 / 63;
        color_lut[c] = 0xFF000000u | (uint32_t)r << 16 | (uint32_t)g << 8 | (uint32_t)b;
    }
}

static void build_hzoom(void)
{
    memset(hzoom_mask, 0, sizeof hzoom_mask);
    for (int z = 0; z < 16; z++)
        for (int k = 0; k <= z; k++)
            hzoom_mask[z][hzoom_order[k]] = 1;
}

/* fallback if 000-lo.lo is missing: uniform line selection. */
static void build_zoomy_fallback(void)
{
    for (int z = 0; z < 256; z++)
        for (int l = 0; l < 256; l++) {
            int src = (l <= z) ? (l * 256) / (z + 1) : 255;
            ng->zoomy[z << 8 | l] = (uint8_t)src; /* high nibble = tile, low = line */
        }
}

void video_init(const char *lo_rom_path)
{
    build_color_lut();
    build_hzoom();
    if (getenv("NGL_WATCH_VRAM")) watch_vram = (int)strtol(getenv("NGL_WATCH_VRAM"), NULL, 16);
    const char *pl = getenv("NGL_SPR_PLANES");
    if (ng->sys == SYS_AES) {          /* C-ROM pairs byte-interleaved: planes 0,2,1,3 (Geolith geo_lspc.c) */
        static const int cart_planes[4] = { 0, 2, 1, 3 };
        memcpy(spr_plane, cart_planes, sizeof spr_plane);
    }
    if (pl && strlen(pl) == 4) for (int k = 0; k < 4; k++) spr_plane[k] = pl[k] - '0';
    extern bool cart_have_lo;
    bool ok = ng->sys == SYS_AES && cart_have_lo;   /* cartridge: table already from the set */
    if (!ok && lo_rom_path) {
        FILE *f = fopen(lo_rom_path, "rb");
        if (f) {
            ok = fread(ng->zoomy, 1, 0x10000, f) == 0x10000;
            fclose(f);
        }
    }
    if (!ok) {
        port_log("note: 000-lo.lo not found, using a generated zoom table\n");
        build_zoomy_fallback();
    }
}

/* ---------- LSPC-Register --------------------------------------------- */
uint16_t video_lspc_read(uint32_t a)
{
    switch (a & 0xE) {
    case 0x0: case 0x2: return ng->vram[ng->vram_addr];
    case 0x4: return ng->vram_mod;
    case 0x6: case 0xE: {
        /* line counter: $F8-$FF vertical sync, $100-$10F top border, $110-$1EF picture, $1F0-$1FF bottom
           border (VBlank starts at $1F0); vpos 0 is $100, the first picture line (vpos 16) $110 */
        unsigned line = ng->vpos < 0x100 ? (unsigned)ng->vpos + 0x100 : (unsigned)ng->vpos - 8;
        return (uint16_t)(line << 7 | (ng->anim_counter & 7));
    }
    }
    return 0xFFFF;
}

/* diagnostics (interpreter): NGL_VRAMPROF=file@from-to counts the video RAM writes of the frames from..to-1 by
   the address of the writing instruction and by what is written (sprite number for SCB1-4, "fix" for the text
   layer), and writes "pc kind first-last count" lines when frame `to` is reached: who draws which sprites. */
static void vram_prof(uint16_t a)
{
    static int on = -1; static long from, to; static char path[512];
    enum { MAXPC = 4096 };
    static struct { uint32_t pc; uint8_t kind; uint16_t lo, hi; uint32_t n; } *t; static int nt;
    if (on < 0) {
        const char *e = getenv("NGL_VRAMPROF"), *at = e ? strrchr(e, '@') : NULL;
        on = at && sscanf(at + 1, "%ld-%ld", &from, &to) == 2;
        if (on) { snprintf(path, sizeof path, "%.*s", (int)(at - e), e); t = calloc(MAXPC, sizeof *t); }
    }
    if (on != 1) return;
    long f = (long)ng->frame;
    if (f >= to) {
        static const char *kn[] = { "tiles", "fix", "zoom", "y", "x", "other" };
        FILE *o = fopen(path, "w");
        for (int i = 0; o && i < nt; i++) fprintf(o, "%06x %s %u-%u %u\n", t[i].pc, kn[t[i].kind], t[i].lo, t[i].hi, t[i].n);
        if (o) fclose(o);
        on = 2;
        return;
    }
    if (f < from) return;
    uint32_t pc = m68k_get_reg(NULL, M68K_REG_PPC) & 0xFFFFFF;
    uint8_t kind = a < 0x7000 ? 0 : a < 0x8000 ? 1 : a < 0x8200 ? 2 : a < 0x8400 ? 3 : a < 0x8600 ? 4 : 5;
    uint16_t spr = kind == 0 ? a >> 6 : kind == 1 || kind == 5 ? 0 : a & 0x1FF;
    for (int i = 0; i < nt; i++)
        if (t[i].pc == pc && t[i].kind == kind) {
            if (spr < t[i].lo) t[i].lo = spr;
            if (spr > t[i].hi) t[i].hi = spr;
            t[i].n++;
            return;
        }
    if (nt < MAXPC) { t[nt].pc = pc; t[nt].kind = kind; t[nt].lo = t[nt].hi = spr; t[nt++].n = 1; }
}

void video_lspc_write(uint32_t a, uint16_t v)
{
    /* a long write (move.l) reaches the LSPC as two words; both come with the end of the instruction, but the
       68000 puts the first word on the bus 4 cycles before the second: correct its timing once the second
       arrives (only VRAM data and the timer load depend on the write time) */
    static int last_reg = -1, last_pos, last_wlog = -1, last_line = -1;
    int pos = ngl_line_pos(), reg = (int)(a & 0xE);
    if (reg == last_reg + 2 && pos == last_pos && ng->vpos == last_line) {
        if (last_reg == 0x2 && last_wlog >= 0) vram_retime(last_wlog, pos - 4);
        if (last_reg == 0xA && (ng->lspc_mode & 0x20)) ng->timer_count -= 2;
    }
    last_reg = reg; last_pos = pos; last_wlog = -1; last_line = ng->vpos;
    if (lspclog_wr) fprintf(lspclog_wr, "%d %d %x %04x\n", lspclog_vpos(), pos / 2, (unsigned)reg, v);
    switch (reg) {
    case 0x0: ng->vram_addr = v; break;
    case 0x2:
        if (ng->vram_addr == watch_vram)
            port_log("VRAM[%04x]=%04x PC=%06x frame %llu line %d\n", ng->vram_addr, v, m68k_get_reg(NULL, M68K_REG_PPC), (unsigned long long)ng->frame, ng->vpos);
        vram_prof(ng->vram_addr);
        last_wlog = vram_log(ng->vram_addr, pos);
        ng->vram[ng->vram_addr] = v;
        ng->vram_addr = (uint16_t)((ng->vram_addr & 0x8000) | ((ng->vram_addr + ng->vram_mod) & 0x7FFF));
        break;
    case 0x4: ng->vram_mod = v; break;
    case 0x6: ng->lspc_mode = v; break;
    case 0x8: ng->timer_reload = (ng->timer_reload & 0xFFFF) | (uint32_t)v << 16; break;
    case 0xA:
        ng->timer_reload = (ng->timer_reload & 0xFFFF0000u) | v;
        if (ng->lspc_mode & 0x20) {     /* loaded 2 pixels after the write, see run_line_68k */
            ng->timer_count = pos / 2 + 2 + (int64_t)ng->timer_reload + 1;
            ngl_seg_request_break();
        }
        break;
    case 0xC: /* IRQ acknowledge: bit 1 = raster timer, bit 2 = VBlank */
        if (v & 2) ng->irq_pending &= ~(1 << IRQ_TIMER);
        if (v & 4) ng->irq_pending &= ~(1 << IRQ_VBLANK);
        m68k_update_irq();
        break;
    }
}

void video_end_frame(void)
{
    if (!(ng->lspc_mode & 0x08)) {
        if (ng->anim_timer == 0) {
            ng->anim_counter++;
            ng->anim_timer = (uint8_t)(ng->lspc_mode >> 8);
        } else {
            ng->anim_timer--;
        }
    }
}

/* ---------- pixel decoding -------------------------------------------- */
static inline int spr_pixel(const uint8_t *tile, int x, int y)
{
    int blk = (x < 8 ? 2 : 0) + (y >= 8 ? 1 : 0);
    const uint8_t *p = tile + blk * 32 + (y & 7) * 4;
    int s = x & 7;
    return ((p[0] >> s) & 1) << spr_plane[0] | ((p[1] >> s) & 1) << spr_plane[1] |
           ((p[2] >> s) & 1) << spr_plane[2] | ((p[3] >> s) & 1) << spr_plane[3];
}

static inline int fix_pixel(const uint8_t *tile, int x, int y)
{
    static const uint8_t col_off[4] = { 0x10, 0x18, 0x00, 0x08 };
    uint8_t v = tile[col_off[x >> 1] + y];
    return (x & 1) ? v >> 4 : v & 15;
}

/* ---------- line renderer -----------------------------------------------
 * The LSPC works on a sprite line in three steps (measured in a Verilator simulation of the MiSTer core's
 * LSPC2, transcribed from the chip by Furrtek; tools/lspc_sim):
 *   line D-2: parse - SCB3 (Y, size, sticky bit) of sprites 1, 2, ... in turn, from about pixel 1 of the line
 *             (lines start where the line counter steps), 0.8 pixels per sprite, 1.6 for a sprite that goes
 *             into the list of active sprites (up to 96);
 *   line D-1: render - list entry k reads SCB2/SCB3/SCB4 at pixel 4k and its SCB1 tile at pixel 4k+6, and
 *             draws into the line buffer (palette indexes);
 *   line D:   output - the line buffer through the palette, with the FIX layer.
 * The VRAM is read as it is at those moments: writes of the current line are logged with their pixel, and
 * vram_at() undoes the ones that come later. All three steps run at the end of a line, so a write in line L
 * reaches the parse of line L+2 or L+3 and the render of line L+1 or L+2, depending on its pixel. */
static uint16_t sprbuf[2][512];          /* palette index | $8000, 0 = empty; 512 wide because of overflow */
static uint16_t act_list[4][MAX_SPRITES + 1];   /* active sprites per line (by vpos & 3), 0-terminated */
/* the chip shows 96 sprites per line; the wide picture (--port-wide) shows the backgrounds over their whole
   width, which alone can be 32 sprites per layer, so there the limit is lifted */
static inline int per_line(void) { return ngl_wide ? MAX_SPRITES : MAX_PER_LINE; }

#define WLOG_MAX 1024
static struct { uint16_t addr, old; int px; } wlog[WLOG_MAX];
static int nwlog;
static uint32_t wstamp[0x8800], wline = 1;   /* written in the current line if wstamp == wline */

void video_log_irq(int px) { if (lspclog_wr) fprintf(lspclog_wr, "# irq %d %d\n", lspclog_vpos(), px); }

/* palette writes of the current line: the palette is read while the line is shown, pixel x of the picture at
   pixel 14 + x of the line (CHBL in the simulation: picture from pixel counter $10E to $0CD) */
#define PLOG_MAX 1024
static struct { uint16_t idx, old; uint8_t bank; int px; } plog[PLOG_MAX];
static int nplog;
static uint32_t pstamp[2][0x1000];

void video_pal_log(int bank, int idx)
{
    if (nplog >= PLOG_MAX) return;
    plog[nplog].idx = (uint16_t)idx; plog[nplog].bank = (uint8_t)bank; plog[nplog].old = ng->pal[bank][idx];
    plog[nplog].px = ngl_line_pos() / 2;
    nplog++;
    pstamp[bank][idx] = wline;
}

static inline uint16_t pal_at(int bank, int idx, int px)
{
    uint16_t v = ng->pal[bank][idx];
    if (pstamp[bank][idx] != wline) return v;
    for (int i = nplog - 1; i >= 0; i--)
        if (plog[i].idx == idx && plog[i].bank == bank && plog[i].px > px) v = plog[i].old;
    return v;
}

void video_line_begin(void)
{
    {   /* palette writes running over the end of the previous line belong to this line (stamped below) */
        int keep = 0;
        for (int i = 0; i < nplog; i++) if (plog[i].px >= 384) { plog[keep] = plog[i]; plog[keep].px -= 384; keep++; }
        nplog = keep;
    }
    /* writes that land after the end of the previous line (the last instruction ran over it) belong to
       this line */
    int keep = 0; wline++;
    for (int i = 0; i < nwlog; i++)
        if (wlog[i].px >= 384) { wlog[keep] = wlog[i]; wlog[keep].px -= 384; wstamp[wlog[keep].addr] = wline; keep++; }
    nwlog = keep;
    for (int i = 0; i < nplog; i++) pstamp[plog[i].bank][plog[i].idx] = wline;
    if (lspclog_frame < 0 && !lspclog_prefix[0]) {
        const char *e = getenv("NGL_LSPCLOG"); const char *c = e ? strrchr(e, ':') : NULL;
        const char *c2 = c; if (c) { while (c2 > e && c2[-1] != ':') c2--; }
        if (c && c2 > e && c2 - 1 > e && strchr(e, ':') != c) {   /* prefix:F:N */
            snprintf(lspclog_prefix, sizeof lspclog_prefix, "%.*s", (int)(c2 - 1 - e), e);
            lspclog_frame = atol(c2); lspclog_frames = atol(c + 1); if (lspclog_frames < 1) lspclog_frames = 1;
        } else if (c) { snprintf(lspclog_prefix, sizeof lspclog_prefix, "%.*s", (int)(c - e), e); lspclog_frame = atol(c + 1); }
        else lspclog_prefix[0] = 1;
    }
    if (ng->vpos == 0 && lspclog_frame >= 0 && (long)ng->frame == lspclog_frame && !lspclog_wr) {
        char p[600]; FILE *f;
        snprintf(p, sizeof p, "%s.vram", lspclog_prefix);
        if ((f = fopen(p, "wb"))) { fwrite(ng->vram, 2, 0x8800, f); fclose(f); }
        snprintf(p, sizeof p, "%s.lo", lspclog_prefix);
        if ((f = fopen(p, "wb"))) { fwrite(ng->zoomy, 1, 0x10000, f); fclose(f); }
        snprintf(p, sizeof p, "%s.wr", lspclog_prefix); lspclog_wr = fopen(p, "w");
        snprintf(p, sizeof p, "%s.spr", lspclog_prefix); lspclog_spr = fopen(p, "w");
        snprintf(p, sizeof p, "%s.pix", lspclog_prefix); lspclog_pix = fopen(p, "wb");
        {   /* graphics for the simulation: sprite tiles with their plane order, FIX tiles (unbanked part) */
            bool cart = ng->sys == SYS_AES && ng->crom;
            snprintf(p, sizeof p, "%s.gfx", lspclog_prefix);
            if ((f = fopen(p, "wb"))) {
                uint32_t n = cart ? ng->crom_size : (uint32_t)sizeof ng->spr;
                fwrite(spr_plane, sizeof spr_plane, 1, f); fwrite(&n, 4, 1, f);
                fwrite(cart ? ng->crom : ng->spr, 1, n, f); fclose(f);
            }
            snprintf(p, sizeof p, "%s.fix", lspclog_prefix);
            const uint8_t *bf = hle_board_fix();
            if ((f = fopen(p, "wb"))) {
                uint32_t n = bf ? 0x20000 : (ng->sys == SYS_AES && ng->fix_size > 0x20000 ? ng->fix_size : 0x20000);
                fwrite(bf ? bf : ng->fix, 1, n, f); fclose(f);
            }
        }
        if (lspclog_wr) fprintf(lspclog_wr, "regs %04x %04x %04x %04x %08x %02x\n", ng->vram_addr, ng->vram_mod, ng->lspc_mode, ng->anim_counter, ng->timer_reload, ng->anim_timer);
    }
    if (ng->vpos == 0 && lspclog_wr && (long)ng->frame == lspclog_frame + lspclog_frames) {
        fclose(lspclog_wr); lspclog_wr = NULL;
        if (lspclog_spr) fclose(lspclog_spr);
        lspclog_spr = NULL;
        if (lspclog_pix) fclose(lspclog_pix);
        lspclog_pix = NULL;
        lspclog_frame = -2;
    }
}

/* the LSPC carries a CPU write out in its next CPU slot: fast VRAM (SCB2-4) at pixels 1 mod 4, slow VRAM
   (SCB1, FIX) at pixels 0 mod 4 and at least one pixel later (measured in the simulation) */
static int vram_land(uint16_t a, int pos)
{
    int px = pos / 2;
    return a >= 0x8000 ? px + ((1 - px) & 3) : px + 1 + ((-(px + 1)) & 3);
}

static void vram_retime(int idx, int pos) { wlog[idx].px = vram_land(wlog[idx].addr, pos); }

static int vram_log(uint16_t a, int pos)
{
    if (a >= 0x8800 || nwlog >= WLOG_MAX) return -1;
    wlog[nwlog].addr = a; wlog[nwlog].old = ng->vram[a]; wlog[nwlog].px = vram_land(a, pos);
    wstamp[a] = wline;
    return nwlog++;
}

/* VRAM word as it was at pixel px of the current line */
static inline uint16_t vram_at(uint16_t a, int px)
{
    if (wstamp[a] != wline) return ng->vram[a];
    uint16_t v = ng->vram[a];
    for (int i = nwlog - 1; i >= 0; i--)
        if (wlog[i].addr == a && wlog[i].px > px) v = wlog[i].old;
    return v;
}

/* ---------- sprites drawn by the host (port.h: --port-render) ----------
 * A game port can take over sprites (video_host_spr[n] set): the parse skips them, and video_host_line draws
 * its own objects into the line's palette indexes after the sprites and before the text layer. nchip = sprites
 * of the video chip on that line (it shows 96 per line at most). */
uint8_t video_host_spr[512];
/* wide picture: the text layer's rows that hold the HUD (a bit per row) and the columns between which its
   middle part lies; set by the game's port. The HUD is only spread while the cell at column hud_l of row
   hud_key_row holds one of the HUD's own tiles ((word & hud_key_mask) == hud_key), so that other screens
   which use these rows - a dialogue box, a title - stay as they are. */
uint32_t video_wide_hud_rows; int video_wide_hud_l, video_wide_hud_r;
int video_wide_hud_key_row; uint16_t video_wide_hud_key_mask, video_wide_hud_key;
bool video_wide_hud_on(void)
{
    return video_wide_hud_rows && (ng->vram[0x7000 + video_wide_hud_l * 32 + video_wide_hud_key_row] & video_wide_hud_key_mask) == video_wide_hud_key;
}
void (*video_host_line)(int vpos, uint16_t *pix, uint16_t *own, int nchip);   /* own[x] = number of the chip's sprite there */
static int act_count[4];
static uint16_t sprown[2][512];
/* tile data (16 x 16, 128 bytes) for a tile number word and its attribute word, NULL if there is none */
const uint8_t *video_sprite_tile(uint16_t lo, uint16_t attr)
{
    uint32_t tile = lo | (uint32_t)(attr & 0xF0) << 12;
    if (!(ng->lspc_mode & 0x08)) {
        if (attr & 0x08) tile = (tile & ~7u) | (ng->anim_counter & 7);
        else if (attr & 0x04) tile = (tile & ~3u) | (ng->anim_counter & 3);
    }
    if (ng->sys != SYS_AES) return &ng->spr[(tile & 0x7FFF) * 128];
    uint32_t tiles = ng->crom_size / 128, mask = 1;
    while (mask < tiles) mask <<= 1;
    if (tile >= tiles) { tile &= mask - 1; if (tile >= tiles) return NULL; }
    return &ng->crom[tile * 128];
}
int video_sprite_pixel(const uint8_t *tile, int x, int y) { return spr_pixel(tile, x, y); }

/* parse for line vpos (runs at the end of line vpos-2) */
static void parse_line(int vpos)
{
    uint16_t *list = act_list[vpos & 3];
    int nact = 0, y = 0, rows = 0, t5 = 5;          /* t5: time in 1/5 pixel */
    for (int n = 1, lim = per_line(); n < MAX_SPRITES && nact < lim; n++) {
        if (video_host_line && video_host_spr[n]) continue;   /* drawn by the host */
        uint16_t scb3 = vram_at((uint16_t)(0x8200 + n), t5 / 5);
        if (!(scb3 & 0x40)) { y = 0x200 - (scb3 >> 7); rows = scb3 & 0x3F; }
        bool on = false;
        if (rows) {
            int sline = (vpos - y) & 0x1FF;
            on = rows > 0x20 || sline < rows * 16;
        }
        if (on) list[nact++] = (uint16_t)n;
        t5 += on ? 8 : 4;
    }
    list[nact] = 0;
    act_count[vpos & 3] = nact;
}

/* render the list of line vpos into the line buffer (runs at the end of line vpos-1) */
static void render_sprites(int vpos)
{
    uint16_t *line = sprbuf[vpos & 1];
    memset(line, 0, sizeof sprbuf[0]);
    const uint16_t *list = act_list[vpos & 3];
    uint16_t *own = sprown[vpos & 1];
    if (video_host_line) memset(own, 0, sizeof sprown[0]);

    if (!ng->spr_disable) {
        const uint16_t *vram = ng->vram;
        int y = 0, rows = 0, zoom_y = 0xFF, x = 0, zoom_x = 0xF;
        uint8_t anim = ng->anim_counter;
        uint32_t crom_tiles = ng->crom_size / 128, crom_mask = 1;
        while (crom_mask < crom_tiles) crom_mask <<= 1;
        crom_mask--;
        bool anim_off = ng->lspc_mode & 0x08;
        (void)vram;

        for (int k = 0, lim = per_line(); k < lim && list[k]; k++) {
            int n = list[k], ta = 4 * k, tt = 4 * k + 6;
            uint16_t scb2 = vram_at((uint16_t)(0x8000 + n), ta), scb3 = vram_at((uint16_t)(0x8200 + n), ta),
                     scb4 = vram_at((uint16_t)(0x8400 + n), ta);
            if (scb3 & 0x40) {
                x = (x + zoom_x + 1) & 0x1FF;
                zoom_x = (scb2 >> 8) & 0xF;
            } else {
                y = 0x200 - (scb3 >> 7);
                rows = scb3 & 0x3F;
                zoom_y = scb2 & 0xFF;
                x = scb4 >> 7;
                zoom_x = (scb2 >> 8) & 0xF;
            }
            /* the parse decided that the sprite is on this line: the render does not check the size again
               (a size changed in between does not drop it, measured in the simulation) */
            int sline = (vpos - y) & 0x1FF;
            int zline = sline & 0xFF;
            bool invert = sline & 0x100;
            if (rows > 0x20) {
                /* endless height: the pattern repeats mirrored */
                if (invert) zline ^= 0xFF;
                int period = (zoom_y + 1) << 1;
                zline %= period;
                if (zline > zoom_y) { zline = period - 1 - zline; invert = !invert; }
            } else {
                if (invert) zline ^= 0xFF;
            }
            uint8_t zy = ng->zoomy[zoom_y << 8 | zline];
            int tile_row = zy >> 4, pix_row = zy & 0xF;
            if (invert) { tile_row ^= 0x1F; pix_row ^= 0xF; }
            tile_row &= 0x1F;

            uint16_t lo = vram_at((uint16_t)(n * 64 + tile_row * 2), tt);
            uint16_t attr = vram_at((uint16_t)(n * 64 + tile_row * 2 + 1), tt);
            uint32_t tile = lo | (uint32_t)(attr & 0xF0) << 12;
            if (!anim_off) {
                if (attr & 0x08) tile = (tile & ~7u) | (anim & 7);
                else if (attr & 0x04) tile = (tile & ~3u) | (anim & 3);
            }
            if (lspclog_spr && (long)ng->frame == lspclog_frame + lspclog_frames - 1) fprintf(lspclog_spr, "%d %d %d %05x %d %d\n", vpos, k, n, (unsigned)tile, pix_row ^ ((attr & 2) ? 0xF : 0), x);
            const uint8_t *td;
            if (ng->sys == SYS_AES) {     /* cartridge: C-ROM; tile number masked like the address decoding */
                if (tile >= crom_tiles) { tile &= crom_mask; if (tile >= crom_tiles) continue; }
                td = &ng->crom[tile * 128];
            } else {
                tile &= 0x7FFF; /* 4 MiB sprite RAM = 32768 tiles */
                td = &ng->spr[tile * 128];
            }
            if (attr & 2) pix_row ^= 0xF;
            uint16_t pbase = (uint16_t)((attr >> 8) << 4);
            bool hflip = attr & 1;
            int ox = x;
            for (int i = 0; i < 16; i++) {
                int sx = hflip ? 15 - i : i;
                if (!hzoom_mask[zoom_x][i]) continue;
                int c = spr_pixel(td, sx, pix_row);
                int px = ox & 0x1FF;
                if (c) { line[px] = (uint16_t)(pbase | c) | 0x8000; own[px] = (uint16_t)n; }
                ox++;
            }
        }
    }
}

/* end of line vpos: output it, render line vpos+1, parse line vpos+2 */
void video_line_end(int vpos, uint32_t *framebuf)
{
    if (vpos >= FIRST_VIS_LINE && vpos < FIRST_VIS_LINE + SCREEN_H)
        video_render_line(vpos, &framebuf[(vpos - FIRST_VIS_LINE) * SCREEN_W]);
    int r = (vpos + 1) % LINES_PER_FRAME, p = (vpos + 2) % LINES_PER_FRAME;
    if (r >= FIRST_VIS_LINE && r < FIRST_VIS_LINE + SCREEN_H) render_sprites(r);
    if (p >= FIRST_VIS_LINE && p < FIRST_VIS_LINE + SCREEN_H) parse_line(p);
}

void video_render_line(int vpos, uint32_t *fb)
{
    const uint16_t *pal = ng->pal[ng->pal_bank];
    uint32_t back = color_lut[pal[0xFFF]];
    for (int x = 0; x < SCREEN_W; x++) fb[x] = back;
    /* the wide picture (--port-wide): 448 pixels of the sprite line, which is 512 pixels around (pixel -64 is
       at 448), from ngl_wide_shift - 64 on; the text layer over its middle, wherever the view is. The text
       layer's outermost columns, which games fill with black tiles to hide the picture's edges, are left out. */
    uint32_t *wl = ngl_wide ? &ngl_widebuf[(vpos - FIRST_VIS_LINE) * WIDE_W] : NULL;
    static int wshift; static bool whud;
    if (vpos == FIRST_VIS_LINE) { wshift = ngl_wide_shift; whud = video_wide_hud_on(); }   /* one view per picture */
    if (wl) for (int x = 0; x < WIDE_W; x++) wl[x] = back;
    if (!ng->video_enable) return;

    /* palette indexes first; colours at the end, at each pixel's time if the palette changed in this line */
    static uint16_t pix[512];
    const uint16_t *line = sprbuf[vpos & 1];
    for (int i = 0; i < 512; i++) pix[i] = line[i] ? (line[i] & 0xFFF) : 0xFFF;
    if (video_host_line && !ng->spr_disable) video_host_line(vpos, pix, sprown[vpos & 1], act_count[vpos & 3]);
    {   /* diagnostics: NGL_WIDESHOT=file.ppm@frame saves the sprites of that frame over the whole width the chip
           computes, 512 pixels: the picture (0-319), what lies to its right (320 up) and, wrapping around, to
           its left (up to 511 = one pixel left of the picture). No text layer. */
        static int on = -1; static long want; static char path[512]; static uint8_t *img;
        if (on < 0) {
            const char *e = getenv("NGL_WIDESHOT"), *at = e ? strrchr(e, '@') : NULL;
            on = at != NULL;
            if (on) { want = atol(at + 1); snprintf(path, sizeof path, "%.*s", (int)(at - e), e); img = calloc(512 * SCREEN_H, 3); }
        }
        if (on == 1 && (long)ng->frame == want) {
            int y = vpos - FIRST_VIS_LINE;
            for (int i = 0; i < 512; i++) {
                uint32_t c = color_lut[pal[line[i] ? (line[i] & 0xFFF) : 0xFFF]];
                uint8_t *o = &img[(y * 512 + i) * 3];
                o[0] = (uint8_t)(c >> 16); o[1] = (uint8_t)(c >> 8); o[2] = (uint8_t)c;
            }
            if (y == SCREEN_H - 1) {
                FILE *f = fopen(path, "wb");
                if (f) { fprintf(f, "P6\n512 %d\n255\n", SCREEN_H); fwrite(img, 3, 512 * SCREEN_H, f); fclose(f); }
                on = 2;
            }
        }
    }

    static uint16_t fixl[SCREEN_W];                           /* the text layer alone, $FFFF = nothing */
    bool gap = true;                                          /* the cells right of the middle part are empty */
    if (wl) {
        for (int x = 0; x < WIDE_W; x++) wl[x] = color_lut[pal[pix[(x - WIDE_X0 + wshift) & 0x1FF]]];
        memset(fixl, 0xFF, sizeof fixl);
    }
    if (!ng->fix_disable) {
        int row = (vpos >> 3) & 31, py = vpos & 7;
        /* cartridge with S data > 128 KiB: row/column banks (MAME neogeo_spr.cpp, BSD-3) */
        bool banked = ng->sys == SYS_AES && ng->fix_size > 0x20000 && cart_fix_banktype;
        int gbank[34] = { 0 };
        if (banked && cart_fix_banktype == 1) {
            int bank = 0, k = 0, y = 0;
            while (y < 32) {
                if (ng->vram[0x7500 + k] == 0x0200 && (ng->vram[0x7580 + k] & 0xff00) == 0xff00) {
                    bank = ng->vram[0x7580 + k] & 3;
                    gbank[y++] = bank;
                }
                gbank[y++] = bank;
                k += 2;
            }
        }
        uint32_t fmask = (ng->sys == SYS_AES && ng->fix_size ? ng->fix_size : 0x20000) - 1;
        /* the LSPC reads the map entry of column col during the line, for the left 4 pixels at line pixel
           9 + 8 col and again for the right 4 at 13 + 8 col (simulation: FIX map latch before each S-ROM fetch) */
        for (int half = 0; half < 320 / 4; half++) {
            int col = half >> 1;
            uint16_t e = vram_at((uint16_t)(0x7000 + col * 32 + row), 9 + 4 * half);
            uint32_t code = e & 0xFFF;
            if (banked) {
                if (cart_fix_banktype == 1) code += 0x1000 * (gbank[(row - 2) & 31] ^ 3);
                else if (cart_fix_banktype == 3) code += 0x3000;   /* no banking: the default bank */
                else code += 0x1000 * (((ng->vram[0x7500 + ((row - 1) & 31) + 32 * (col / 6)] >> (5 - (col % 6)) * 2) & 3) ^ 3);
            }
            const uint8_t *bf = hle_board_fix();   /* the BIOS's FIX ROM (its US screen) */
            const uint8_t *td = bf ? &bf[((e & 0xFFF) * 32) & 0x1FFFF] : &ng->fix[(code * 32) & fmask];
            uint16_t pb = (uint16_t)((e >> 12) << 4);
            if (wl && gap && col >= video_wide_hud_r && col < video_wide_hud_r + 4)
                for (int b = 0; b < 32; b++) if (td[b]) { gap = false; break; }
            for (int k = (half & 1) * 4; k < (half & 1) * 4 + 4; k++) {
                int c = fix_pixel(td, k, py);
                if (c) { pix[col * 8 + k] = (uint16_t)(pb | c); if (wl) fixl[col * 8 + k] = (uint16_t)(pb | c); }
            }
        }
    }

    if (lspclog_pix && (long)ng->frame == lspclog_frame + lspclog_frames - 1) { int16_t v = (int16_t)vpos; fwrite(&v, 2, 1, lspclog_pix); fwrite(pix, 2, SCREEN_W, lspclog_pix); }
    if (nplog) for (int x = 0; x < SCREEN_W; x++) fb[x] = color_lut[pal_at(ng->pal_bank, pix[x], 14 + x)];
    else for (int x = 0; x < SCREEN_W; x++) fb[x] = color_lut[pal[pix[x]]];

    if (wl && !ng->fix_disable) {
        /* a HUD row (video_wide_hud_rows) is spread: what is left of column hud_l goes to the left edge, what
           is right of hud_r to the right edge, the middle stays. Only while the four cells from hud_r on are
           empty, so that a line of text that runs through is not torn apart. */
        bool spread = whud && gap && (video_wide_hud_rows >> ((vpos >> 3) & 31) & 1);
        for (int x = 8; x < SCREEN_W - 8; x++) {
            if (fixl[x] == 0xFFFF) continue;
            int d = !spread ? 0 : (x >> 3) < video_wide_hud_l ? -WIDE_X0 : (x >> 3) >= video_wide_hud_r ? WIDE_X0 : 0;
            wl[WIDE_X0 + x + d] = color_lut[pal[fixl[x]]];
        }
    }
    if (ng->shadow) {
        for (int x = 0; x < SCREEN_W; x++) fb[x] = (fb[x] >> 1 & 0x7F7F7F) | 0xFF000000u;
        if (wl) for (int x = 0; x < WIDE_W; x++) wl[x] = (wl[x] >> 1 & 0x7F7F7F) | 0xFF000000u;
    }
}
