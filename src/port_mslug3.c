/* Metal Slug 3 (set mslug3, NGH 256): port data. Addresses are 68000 addresses in the decrypted P-ROM; A5 is
 * the game's variable base $108000. See docs/port/mslug3.md for the map these come from. */
#include "port.h"
#include "ngcd.h"
#include <neogeorecomp/bus.h>

/* Loops in which the game waits for time to pass (every instruction of each loop):
 *   $5CDC  main loop: waits until the vblank counter -$2BE8(A5) reaches 2 (30 logic ticks per second)
 *   $5D34  main loop, other mode: waits for 1 vblank
 *   $14D6C waits until the vblank handler has emptied the buffer between $1BCA(A5) and $1BCC(A5)
 *   $131C  sound handshake: sends a command and polls the Z80's reply at $320000 (gives up after $8000 rounds,
 *          so without time passing it would fail)
 *   $2888  boot: polls the line counter $3C0006
 *   $100984 routine the game copies into work RAM: sets $7E8C(A5) and waits until the vblank handler clears it
 * Not wait loops, but work that takes several frames on the hardware too (untimed mode then falls back to the
 * clock): the video RAM clear at $7682 and the scene loading around $93B2. */
static const uint32_t yield[] = {
    0x5CDC, 0x5CE2, 0x5D34, 0x5D38, 0x14D6C, 0x14D70,
    0x131C, 0x1322, 0x1328, 0x132C, 0x132E,
    0x2888, 0x288E, 0x2890, 0x2896,
    0x100984, 0x100988,
};

static inline uint8_t  var8(uint32_t off) { return ng_r8(CPU.a[5] + off); }
static inline void rts(void) { CPU.pc = ng_pop32() & 0xFFFFFF; }

/* $1BCEC: ground probe for the object in A0. Calls the height lookup ($18204 for the two objects at $10A0A0 and
 * $10C120, $1E7B6 for all others), then turns the result in D7 into a slope class:
 *   out D7.w = class * 4 (index into the branch table at $1BD6C), or $160 with bit 9 of $68EE(A5) set when there
 *   is no object, the class is above the limit $68E0(A5), or the value is $60 or more.
 *   out D6   = the looked-up value (low byte) and its attribute bits (upper word). */
static void ground_probe(void)
{
    uint32_t obj = CPU.a[0];
    if (!obj) goto none;
    if (obj == 0x10A0A0 || obj == 0x10C120) {
        port_call(0x18204, 0x1BD18);
        CPU.d[7] = (CPU.d[7] & 0xFFFFFF00u) | ng_add8(0x58, (uint8_t)CPU.d[7]);
    } else
        port_call(0x1E7B6, 0x1BD0E);
    {
        uint32_t d7 = CPU.d[7];
        ng_w16(CPU.a[7] - 2, (uint16_t)d7);          /* the original passes the word over the stack */
        uint32_t attr = (d7 >> 8) & 0x1F;
        if (attr == 1 && var8(0x68E3)) d7 = (d7 & 0xFFFFFF00u) | 0x58;
        uint32_t d6 = attr << 16 | (d7 & 0xFF);
        uint16_t w = (uint16_t)d7;
        w = (uint16_t)((w << 2 | w >> 14) & 3);
        d7 = (d7 & 0xFFFF0000u) | w;
        CPU.d[6] = d7;                                /* exg d6,d7 */
        CPU.d[7] = d6;
        if ((uint8_t)CPU.d[6] > var8(0x68E0)) goto none;
        if ((uint8_t)CPU.d[7] >= 0x60) goto none;
        uint16_t v = (uint16_t)CPU.d[7];
        v = ng_add16(v, v);
        v = ng_add16(v, v);
        CPU.d[7] = (CPU.d[7] & 0xFFFF0000u) | v;
        rts();
        return;
    }
none:
    {
        uint32_t ad = CPU.a[5] + 0x68EE;
        ng_w16(ad, (uint16_t)(ng_r16(ad) | 0x200));
        CPU.d[7] = (CPU.d[7] & 0xFFFF0000u) | ng_logic16(0x160);
        rts();
    }
}

static const PortRoutine routines[] = {
    { 0x1BCEC, ground_probe, "ground_probe", 0 },
};

const PortGame port_mslug3 = {
    "mslug3", 0xcf85be5b,
    yield, (int)(sizeof yield / sizeof *yield),
    routines, (int)(sizeof routines / sizeof *routines),
    0x10541B, 2,                              /* -$2BE5(A5), written at $5CFA */
    0,
};
