/* Metal Slug X (set mslugx, NGH 250): port data. Addresses are 68000 addresses in the P-ROM; A5 is the game's
 * variable base $108000. Same engine family as Metal Slug 3 (port_mslug3.c), other addresses. */
#include "port.h"
#include <stdlib.h>

/* Loops in which the game waits for time to pass (every instruction of each loop):
 *   $39B0  main loop: adds to the counter at $700C(A5) until the vblank handler sets bit 7 of -$7F75(A5),
 *          then one logic tick from $3A42 (30 logic ticks per second). Every 65th pass (the counter's carry)
 *          runs the cartridge's protection check at $39BA-$3A34 on the way.
 *   $1B4C, $1B8C  sound commands with handshake: poll the Z80's reply at $320000 with a time limit
 *   $10091C routine the game copies into work RAM: sets $7E8C(A5) and waits until the vblank handler clears it
 *   $11D08 the tile pass waits until the Y pass has taken over the previous frame ($1946 = $1947 of A5); it
 *          never had to in the test run */
static const uint32_t yield[] = {
    0x2622,                                   /* bra to itself: the start-up is done, the interrupts take over */
    0x39B0, 0x39B6, 0x3A38, 0x3A3E,
    0x11D08, 0x11D0C,
    0x1B4C, 0x1B52, 0x1B58, 0x1B5A, 0x1B5C, 0x1B60,
    0x1B8C, 0x1B92, 0x1B98, 0x1B9A, 0x1B9C,
    0x10091C, 0x100920,
};

#include "ngcd.h"
#include <neogeorecomp/bus.h>

/* register parts as the 68000 sees them */
#define W(r)        ((uint16_t)(r))
#define B(r)        ((uint8_t)(r))
#define SETW(r, v)  ((r) = ((r) & 0xFFFF0000u) | (uint16_t)(v))
#define SETB(r, v)  ((r) = ((r) & 0xFFFFFF00u) | (uint8_t)(v))
#define SWAP(r)     ((r) = (r) << 16 | (r) >> 16)
#define D CPU.d
#define A CPU.a
static inline void rts(void) { CPU.pc = ng_pop32() & 0xFFFFFF; }
static inline void flags_clr(void) { CPU.n = 0; CPU.z = 1; CPU.v = 0; CPU.c = 0; }

/* $C79FE: terrain cell. The map at A0 has one byte per 8 x 8 pixels, 64 columns of 64 rows after a header of
 * $88 bytes; rows count from the bottom.
 *   in  D0.w = x, D1.w = y (pixels), A0 = map
 *   out D6 = the cell's byte, D7.w = its offset in the map */
static void terrain_cell(void)
{
    uint16_t x = W(D[0]), y = (uint16_t)~W(D[1]);
    uint16_t off = (uint16_t)((((x & 0x1F8) << 3) | ((y & 0x1F8) >> 3)) + 0x88);
    SETW(D[7], off);
    D[6] = ng_logic8(ng_r8(A[0] + SX16(off)));
    CPU.x = 0;
    rts();
}

/* $1AC4C: distance between two objects. A0 and A1 are objects (0 = none) with a position at $1C/$20 and a
 * second one at $14/$18 (16.16 fixed point).
 *   in  D0/D1 = offset for A0's side, D2/D3 = extent
 *   out D0/D1 = offset between the two, D2/D3 = extent relative to it; unchanged if A0 = A1 */
static void obj_distance(void)
{
    if (A[0] == A[1]) { ng_cmp32(A[1], A[0]); rts(); return; }
    uint32_t d0 = D[0], d1 = D[1], d2 = D[2] + D[0], d3 = D[3] + D[1];
    if (A[0]) {
        d0 += ng_r32(A[0] + 0x1C); d1 += ng_r32(A[0] + 0x20);
        d2 += ng_r32(A[0] + 0x14); d3 += ng_r32(A[0] + 0x18);
    }
    if (A[1]) {
        d0 -= ng_r32(A[1] + 0x1C); d1 -= ng_r32(A[1] + 0x20);
        d2 -= ng_r32(A[1] + 0x14); d3 -= ng_r32(A[1] + 0x18);
    }
    D[0] = d0; D[1] = d1;
    D[2] = d2 - d0;
    D[3] = ng_sub32(d1, d3);
    rts();
}

/* $1ABCC: world position of the object in A0. Its own position (0/4) plus that of the object it is attached to
 * ($10, 0 = none) goes to $14/$18; $25 collects the carries of the low words and the parent's $25. The copy at
 * $1C/$20 follows when the frame stamp $433A(A5) changes: it then takes the previous position, or the new one
 * if the object had no stamp yet ($24 = 0). */
static void obj_world_pos(void)
{
    uint32_t o = A[0];
    A[5] = 0x108000;
    D[2] = ng_r32(o + 0x14); D[3] = ng_r32(o + 0x18);
    A[1] = ng_r32(o + 0x10);
    D[0] = ng_r32(o); D[1] = ng_r32(o + 4);
    D[7] = 0;
    if (A[1]) {
        D[4] = ng_r32(A[1] + 0x14); D[5] = ng_r32(A[1] + 0x18);
        SETW(D[6], ng_add16(W(D[5]), W(D[1])));
        SETW(D[7], ng_addx16(W(D[7]), W(D[7])));
        SETW(D[6], ng_add16(W(D[4]), W(D[0])));
        SETW(D[7], ng_addx16(W(D[7]), W(D[7])));
        D[0] = ng_add32(D[4], D[0]);
        D[1] = ng_add32(D[5], D[1]);
        SETB(D[7], B(D[7]) | ng_r8(A[1] + 0x25));
    }
    ng_w8(o + 0x25, B(D[7]));
    ng_w32(o + 0x14, D[0]); ng_w32(o + 0x18, D[1]);
    SETB(D[5], ng_r8(A[5] + 0x433A));
    SETB(D[4], ng_r8(o + 0x24));
    if (!B(D[4])) {
        ng_w8(o + 0x24, ng_logic8(B(D[5])));
        ng_w32(o + 0x1C, D[0]); ng_w32(o + 0x20, D[1]);
    } else {
        ng_cmp8(B(D[4]), B(D[5]));
        if (B(D[4]) != B(D[5])) {
            ng_w8(o + 0x24, ng_logic8(B(D[5])));
            ng_w32(o + 0x1C, D[2]); ng_w32(o + 0x20, D[3]);
        }
    }
    rts();
}

/* $12938: ground probe for the object in A0. The two objects at $10C72E and $10D7B6 read the terrain map
 * (terrain_cell) and translate the cell's upper bits through the table at $400E(A5); all others use $1431A.
 *   out D7.w = slope class * 4 (index into the branch table at $129F0), 0 for none */
static void ground_probe(void)
{
    if (!A[0]) { D[7] = 0; flags_clr(); rts(); return; }
    if (A[0] == 0x10C72E || A[0] == 0x10D7B6) {
        port_call(0xC79FE, 0x12964);
        SETW(D[7], (W(D[6]) & 0xE0) >> 5);
        CPU.x = 0;
        A[4] = ng_r32(A[5] + 0x400E);
        if (A[4]) SETB(D[7], ng_r8(A[4] + SX16(W(D[7]))));
        if (W(D[7]) == 0x0B) {
            SETW(D[7], 0);
            SWAP(D[7]);
            SETW(D[7], (W(D[6]) & 0x0F) + 0x10);
        } else {
            SWAP(D[7]);
            SETW(D[7], W(D[6]) & 0x0F);
        }
        SETB(D[6], B(D[6]) & 0x10);
    } else
        port_call(0x1431A, 0x1295A);
    SWAP(D[7]);
    if (W(D[7]) == 1 && ng_r8(A[5] + 0x400D)) {
        SETW(D[6], 0);
        D[7] &= 0xFFFF;
    }
    SWAP(D[7]);
    if (B(D[6])) {
        uint32_t ad = A[5] + 0x4012;
        ng_w16(ad, (uint16_t)(ng_r16(ad) | 8));
        if (!ng_r8(A[5] + 0x4008)) { SETW(D[7], 0); flags_clr(); rts(); return; }
    }
    if (W(D[7]) >= 0x1E) { SETW(D[7], 0); flags_clr(); rts(); return; }
    uint16_t v = ng_add16(W(D[7]), W(D[7]));
    SETW(D[7], ng_add16(v, v));
    rts();
}

/* ---------- object movement against the ground and against platform objects ($13776-$13B90) ----------
 * Variables of this block, offsets from A5: */
#define V8(off)        ng_r8(A[5] + (off))
#define V16(off)       ng_r16(A[5] + (off))
#define V32(off)       ng_r32(A[5] + (off))
#define SET8(off, v)   ng_w8(A[5] + (off), (uint8_t)(v))
#define SET16(off, v)  ng_w16(A[5] + (off), (uint16_t)(v))
#define SET32(off, v)  ng_w32(A[5] + (off), (uint32_t)(v))
#define S32(v)         ((int32_t)(v))
#define S16(v)         ((int16_t)(v))
#define SXW(r)         ((uint32_t)(int32_t)S16(W(r)))

/* $1382A: next platform object. $406A(A5) walks a list of object pointers ending in 0 (set up by $1381C: the
 * two objects at $10C72E and $10D7B6); after the list the search goes on in the original code at $1424C. An
 * object counts if it has a shape at $2E with data ($4), and, when the shape has rows ($C), if the rows between
 * its top and bottom edge overlap the vertical range D1..D1+D3 (plus the offsets of the object in A0).
 *   out A1 = the object, or what $1424C finds. true: found here, false: the list has ended. */
static bool platform_next_body(void)
{
    A[3] = V32(0x406A);
    for (;;) {
        A[1] = ng_r32(A[3]);
        ng_cmp32(0, A[1]);
        if (!A[1]) return false;
        A[3] += 4;
        SET32(0x406A, A[3]);
        A[2] = ng_r32(A[1] + 0x2E);
        ng_cmp32(0, A[2]);
        if (!A[2]) continue;
        if (!ng_logic32(ng_r32(A[2] + 4))) continue;
        if (!ng_logic16(ng_r16(A[2] + 0xC))) return true;
        D[4] = D[1];
        D[5] = ng_add32(D[3], D[1]);
        if (A[0]) {
            D[4] = ng_add32(ng_r32(A[0] + 0x20), D[4]);
            D[5] = ng_add32(ng_r32(A[0] + 0x18), D[5]);
        }
        SWAP(D[4]); SWAP(D[5]);
        if (S16(W(D[4])) > S16(W(D[5]))) { uint32_t t = D[4]; D[4] = D[5]; D[5] = t; }
        SETW(D[6], ng_r16(A[1] + 0x34));
        SETW(D[6], ng_sub16(ng_r16(A[2] + 0x10), W(D[6])));
        SETW(D[6], ng_add16(1, W(D[6])));
        SETW(D[6], ng_lsl16(W(D[6]), 4));
        SETW(D[6], ng_add16(ng_r16(A[1] + 0x18), W(D[6])));
        ng_cmp16(W(D[4]), W(D[6]));
        if (S16(W(D[6])) < S16(W(D[4]))) continue;
        SETW(D[7], ng_r16(A[2] + 0x14));
        SETW(D[7], ng_lsl16(W(D[7]), 4));
        SETW(D[6], ng_sub16(W(D[7]), W(D[6])));
        ng_cmp16(W(D[5]), W(D[6]));
        if (S16(W(D[6])) > S16(W(D[5]))) continue;
        return true;
    }
}
static void platform_next(void) { if (platform_next_body()) rts(); else port_tail(0x1424C); }
static void platform_next_from(uint32_t ret) { if (!platform_next_body()) port_call(0x1424C, ret); }

/* $138A0: keep a movement D2/D3 from position D0/D1 inside the limits. Only with $400D(A5) set and $400B(A5)
 * clear; horizontally between $401C and $401C+$4020, vertically (unless $400C is set) between $401E and
 * $401E+$4022 below the offset $69CC(A5). D6 = -1 and one of the flags $4024-$4027 when a movement was cut.
 * The last case (upwards) only cuts when the comparison overflows: kept as in the original. */
static void move_clamp(void)
{
    D[6] = 0;
    if (!V8(0x400D) || V8(0x400B)) return;
    if (D[2]) {
        if (S32(D[2]) >= 0) {
            D[7] = (uint32_t)(uint16_t)(V16(0x401C) + V16(0x4020)) << 16;
            D[7] = D[7] - 1 - D[0];
            if (S32(D[7]) < 0) D[7] = 0;
            if (S32(D[2]) > S32(D[7])) { D[2] = D[7]; D[6] = 0xFFFFFFFF; SET8(0x4024, 0xFF); }
        } else {
            D[7] = ((uint32_t)V16(0x401C) << 16) - D[0];
            if (S32(D[7]) >= 0) D[7] = 0;
            if (S32(D[2]) < S32(D[7])) { D[2] = D[7]; D[6] = 0xFFFFFFFF; SET8(0x4025, 0xFF); }
        }
    }
    if (V8(0x400C) || !D[3]) return;
    if (S32(D[3]) >= 0) {
        D[7] = (uint32_t)(uint16_t)(V16(0x401E) + V16(0x4022)) << 16;
        D[7] = D[7] - V32(0x69CC) - 1 - D[1];
        if (S32(D[7]) < 0) D[7] = 0;
        if (S32(D[3]) > S32(D[7])) { D[3] = D[7]; D[6] = 0xFFFFFFFF; SET8(0x4026, 0xFF); }
    } else {
        D[7] = ((uint32_t)V16(0x401E) << 16) - V32(0x69CC) - D[1];
        ng_cmp32(D[7], D[3]);
        if (!CPU.n) { D[7] = 0; return; }
        if (CPU.v) return;
        D[3] = D[7]; D[6] = 0xFFFFFFFF; SET8(0x4027, 0xFF);
    }
}

/* ---------- one step over the ground ($13214 horizontal, $1351A vertical) ----------
 * After a step the ground is probed again when the position has entered another 8 pixel cell; the class found
 * goes to $4016(A5). Class $38 sets $4014(A5) = 1 and counts as no ground. Horizontally, the step after such a
 * cell ($4014 = 1 -> 2) checks the class against the bit mask $4004(A5): a class in the mask counts as no
 * ground and sets bit 5 of $4012(A5). D4 = -1 says that the ground was probed. */
static void reprobe_h(uint32_t ret)
{
    SWAP(D[0]); SWAP(D[1]);
    port_call(0x12938, ret);
    if (W(D[7]) == 0x38) {
        SET8(0x4014, 1); SETW(D[7], 0);
    } else if (V8(0x4014) == 1) {
        SET8(0x4014, 2);
        D[4] = V32(0x4004);
        if (D[4]) {
            SETW(D[7], ng_lsr16(W(D[7]), 2));
            if (D[4] >> (D[7] & 31) & 1) { SETW(D[7], 0); SET16(0x4012, V16(0x4012) | 0x20); }
            SETW(D[7], ng_lsl16(W(D[7]), 2));
        }
    }
    SET32(0x4016, D[7]);
    SWAP(D[0]); SWAP(D[1]);
    D[4] = 0xFFFFFFFF;
}
static void reprobe_v(uint32_t ret)
{
    SWAP(D[0]); SWAP(D[1]);
    port_call(0x12938, ret);
    if (W(D[7]) == 0x38) {
        SET8(0x4014, 1); SETW(D[7], 0);
    } else
        SET8(0x4014, 0);
    SET32(0x4016, D[7]);
    SWAP(D[0]); SWAP(D[1]);
    D[4] = 0xFFFFFFFF;
}
/* move the position (D0 or D1) by amt; true when it entered another cell */
static bool advance(uint32_t *pos, uint32_t amt)
{
    D[4] = *pos & 0x7FFFF;
    *pos = ng_add32(amt, *pos);
    D[4] = ng_add32(amt, D[4]);
    SWAP(D[4]);
    return W(D[4]) >= 8;
}
static void step_done(uint32_t d6) { D[6] = ng_logic32(d6); rts(); }
static void clamp_step(uint32_t want)             /* D5 = want, at most 8 pixels either way */
{
    D[5] = want;
    D[4] = 0x80000;
    if (S32(D[5]) > S32(D[4])) D[5] = D[4];
    else {
        D[4] = ng_neg32(D[4]);
        if (S32(D[5]) < S32(D[4])) D[5] = D[4];
    }
}

/* The four paths marked "new cell ... slope" cannot be reached: the distance $12AD4 / $12CBA give always ends
 * inside the cell the position is in (constructed inputs never got there in millions of tries either). */
/* $13214: one horizontal step of at most 8 pixels out of the movement D2 from D0/D1; D7.w = ground class under
 * the object. On a slope ($12AD4 gives the distance to its end in D6, $80000000 for none) the step first goes to
 * the end of the slope, where $12EE2 moves the object up or down; $129EC selects the class' routine.
 *   out D2 = movement left, D6 = -1 if the object changed ground, D7 = class, $4016(A5) updated */
static void ground_step_h(void)
{
    uint32_t d5;
    if (!D[2]) { PORT_PROBED("mslugx ground_step_h: no movement"); step_done(0); return; }
    if (W(D[7])) {
        port_call(0x12AD4, 0x13228);
        if (D[6] != 0x80000000u && S32(D[6] ^ D[2]) >= 0) {
            D[5] = D[6] ^ D[2];
            if (S32(D[6]) < 0) D[6] = ng_add32(1, D[6]);
            if (!D[6]) {
                port_call(0x129EC, 0x1324A);
                if (W(D[7])) port_call(0x12EE2, 0x13254);
                step_done(0xFFFFFFFF);
                return;
            }
            D[5] = D[2];
            D[2] = ng_sub32(D[6], D[2]);
            D[5] ^= D[2];
            if (S32(D[5]) >= 0) {
                port_call(0x129EC, 0x13266);
                if (W(D[7])) port_call(0x12EE2, 0x13270);
                if (advance(&D[0], D[6])) { PORT_UNTESTED("mslugx ground_step_h: new cell at the end of a slope"); reprobe_h(0x1328E); }
                step_done(0xFFFFFFFF);
            } else {
                D[2] = ng_add32(D[6], D[2]);
                if (advance(&D[0], D[2])) { PORT_UNTESTED("mslugx ground_step_h: new cell on a slope"); reprobe_h(0x132FA); }
                D[2] = 0;
                step_done(0);
            }
            return;
        }
        if (D[6] != 0x80000000u) D[5] = D[6] ^ D[2];
    }
    clamp_step(D[2]);
    SET16(0x401A, W(D[7]));
    d5 = D[5];
    if (V16(0x4018) == 0x3C) {
        if (advance(&D[0], D[5])) reprobe_h(0x13394);
        D[5] = d5;
        if (W(D[7]) == 0x3C) { D[2] = ng_sub32(D[5], D[2]); step_done(0); return; }
    } else {
        if (advance(&D[0], D[5])) reprobe_h(0x13410);
        D[5] = d5;
    }
    if (S16(W(D[4])) >= 0 || !W(D[7])) goto plain;
    port_call(0x12AD4, 0x1346A);
    if (D[6] == 0x80000000u) goto plain;
    if (S32(D[6]) >= 0) D[6] = ng_add32(1, D[6]);
    D[2] = ng_sub32(D[5], D[2]);
    D[5] ^= D[6];
    if (S32(D[5]) >= 0) { step_done(0); return; }
    D[2] = ng_sub32(D[6], D[2]);
    port_call(0x129EC, 0x1348A);
    if (!W(D[7])) {
        D[2] = ng_add32(D[6], D[2]);
        SET16(0x4012, V16(0x4012) | 0x100);
        step_done(0);
        return;
    }
    port_call(0x12EE2, 0x13494);
    if (advance(&D[0], D[6])) reprobe_h(0x134B2);
    if (S16(W(D[4])) < 0) SETW(D[7], V16(0x401A));
    step_done(0xFFFFFFFF);
    return;
plain:
    D[2] = ng_sub32(D[5], D[2]);
    step_done(0);
}

/* $1351A: the same for one vertical step out of D3 ($12CBA for the slope, $13204 at its end) */
static void ground_step_v(void)
{
    uint32_t d5;
    if (!D[3]) { PORT_PROBED("mslugx ground_step_v: no movement"); step_done(0); return; }
    if (W(D[7])) {
        port_call(0x12CBA, 0x1352E);
        if (D[6] != 0x80000000u) {
            D[5] = D[6] ^ D[3];
            if (S32(D[5]) >= 0) {
                if (S32(D[6]) < 0) D[6] = ng_add32(1, D[6]);
                if (!D[6]) {
                    port_call(0x129EC, 0x13550);
                    if (W(D[7])) port_call(0x13204, 0x1355A);
                    step_done(0xFFFFFFFF);
                    return;
                }
                D[5] = D[3];
                D[3] = ng_sub32(D[6], D[3]);
                D[5] ^= D[3];
                if (S32(D[5]) >= 0) {
                    port_call(0x129EC, 0x1356C);
                    if (W(D[7])) port_call(0x13204, 0x13576);
                    if (advance(&D[1], D[6])) { PORT_UNTESTED("mslugx ground_step_v: new cell at the end of a slope"); reprobe_v(0x13594); }
                    step_done(0xFFFFFFFF);
                } else {
                    D[3] = ng_add32(D[6], D[3]);
                    if (advance(&D[1], D[3])) { PORT_UNTESTED("mslugx ground_step_v: new cell on a slope"); reprobe_v(0x135DE); }
                    D[3] = 0;
                    step_done(0);
                }
                return;
            }
        }
    }
    clamp_step(D[3]);
    SET16(0x401A, W(D[7]));
    d5 = D[5];
    if (V16(0x4018) == 0x3C) {
        if (advance(&D[1], D[5])) reprobe_v(0x13656);
        D[5] = d5;
        if (W(D[7]) == 0x3C) { D[3] = ng_sub32(D[5], D[3]); step_done(0); return; }
    } else {
        if (advance(&D[1], D[5])) reprobe_v(0x136B0);
        D[5] = d5;
    }
    if (S16(W(D[4])) >= 0 || !W(D[7])) goto plain;
    port_call(0x12CBA, 0x136E8);
    if (D[6] == 0x80000000u) goto plain;
    if (S32(D[6]) >= 0) D[6] = ng_add32(1, D[6]);
    D[3] = ng_sub32(D[5], D[3]);
    D[5] ^= D[6];
    if (S32(D[5]) >= 0) { step_done(0); return; }
    D[3] = ng_sub32(D[6], D[3]);
    port_call(0x129EC, 0x13708);
    if (!W(D[7])) {
        D[3] = ng_add32(D[6], D[3]);
        SET16(0x4012, V16(0x4012) | 0x100);
        step_done(0);
        return;
    }
    port_call(0x13204, 0x13712);
    if (advance(&D[1], D[6])) reprobe_v(0x13730);
    if (S16(W(D[4])) < 0) SETW(D[7], V16(0x401A));
    step_done(0xFFFFFFFF);
    return;
plain:
    D[3] = ng_sub32(D[5], D[3]);
    step_done(0);
}

/* $13776: move by D2/D3 from D0/D1 over the ground, in steps: $1351A takes a vertical step, $13214 a
 * horizontal one, alternating by the remainder kept in $4028(A5) so that the path follows the straight line.
 * The ground class under the start goes to $4016(A5) ($4014 = 1 for class $38). */
static void move_over_ground(void)
{
    A[5] = 0x108000;
    SWAP(D[0]); SWAP(D[1]);
    SET8(0x4014, 0);
    port_call(0x12938, 0x1378A);
    SET32(0x4016, D[7]);
    if (W(D[7]) == 0x38) SET8(0x4014, 1);
    SWAP(D[0]); SWAP(D[1]);
    SET32(0x4028, 0);
    if (D[2]) goto horizontal;
    if (!D[3]) goto done;
vertical:
    port_call(0x1351A, 0x137B4);
    if (D[3]) {
        D[5] = D[2];
        if (!D[5]) goto vertical;
        if (S32(D[5]) < 0) D[5] = 0u - D[5];
        uint32_t r = V32(0x4028) + D[5];
        SET32(0x4028, r);
        if (S32(r) >= 0) goto horizontal;
        if (B(D[6])) goto horizontal;
        goto vertical;
    }
    if (!D[2]) goto done;
horizontal:
    port_call(0x13214, 0x137DE);
    if (D[2]) {
        D[5] = D[3];
        if (!D[5]) goto horizontal;
        if (S32(D[5]) < 0) D[5] = 0u - D[5];
        uint32_t r = V32(0x4028) - D[5];
        SET32(0x4028, r);
        if (S32(r) < 0) goto vertical;
        if (B(D[6])) goto vertical;
        goto horizontal;
    }
    if (D[3]) goto vertical;
done:
    if (V16(0x4018) == 0x3C) SET16(0x4012, V16(0x4012) | 0x200);
}

/* $13968: move the object in A0 by D2/D3 (16.16, at most 255 pixels each way) and collide: limits
 * (move_clamp), the ground (move_over_ground), and every platform object in reach (platform_next), on which the
 * object may come to stand - the highest support found is kept in $405C (height), $4060 (object) and $4064
 * (ground class). When a platform changes the possible movement the search starts over with it; the same
 * platform twice with the same movement, or a cut at the limits, ends it with bit 7 of $4012(A5). The end of the
 * routine (from $13B92) is still the original code. */
static void move_collide(void)
{
    A[5] = 0x108000;
    if (S32(D[2]) > 0x00FFFFFF) D[2] = 0x00FFFFFF;
    if (S32(D[3]) > 0x00FFFFFF) D[3] = 0x00FFFFFF;
    if (S32(D[2]) < S32(0xFF000000u)) D[2] = 0xFF000000u;
    if (S32(D[3]) < S32(0xFF000000u)) D[3] = 0xFF000000u;
    SET32(0x4024, 0); SET16(0x4012, 0);
    SET16(0x4044, 0xFFFF); SET16(0x4050, 0xFFFF);
    SET32(0x4060, 0); SET32(0x405C, 0x80000000u); SET32(0x4064, 0x4000);
again:
    D[7] = 0;
    A[1] = 0;
    port_call(0x1AC4C, 0x139CA);
    A[0] = A[1];
    SET32(0x402C, D[0]); SET32(0x4030, D[1]);
    move_clamp();
    if (B(D[6])) {
        if (V16(0x4024) == 0xFFFF || V16(0x4026) == 0xFFFF) goto blocked;
        if (A[0] == V32(0x4044)) {
            if (D[2] == V32(0x4048) && D[3] == V32(0x404C)) goto blocked;
            SET32(0x4048, D[2]); SET32(0x404C, D[3]);
        } else if (S16(V16(0x4044)) < 0) {
            SET32(0x4044, A[0]); SET32(0x4048, D[2]); SET32(0x404C, D[3]);
        }
        SET16(0x4050, 0xFFFF);
    }
    port_call(0x1381C, 0x13A3C);
    platform_next_from(0x13A40);
    while (A[1]) {
        port_call(0x1AC4C, 0x13A4E);
        A[0] = A[1];
        if (A[0] != V32(0x4050)) {
            SET32(0x4034, D[0]); SET32(0x4038, D[1]); SET32(0x403C, D[2]); SET32(0x4040, D[3]);
            move_over_ground();
            bool below = true;                        /* probe the ground 8 pixels further down */
            if (V8(0x4009)) {
                D[2] = 0; D[3] = 0xFFFFFFFF;
                if (V8(0x4013) & 0x20) goto probe;
            } else {
                D[2] = V32(0x403C); D[3] = V32(0x4040) - 1;
            }
            D[7] = V32(0x4016);
            if (W(D[7])) {
                port_call(0x129EC, 0x13A94);
                port_call(0x12CBA, 0x13A98);
                if (D[6] > 0x80000000u) below = false;
            }
            if (below) {
probe:
                SWAP(D[0]); SWAP(D[1]);
                SETW(D[1], W(D[1]) - 8);
                port_call(0x12938, 0x13AAC);
                SETW(D[1], W(D[1]) + 8);
                SWAP(D[1]); SWAP(D[0]);
                if (!W(D[7])) goto moved;
                if (V16(0x4018) == 0x3C && W(D[7]) == 0x3C) goto moved;
                port_call(0x129EC, 0x13ACE);
                port_call(0x12CBA, 0x13AD2);
                if (D[6] == 0x80000000u) goto moved;
                D[6] -= 0x80000;
            }
            if (S32(D[6]) >= S32(V32(0x405C))) { SET32(0x405C, D[6]); SET32(0x4064, D[7]); SET32(0x4060, A[0]); }
moved:
            D[2] = D[0]; D[3] = D[1];
            D[0] = V32(0x4034); D[1] = V32(0x4038);
            D[2] -= D[0]; D[3] -= D[1];
            if (D[2] != V32(0x403C) || D[3] != V32(0x4040)) {   /* the platform changed the movement */
                if (V16(0x4024) == 0xFFFF || V16(0x4026) == 0xFFFF) goto blocked;
                if (A[0] == V32(0x4044)) {
                    if (D[2] == V32(0x4048) && D[3] == V32(0x404C)) goto blocked;
                    SET32(0x4048, D[2]); SET32(0x404C, D[3]);
                } else if (S16(V16(0x4044)) < 0) {
                    SET32(0x4044, A[0]); SET32(0x4048, D[2]); SET32(0x404C, D[3]);
                }
                SET32(0x4050, A[0]);
                SET32(0x4054, V32(0x4064)); SET32(0x4058, V32(0x405C));
                goto again;
            }
        }
        platform_next_from(0x13B7A);
    }
    goto end;
blocked:
    SET16(0x4012, V16(0x4012) | 0x80);
end:
    D[0] = ng_add32(D[2], D[0]);
    D[1] = ng_add32(D[3], D[1]);
    D[6] = V32(0x405C);
    A[1] = V32(0x4060);
    D[7] = V32(0x4064);
    /* the result: $12E64 (still the original code) for the ground found, then the new position relative to
       the object the mover now stands on (A1), and the way that was left */
    SETW(D[5], W(D[7]));
    port_call(0x12E64, 0x13B98);
    SWAP(D[7]);
    bool ground = false;                              /* stays on the level's ground: A1 = $10E968 */
    if (D[6] != 0xFFFFFFFFu) {
        if (!V8(0x4009) || D[6] == 0x80000000u) ground = true;
        else { D[6] += 1; D[1] += D[6]; }
    }
    if (!ground) {
        SET16(0x4012, V16(0x4012) | 1);
        if (W(D[7]) == 9) ground = true;
    }
    if (ground) A[1] = 0x10E968;
    SWAP(D[7]);
    D[2] = D[0]; D[3] = D[1];
    if (A[0]) { D[2] += ng_r32(A[0] + 0x14); D[3] += ng_r32(A[0] + 0x18); }
    D[0] = V32(0x402C); D[1] = V32(0x4030);
    A[0] = A[1];
    if (A[0]) {
        D[0] -= ng_r32(A[0] + 0x1C); D[1] -= ng_r32(A[0] + 0x20);
        D[2] -= ng_r32(A[0] + 0x14); D[3] -= ng_r32(A[0] + 0x18);
    }
    D[2] -= D[0]; D[3] -= D[1];
    D[0] += D[2];
    D[1] = ng_add32(D[3], D[1]);
    SETW(D[6], V16(0x4012));
    SETW(D[4], ng_logic16(V16(0x4068)));
    rts();
}

/* ---------- platform search ($14160, $1424C) ----------
 * Up to 8 platform slots of $40 bytes at $406E(A5): $00-$10 position data and parent as in an object, $26 the
 * object, $2C/$30 and $34/$38 its box. $426E(A5) and $4280(A5) hold, per 32 pixel column and row, a bit mask
 * of the slots that reach into it. */

/* $14160: start a search for the movement D2/D3 from D0/D1 (plus the offsets of the object in A0): the box the
 * movement covers goes to $4292(A5), the slots that may touch it to the mask $42A2(A5); $42A4(A5) = 7 is the
 * slot the search continues with. Nothing to do unless $4008(A5) or $4290(A5) is set. */
static void platform_search_begin(void)
{
    SET16(0x42A4, 7); SET8(0x42A2, 0);
    if (!ng_logic8(V8(0x4008)) && !ng_logic8(V8(0x4290))) { rts(); return; }
    uint32_t s0 = D[0], s1 = D[1], s2 = D[2], s3 = D[3], sa = A[0], t;
    D[2] = ng_add32(D[0], D[2]); D[3] = ng_add32(D[1], D[3]);
    if (A[0]) {
        D[0] = ng_add32(ng_r32(A[0] + 0x1C), D[0]); D[1] = ng_add32(ng_r32(A[0] + 0x20), D[1]);
        D[2] = ng_add32(ng_r32(A[0] + 0x14), D[2]); D[3] = ng_add32(ng_r32(A[0] + 0x18), D[3]);
    }
    if (S32(D[0]) > S32(D[2])) { t = D[0]; D[0] = D[2]; D[2] = t; }
    if (S32(D[1]) > S32(D[3])) { t = D[1]; D[1] = D[3]; D[3] = t; }
    SET32(0x4292, D[0]); SET32(0x4296, D[1]); SET32(0x429A, D[2]); SET32(0x429E, D[3]);
    SWAP(D[0]); SWAP(D[1]); SWAP(D[2]); SWAP(D[3]);
    SETW(D[4], 0xFF80);
    SETW(D[2], ng_sub16(W(D[4]), W(D[2]))); if (CPU.n) goto out;
    SETW(D[0], ng_sub16(W(D[4]), W(D[0]))); if (CPU.n) { D[0] = 0; }
    SETW(D[4], 0x80);
    SETW(D[3], ng_sub16(W(D[4]), W(D[3]))); if (CPU.n) goto out;
    SETW(D[1], ng_sub16(W(D[4]), W(D[1]))); if (CPU.n) D[1] = 0;
    SETW(D[4], 0x23F);
    if (S16(W(D[0])) > S16(W(D[4]))) goto out;
    if (S16(W(D[2])) > S16(W(D[4]))) SETW(D[2], W(D[4]));
    SETW(D[4], 0x1FF);
    if (S16(W(D[1])) > S16(W(D[4]))) goto out;
    if (S16(W(D[3])) > S16(W(D[4]))) { PORT_PROBED("mslugx platform_search_begin: lower edge"); SETW(D[3], W(D[4])); }
    SETW(D[0], ng_lsr16(W(D[0]), 5)); SETW(D[2], ng_lsr16(W(D[2]), 5));
    SETW(D[2], ng_sub16(W(D[0]), W(D[2])));
    SETW(D[1], ng_lsr16(W(D[1]), 5)); SETW(D[3], ng_lsr16(W(D[3]), 5));
    SETW(D[3], ng_sub16(W(D[1]), W(D[3])));
    D[7] = 0; D[6] = 0;
    A[1] = A[5] + 0x426E + SX16(W(D[0]));
    do { SETB(D[7], B(D[7]) | ng_r8(A[1])); A[1]++; SETW(D[2], W(D[2]) - 1); } while (W(D[2]) != 0xFFFF);
    A[1] = A[5] + 0x4280 + SX16(W(D[1]));
    do { SETB(D[6], B(D[6]) | ng_r8(A[1])); A[1]++; SETW(D[3], W(D[3]) - 1); } while (W(D[3]) != 0xFFFF);
    SETB(D[7], B(D[7]) & B(D[6]));
    SET8(0x42A2, B(D[7]));
out:
    if (!ng_logic8(V8(0x4008))) {
        SETB(D[0], V8(0x4290));
        SET8(0x42A2, ng_logic8(V8(0x42A2) & B(D[0])));
    }
    D[0] = s0; D[1] = s1; D[2] = s2; D[3] = s3; A[0] = sa;
    rts();
}

/* $1424C: next slot of the mask $42A2(A5), from slot $42A4(A5) downwards, whose box overlaps the box of the
 * search. Not the slot of the moving object itself ($6A(A6)) and not one that is attached to it (up to three
 * parents). out A1 = the slot, or 0 when the mask is used up. */
static void platform_search_next(void)
{
    SETB(D[6], ng_logic8(V8(0x42A2)));
    if (!B(D[6])) { A[1] = 0; rts(); return; }
    A[1] = A[5] + 0x406E;
    SETW(D[7], V16(0x42A4));
    SETW(D[5], W(D[7]));
    SETW(D[5], ng_lsl16(W(D[5]), 6));
    A[1] += SX16(W(D[5]));
    uint32_t s0 = D[0], s1 = D[1], s2 = D[2], s3 = D[3];
    D[0] = V32(0x4292); D[1] = V32(0x4296); D[2] = V32(0x429A); D[3] = V32(0x429E);
    A[4] = A[6] + 0x28;
    bool found = false;
    do {
        if (B(D[6]) & 0x80) {
            SETB(D[5], ng_r8(A[6] + 0x6A));
            if (B(D[5]) != B(D[7]) && ng_r16(A[1] + 0x26)) {
                bool own = false;
                A[3] = ng_r32(A[1] + 0x10);
                if (A[3]) {
                    if (A[4] == A[3]) own = true;
                    else if ((A[3] = ng_r32(A[3] + 0x10)) != 0) {
                        if (A[4] == A[3]) own = true;
                        else if ((A[3] = ng_r32(A[3] + 0x10)) != 0) {
                            
                            if (A[4] == A[3]) own = true;
                        }
                    }
                }
                if (!own && S32(D[2]) >= S32(ng_r32(A[1] + 0x2C)) && S32(D[0]) <= S32(ng_r32(A[1] + 0x34)) &&
                    S32(D[3]) >= S32(ng_r32(A[1] + 0x30)) && S32(D[1]) <= S32(ng_r32(A[1] + 0x38)))
                    found = true;
            }
        }
        if (!found) A[1] -= 0x40;
        SETW(D[7], ng_sub16(1, W(D[7])));
        SETB(D[6], ng_add8(B(D[6]), B(D[6])));
    } while (!found && B(D[6]));
    SET16(0x42A4, W(D[7]));
    SET8(0x42A2, ng_logic8(B(D[6])));
    D[0] = s0; D[1] = s1; D[2] = s2; D[3] = s3;
    if (!found) A[1] = 0;
    rts();
}

/* $140C4: the object in A6 enters its platform slot ($6A(A6), 0-7): the slot gets the object (A0), its position
 * and its parent, and its world position (obj_world_pos); $13F82 then works out the box. Finding a free slot
 * ($6A = $FF) is still the original code. */
static void platform_register(void)
{
    D[2] = ng_r8(A[6] + 0x6A);
    if (B(D[2]) == 0xFF) { port_tail(0x140D2); return; }
    if (W(D[2]) >= 8) { PORT_PROBED("mslugx platform_register: slot number above 7"); port_tail(0x1411E); return; }   /* an error: trap 15, with the flags of the test */
    SET16(0x42A4, W(D[2]));
    SETW(D[2], ng_lsl16(W(D[2]), 6));
    A[4] = A[5] + 0x406E + SX16(W(D[2]));
    ng_w32(A[4] + 0x26, A[0]);
    SWAP(D[0]); SWAP(D[1]);
    SETW(D[0], 0); SETW(D[1], 0);
    D[0] = ng_add32(ng_r32(A[6] + 0x28), D[0]);
    D[1] = ng_add32(ng_r32(A[6] + 0x2C), D[1]);
    D[2] = ng_r32(A[6] + 0x30); D[3] = ng_r32(A[6] + 0x34); A[1] = ng_r32(A[6] + 0x38);
    A[0] = A[4];
    ng_w32(A[0], D[0]); ng_w32(A[0] + 4, D[1]); ng_w32(A[0] + 8, D[2]); ng_w32(A[0] + 12, D[3]); ng_w32(A[0] + 16, A[1]);
    port_call(0x1ABCC, 0x1415C);
    port_tail(0x13F82);
}

/* ---------- animation scripts and the sprite queue ($427E, $4364, $A03E) ---------- */

/* $A03E: queue one sprite piece. The routine at $3F64(A5) decides (D7 = 0: not shown); the piece (D0, D1,
 * D7: 12 bytes) goes onto the stack that grows down from $1004 of the current frame's buffer ($1948(A5), or
 * $294E(A5) when $1946(A5) is negative), and D5 with its offset into the list at $400 of the buffer. */
static void piece_queue(void)
{
    A[0] = V32(0x3F64);
    port_call(A[0] & 0xFFFFFF, 0xA044);
    if (!ng_logic32(D[7])) { rts(); return; }
    /* wide view: an object without a parent ($38(A6); the world's objects have the camera, $10E968) is placed on the screen, not in
       the world - the big letters of "mission start", the continue count. While the view is held at the world's
       edge the original picture is not in its middle, so these move with the view. */
    if (ngl_wide && !ng_r32(A[6] + 0x38)) {
        int x = (int16_t)(D[0] >> 16), y = 496 - (int16_t)D[0], d = ngl_wide_shift;
        /* in the HUD's rows at the top (the soldiers to choose from when joining in) they go to the edges with
           the HUD: left of the time to the left edge, right of it to the right edge */
        if (y >= 0 && y < 48 && video_wide_hud_on()) d += x < 8 * video_wide_hud_l ? -WIDE_X0 : x >= 8 * video_wide_hud_r ? WIDE_X0 : 0;
        D[0] += (uint32_t)d << 16;
    }
    A[0] = A[5] + 0x1948;
    if (V8(0x1946) & 0x80) A[0] = A[5] + 0x294E;
    A[4] = A[0] + 0x400;
    A[3] = ng_r32(A[4]);
    ng_cmp32(A[4], A[3]);
    if (A[3] >= A[4]) { rts(); return; }              /* the list is full */
    SWAP(D[5]);
    SETW(D[5], ng_r16(A[0] + 0x1004));
    SETW(D[5], ng_sub16(0xC, W(D[5])));
    ng_w16(A[0] + 0x1004, W(D[5]));
    SETB(D[1], B(D[1]) & 7);
    uint32_t at = A[0] + SX16(W(D[5]));
    ng_w32(at, D[0]); ng_w32(at + 4, D[1]); ng_w32(at + 8, D[7]);
    SWAP(D[5]);
    ng_w32(A[3], D[5]);
    A[3] += 4;
    ng_w32(A[4], ng_logic32(A[3]));
    rts();
}

/* $4364: script command "piece". Seven bytes at A1: flags, x, y offset, and a long for the tiles. The offsets
 * are doubled with the two low flag bits as half steps, mirrored by the object's flip bits ($12(A6)), added
 * to its position ($3C/$40(A6)) and corrected by the two low bits of $4D(A6). Not queued while the object
 * blinks ($5F(A6) bit 3, odd frames of -$7FF1(A5)) or the animation is stopped ($4(A0) negative).
 * The palette comes from $16(A6), or from one of four at $19(A6) chosen by the flags. */
static void anim_piece_body(void)
{
    D[5] = ng_r8(A[1]); SETB(D[0], ng_r8(A[1] + 1)); SETB(D[6], ng_r8(A[1] + 2));
    D[7] = ng_logic32(ng_r32(A[1] + 3));
    A[1] += 7;
    if (ng_r8(A[6] + 0x5F) & 8) {
        if (ng_r8(A[5] - 0x7FF1) & 1) { CPU.z = 0; return; }
        CPU.z = 1;
    } else CPU.z = 1;
    if (ng_logic8(ng_r8(A[0] + 4)) & 0x80) return;
    D[1] = ng_r32(A[6] + 0x12);
    SETW(D[0], (uint16_t)(int16_t)(int8_t)B(D[0]));
    SETW(D[6], (uint16_t)(int16_t)(int8_t)B(D[6]));
    SETB(D[5], ng_lsr8(B(D[5]), 1)); SETW(D[6], ng_addx16(W(D[6]), W(D[6])));
    SETB(D[5], ng_lsr8(B(D[5]), 1)); SETW(D[0], ng_addx16(W(D[0]), W(D[0])));
    if (D[1] & 1) D[0] = ng_neg32(D[0]);
    if (D[1] & 2) SETW(D[6], ng_neg16(W(D[6])));
    SETW(D[0], ng_add16(ng_r16(A[6] + 0x3C), W(D[0])));
    SETW(D[6], ng_add16(ng_r16(A[6] + 0x40), W(D[6])));
    D[3] = 0;
    SETB(D[2], ng_r8(A[6] + 0x4D));
    SETB(D[2], ng_lsr8(B(D[2]), 1)); SETW(D[0], ng_subx16(0, W(D[0])));
    SETB(D[2], ng_lsr8(B(D[2]), 1)); SETW(D[6], ng_subx16(0, W(D[6])));
    SWAP(D[0]);
    SETW(D[0], W(D[6]));
    SETB(D[4], B(D[5]) & 3);
    SETB(D[1], B(D[1]) ^ B(D[4]));
    SETW(D[4], ng_r16(A[6] + 0x16));
    SETB(D[4], ng_asr8(B(D[4]), 1));
    if (!CPU.n && CPU.c) {
        SETB(D[4], B(D[1]));
        SETW(D[1], W(D[4]));
    } else {
        SETW(D[5], ng_lsr16(W(D[5]), 2));
        if (W(D[5]) < 4) {
            SETB(D[4], B(D[1]));
            SETB(D[1], ng_r8(A[6] + 0x19 + SX16(W(D[5]))));
            SETW(D[1], ng_lsl16(W(D[1]), 8));
            SETB(D[1], B(D[4]));
        }
    }
    SETW(D[5], ng_r16(A[6] + 0x1E));
    ng_push32(A[1]); ng_push32(A[0]);
    port_call(0xA03E, 0x440C);
    A[0] = ng_pop32(); A[1] = ng_pop32();
}
static void anim_piece(void) { anim_piece_body(); rts(); }

/* $427E: run the animation script of the state in A0 for the object in A6. (A0) points to the script; $4(A0)
 * is the time left of the current frame, $6(A0) the speed. The command bytes are multiples of 4 (offsets into
 * the branch table at $42C0). Command 0 ends a frame: its byte is the frame's duration, 0 holds it for ever.
 * When the time is used up the script pointer moves on; an animation running backwards in time (negative)
 * shows the next frame at once. Command 4 queues a piece (anim_piece), $28 - also right after a frame - ends
 * the animation (D7 = -1); the other commands jump, set object fields or call out.
 * -$1C20(A5) counts the frames shown, $17(A6) counts down. */
static void anim_run(void)
{
    D[7] = ng_logic32(ng_r32(A[0]));
    if (!D[7]) {  CPU.c = 1; rts(); return; }
    A[1] = D[7];
    ng_w8(A[5] - 0x1C20, 0);
    if ((int8_t)ng_r8(A[6] + 0x17) > 0) ng_w8(A[6] + 0x17, (uint8_t)(ng_r8(A[6] + 0x17) - 1));
    for (;;) {
        D[7] = ng_r8(A[1]);
        A[1]++;
        if (W(D[7]) == 4) {
            ng_push32(0x4360 | ng_pc_hi);
            anim_piece_body();
            A[7] += 4;
            continue;
        }
        if (W(D[7]) == 0x28) goto ended;
        if (W(D[7]) != 0) {
            /* the other commands; all but $10 store the script pointer and go on */
            switch (W(D[7])) {
            case 0x08:                                /* jump */
                A[1] = ng_r32(A[1] + 1);
                break;
            case 0x0C:                                /* jump if a byte of the object is (not) zero */
                SETB(D[1], ng_r8(A[1]) ? 0xFF : 0);
                SETW(D[0], ng_r16(A[1] + 1));
                D[7] = ng_r32(A[1] + 3);
                A[1] += 7;
                SETB(D[0], ng_r8(A[6] + SXW(D[0])) ? 0xFF : 0);
                if (B(D[0]) == B(D[1])) A[1] = D[7];
                break;
            case 0x10:                                /* one of several pieces, chosen by a byte of the object */
                D[0] = ng_r8(A[1]);
                SETW(D[1], ng_r16(A[1] + 1));
                A[1] += 3;
                ng_push32(A[1] + SXW(D[1]));
                SETB(D[0], ng_r8(A[6] + SXW(D[0])));
                SETW(D[0], W(D[0]) << 3);
                if (W(D[0]) >= W(D[1])) { SETW(D[0], W(D[1]) - 8); }
                if (ng_r8(A[1] + SXW(D[0])) != 4) port_log("port: mslugx anim_run: piece list without piece at %06x\n", A[1]);
                A[1] = A[1] + 1 + SXW(D[0]);
                ng_push32(0x444E | ng_pc_hi);
                anim_piece_body();
                A[7] += 4;
                A[1] = ng_pop32();
                continue;
            case 0x14:                                /* call a routine with the bytes that follow (A0) */
                ng_push32(A[0]);
                D[0] = ng_r8(A[1]); A[1]++;
                ng_push32(A[1] + SXW(D[0]));
                D[7] = ng_r32(A[1]); A[1] += 4;
                SETW(D[0], W(D[0]) - 4);
                A[0] = A[1];
                A[1] = D[7];
                port_call(A[1] & 0xFFFFFF, 0x44EE);
                A[1] = ng_pop32();
                A[0] = ng_pop32();
                break;
            case 0x18:                                /* set a byte, a word, a long of the object */
                SETB(D[0], ng_r8(A[1])); SETW(D[1], ng_r16(A[1] + 1)); A[1] += 3;
                ng_w8(A[6] + SXW(D[1]), B(D[0]));
                break;
            case 0x1C:
                D[0] = ng_r8(A[1]); SETW(D[1], ng_r16(A[1] + 1)); A[1] += 3;
                ng_w16(A[6] + D[0], W(D[1]));
                break;
            case 0x20:
                D[0] = ng_r8(A[1]); D[1] = ng_r32(A[1] + 1); A[1] += 5;
                ng_w32(A[6] + D[0], D[1]);
                break;
            case 0x24:                                /* count a byte of the object down */
                D[0] = ng_r8(A[1]); A[1]++;
                ng_w8(A[6] + D[0], (uint8_t)(ng_r8(A[6] + D[0]) - 1));
                break;
            case 0x2C:                                /* jump through a table by a byte of the object */
                D[0] = ng_r8(A[1]); SETW(D[2], ng_r16(A[1] + 1)); A[1] += 3;
                SETB(D[0], ng_r8(A[6] + D[0]));
                SETW(D[0], W(D[0]) * 2);
                if (W(D[0]) < W(D[2])) A[1] += (uint32_t)(int32_t)S16(ng_r16(A[1] + SXW(D[0])));
                A[1] += SXW(D[2]);
                break;
            case 0x30:                                /* sound */
                D[0] = ng_r16(A[1] + 1); A[1] += 3;
                A[7] -= 8; ng_w32(A[7], A[0]); ng_w32(A[7] + 4, A[1]);
                port_call(0x120F8, 0x4498);
                A[0] = ng_r32(A[7]); A[1] = ng_r32(A[7] + 4); A[7] += 8;
                break;
            default:
                { static uint8_t seen[256]; if (!seen[B(D[7])]) { seen[B(D[7])] = 1; port_log("port: mslugx anim_run: command %02x left to the original code\n", B(D[7])); } }
                port_tail(0x42A0);
                return;
            }
            ng_w32(A[0], A[1]);
            continue;
        }
        D[7] = 0;
        ng_w8(A[5] - 0x1C20, (uint8_t)(ng_r8(A[5] - 0x1C20) + 1));
        SETB(D[1], ng_r8(A[1]));
        A[1]++;
        if (!B(D[1])) {
            SETB(D[6], ng_r8(A[0] + 4));
            if (B(D[6]) & 0x80) {
                ng_w16(A[0] + 4, 0);
                A[1] = ng_r32(A[0]);
                continue;
            }
            break;
        }
        SETW(D[6], ng_r16(A[0] + 4));
        if (S16(W(D[6])) <= 0) ng_w8(A[0] + 4, (uint8_t)(ng_r8(A[0] + 4) + B(D[1])));
        if (S16(W(D[6])) >= 0) {
            SETW(D[0], ng_r16(A[0] + 6));
            ng_w16(A[0] + 4, (uint16_t)(ng_r16(A[0] + 4) - W(D[0])));
        }
        if (S16(ng_r16(A[0] + 4)) <= 0) {
            if (ng_r8(A[1]) == 0x28) goto ended;
            ng_w32(A[0], A[1]);
        }
        if (S16(W(D[6])) < 0) { A[1] = ng_r32(A[0]); continue; }
        break;
    }
    SETW(D[7], ng_asr16(W(D[7]), 1));
    rts();
    return;
ended:
    ng_w8(A[0] + 4, 0);
    D[7] = 0xFFFFFFFF;
    SETW(D[7], ng_asr16(W(D[7]), 1));
    rts();
}
/* $427A: the same for the object's own animation state at $20(A6) */
static void anim_run_obj(void) { A[0] = A[6] + 0x20; anim_run(); }

/* ---------- sprite drawing: the tile pass ($A086 and $A0C6 tables) ----------
 * A frame's draw list is turned into hardware sprites in two passes. The tile pass (here) runs while the frame
 * is prepared: it writes tiles, attributes, X position and full zoom for sprites that are not shown yet. The Y
 * pass ($A0A6 and $A0E6 tables, called from $11E60 in the vertical blank, still original code) then gives them
 * their Y position and height. Frames alternate between two sprite areas: one is filled upwards (variants at
 * $A106...), the other downwards ($D26E...), each through an allocator (A4: $00 start, $02 end, $04 next
 * sprite upwards, $06 next sprite downwards).
 *
 * A piece (A2: $00 x, $02 y, $06 attribute and flip bits, $08 its shape) is drawn from its shape in the bank
 * ROM: the shape's address has the bank number in bits 20-27, the routine switches the bank and waits until the
 * bank's last byte shows its number. A shape is a header word (flip bits to toggle, number of strips) and per
 * strip x offset, y offset, a word with the number of columns and of tiles per column, then the tile numbers
 * column by column. One column = one hardware sprite of up to 16 tiles; columns are 16 pixels apart and are
 * skipped when they are off screen.
 * Variants: mirrored horizontally (columns run to the left), mirrored vertically (tiles are written bottom up),
 * and scaled ($04 of the piece: width scale, $05: height scale, 255 = full size): the columns get narrower and
 * the sprites the chip's zoom values. */
static inline void vram32(uint32_t v) { ng_w32(A[6], v); }   /* A6 = $3C0000: address word, data word */

/* switch to the bank of the piece's shape and point A3 at it */
static void shape_select(const char *who)
{
    D[2] = ng_r32(A[2] + 8);
    SWAP(D[2]);
    SETW(D[2], (uint16_t)(W(D[2]) >> 4 | W(D[2]) << 12));
    SETB(D[2], B(D[2]) - 1);
    ng_w16(A[5] - 0x7FEC, W(D[2]));
    ng_w16(0x2FFFF0, W(D[2]));
    for (int n = 0; ng_r8(0x2FFFFF) != B(D[2]); n++)
        if (n > 100000) { port_log("port: mslugx %s: bank %02x does not answer\n", who, B(D[2])); break; }
    SETB(D[2], 2);
    SETW(D[2], (uint16_t)(W(D[2]) << 4 | W(D[2]) >> 12));
    SWAP(D[2]);
    A[3] = D[2];
}
/* one column = sprite D6.w + 1: X (D5.w), zoom, and its tiles from A3 with the attributes in D1. Scaled: the
   width from D4 (upper byte) and the height scale of the piece, and the tile slots after the column's tiles
   are cleared, because a scaled sprite can show more rows than it has tiles. */
static void column_write(bool flip_v, bool scaled)
{
    vram32((uint32_t)(uint16_t)(W(D[6]) + 0x8401) << 16 | W(D[5]));      /* SCB4: X */
    if (scaled) vram32((uint32_t)(uint16_t)(W(D[6]) + 0x8001) << 16 | (W(D[4]) & 0xFF00) | ng_r8(A[2] + 5));
    else vram32((uint32_t)(uint16_t)(W(D[6]) + 0x8001) << 16 | 0xFFFF);  /* SCB2: full size */
    D[2] = 0x20000;
    D[0] = (uint16_t)((W(D[6]) + 1) << 6);                               /* SCB1: 64 words per sprite */
    if (flip_v) { SETB(D[0], B(D[0]) + B(D[7])); D[2] = 0u - D[2]; }
    SWAP(D[1]); SETW(D[1], W(D[0]) + 1); SWAP(D[1]);
    SWAP(D[0]);
    int n = B(D[7]) / 2 + 1;
    for (int k = 0; k < n; k++) {
        SETW(D[0], ng_r16(A[3])); A[3] += 2;
        vram32(D[0]); D[0] += D[2];                                      /* tile number */
        vram32(D[1]); D[1] += D[2];                                      /* attributes */
    }
    if (scaled) {
        SETW(D[0], 0);
        D[2] = 0x20000;
        if (flip_v) D[0] = (D[0] & 0xFFFF) | (uint32_t)(uint16_t)((D[0] >> 16) + B(D[7]) + 4) << 16;
        for (int k = n; k < 32; k++) { vram32(D[0]); D[0] += D[2]; }
    }
}

/* a strip's X for a scaled piece: the x offset times (scale + 1) / 256, D4 = the fraction; D3.w = 16 times the
   scale minus one pixel, which every column adds to the fraction to get its width */
static void strip_x_scaled(void)
{
    D[2] = (uint32_t)ng_r8(A[2] + 4) + 1;
    D[5] = (uint32_t)((int32_t)S16(W(D[5])) * (int32_t)S16(W(D[2])));
    D[4] = B(D[5]);
    D[5] &= ~0xFFu;
    D[5] = (uint32_t)(S32(D[5]) >> 1);
    D[3] = (uint32_t)(int32_t)S16(ng_r16(A[2])) << 7;
    D[5] += D[3];
    SETW(D[2], W(D[2]) << 4);
    SETW(D[3], W(D[2]) - 0x100);
}
/* the step from one scaled column to the next: the width of a column in D4 (upper byte + 1 pixels) */
static inline uint32_t scaled_step(void) { return (uint32_t)(uint16_t)((W(D[4]) + 0x100) & 0xFF00) >> 1; }

/* a column is off screen: v = 64 * (X + 8), so the original shows -8 <= X < 312. The wide view (--port-wide)
   shows 64 pixels more on each side, moved right by ngl_wide_shift. */
static inline bool column_off(uint16_t v) { return ngl_wide ? (uint16_t)(v + 0x1000 - 64 * ngl_wide_shift) >= 0x7000 : v >= 0x5000; }

static void tile_pass(bool down, bool flip_h, bool flip_v, bool scaled)
{
    shape_select("tile_pass");
    SETW(D[6], ng_r16(A[4] + (down ? 6 : 4)));
    SETW(D[7], ng_r16(A[3])); A[3] += 2;
    SETB(D[1], B(D[1]) ^ B(D[7]));
    if (W(D[7]) < 0x100) goto end;
    SETW(D[7], W(D[7]) - 0x100);
    SWAP(D[7]);
    for (;;) {                                        /* strips */
        SWAP(D[6]);
        SETW(D[5], ng_r16(A[3])); SETW(D[6], ng_r16(A[3] + 2)); SETW(D[7], ng_r16(A[3] + 4));
        A[3] += 6;
        if (flip_h) SETW(D[5], ~W(D[5]));
        if (scaled) strip_x_scaled();
        else {
            SETW(D[5], W(D[5]) + ng_r16(A[2]));
            D[5] = (uint32_t)(int32_t)S16(W(D[5])) << 7;
            D[4] = 0x800;
        }
        SWAP(D[6]);
        if (W(D[7]) < 0x100) goto end;
        SETW(D[7], W(D[7]) - 0x100);
        SETB(D[7], ((B(D[7]) - 1) & 0x1F) * 2);
        for (bool first = true;; first = false) {     /* columns */
            if (!first && !flip_h) { if (scaled) { D[2] = scaled_step(); D[5] += D[2]; } else D[5] += D[4]; }
            if (down ? S16(W(D[6])) <= S16(ng_r16(A[4] + 4)) : S16(W(D[6])) >= S16(ng_r16(A[4] + 6))) goto end;
            bool draw = true;
            if (scaled) {
                SETW(D[4], (W(D[4]) & 0xFF) + W(D[3]));
                if (S16(W(D[4])) < 0) draw = false;   /* a column without width */
            }
            if (draw) {
                if (flip_h) { if (scaled) { D[2] = scaled_step(); D[5] -= D[2]; } else D[5] -= D[4]; }
                D[2] = (uint32_t)(S32(D[5]) >> 1);
                SETW(D[2], W(D[2]) + 0x200);
                if (column_off(W(D[2]))) draw = false; /* off screen */
            }
            if (draw) {
                if (down) SETW(D[6], W(D[6]) - 1);
                column_write(flip_v, scaled);
                if (!down) SETW(D[6], W(D[6]) + 1);
            } else {                                  /* skip the column's tiles */
                D[2] = 2;
                SETB(D[2], B(D[2]) + B(D[7]));
                A[3] += SX16(W(D[2]));
            }
            if (W(D[7]) < 0x100) { SETW(D[7], W(D[7]) - 0x100); break; }
            SETW(D[7], W(D[7]) - 0x100);
        }
        bool last = D[7] < 0x1000000;
        D[7] -= 0x1000000;                            /* the strip counter is the top byte */
        if (last) break;
    }
end:
    ng_w16(A[4] + (down ? 6 : 4), W(D[6]));
    rts();
}
static void tile_pass_up(void) { tile_pass(false, false, false, false); }
static void tile_pass_up_s(void) { tile_pass(false, false, false, true); }
static void tile_pass_up_h(void) { tile_pass(false, true,  false, false); }
static void tile_pass_up_h_s(void) { tile_pass(false, true,  false, true); }
static void tile_pass_up_v(void) { tile_pass(false, false, true, false); }
static void tile_pass_up_v_s(void) { PORT_PROBED("mslugx scaled tile_pass_up_v"); tile_pass(false, false, true, true); }
static void tile_pass_up_hv(void) { tile_pass(false, true,  true, false); }
static void tile_pass_up_hv_s(void) { PORT_PROBED("mslugx scaled tile_pass_up_hv"); tile_pass(false, true,  true, true); }
static void tile_pass_dn(void) { tile_pass(true,  false, false, false); }
static void tile_pass_dn_s(void) { tile_pass(true,  false, false, true); }
static void tile_pass_dn_h(void) { tile_pass(true,  true,  false, false); }
static void tile_pass_dn_h_s(void) { tile_pass(true,  true,  false, true); }
static void tile_pass_dn_v(void) { tile_pass(true,  false, true, false); }
static void tile_pass_dn_v_s(void) { PORT_PROBED("mslugx scaled tile_pass_dn_v"); tile_pass(true,  false, true, true); }
static void tile_pass_dn_hv(void) { tile_pass(true,  true,  true, false); }
static void tile_pass_dn_hv_s(void) { PORT_PROBED("mslugx scaled tile_pass_dn_hv"); tile_pass(true,  true,  true, true); }
/* ---------- sprite drawing: the Y pass ($A0A6 and $A0E6 tables) ----------
 * Called for every piece of the frame that is about to be shown ($11E60, in the vertical blank). It walks the
 * shape like the tile pass and gives every column's sprite its Y position and height (SCB3: the strip's y
 * offset plus the piece's y, and the number of tiles). Sprites the tile pass has prepared (upwards: below
 * $06 of the allocator, downwards: from $04 on) need nothing else; for the others - the tile pass ran out of
 * its share, the Y pass may use the whole area - it writes the column as well.
 * Mirrored vertically, the strip's y offset counts from its lower edge. */
static void y_pass(bool down, bool flip_h, bool flip_v, bool scaled)
{
    shape_select("y_pass");
    SETW(D[6], ng_r16(A[4] + (down ? 6 : 4)));
    SETW(D[7], ng_r16(A[3])); A[3] += 2;
    SETB(D[1], B(D[1]) ^ B(D[7]));
    if (W(D[7]) < 0x100) goto end;
    SETW(D[7], W(D[7]) - 0x100);
    SWAP(D[7]);
    for (;;) {                                        /* strips */
        SWAP(D[6]);
        SETW(D[5], ng_r16(A[3])); SETW(D[6], ng_r16(A[3] + 2)); SETW(D[7], ng_r16(A[3] + 4));
        A[3] += 6;
        if (flip_h) SETW(D[5], ~W(D[5]));
        if (flip_v) { D[4] = (uint16_t)(B(D[7]) << 4); SETW(D[6], ~W(D[6]) + W(D[4])); }
        if (scaled) {                                 /* y offset and height times (scale + 1) / 256 */
            D[2] = (uint32_t)ng_r8(A[2] + 5) + 1;
            D[3] = (uint32_t)((int32_t)S16(W(D[6])) * (int32_t)S16(W(D[2])));
            D[3] &= ~0xFFu;
            D[3] = (uint32_t)(S32(D[3]) >> 1);
            SETW(D[6], W(D[3]));
            SETW(D[3], ng_r16(A[2] + 2));
            SETW(D[3], W(D[3]) << 7);
            SETW(D[6], W(D[6]) + W(D[3]));
            D[3] = (uint32_t)B(D[7]) * W(D[2]);
            SETW(D[3], W(D[3]) + 0xFF);
            SETW(D[3], W(D[3]) >> 8);
            SETB(D[6], B(D[6]) | B(D[3]));
            strip_x_scaled();
        } else {
            SETW(D[5], W(D[5]) + ng_r16(A[2]));
            D[5] = (uint32_t)(int32_t)S16(W(D[5])) << 7;
            SETW(D[6], W(D[6]) + ng_r16(A[2] + 2));
            SETW(D[6], W(D[6]) << 7);
            SETB(D[6], B(D[6]) | B(D[7]));
            D[4] = 0x800;
        }
        SWAP(D[6]);
        if (W(D[7]) < 0x100) goto end;
        SETW(D[7], W(D[7]) - 0x100);
        SETB(D[7], ((B(D[7]) - 1) & 0x1F) * 2);
        for (bool first = true;; first = false) {     /* columns */
            if (!first && !flip_h) { if (scaled) { D[2] = scaled_step(); D[5] += D[2]; } else D[5] += D[4]; }
            if (down ? S16(W(D[6])) <= S16(ng_r16(A[4])) : S16(W(D[6]) - ng_r16(A[4] + 2)) >= 0) goto end;
            bool shown = true, write = false;
            if (scaled) {
                SETW(D[4], (W(D[4]) & 0xFF) + W(D[3]));
                if (S16(W(D[4])) < 0) shown = false;  /* a column without width */
            }
            if (shown) {
                if (flip_h) { if (scaled) { D[2] = scaled_step(); D[5] -= D[2]; } else D[5] -= D[4]; }
                D[2] = (uint32_t)(S32(D[5]) >> 1);
                SETW(D[2], W(D[2]) + 0x200);
                if (column_off(W(D[2]))) shown = false; /* off screen */
            }
            if (shown) {
                if (down) SETW(D[6], W(D[6]) - 1);
                D[2] = 0x8201;
                D[0] = D[6];
                SETW(D[0], W(D[0]) + 0x8201);
                SWAP(D[0]);
                vram32(D[0]);                         /* SCB3: Y and height */
                if (ngl_port_render && !scaled) {     /* the same column for the host renderer */
                    uint16_t t[32]; int nt = B(D[7]) / 2 + 1;
                    for (int k = 0; k < nt && k < 32; k++) t[k] = ng_r16(A[3] + 2 * (uint32_t)k);
                    pr_column(W(D[6]) + 1, W(D[5]), (uint16_t)(D[6] >> 16), W(D[1]), t, nt, flip_v);
                }
                write = down ? S16(W(D[6]) - ng_r16(A[4] + 4)) < 0 : S16(W(D[6]) - ng_r16(A[4] + 6)) >= 0;
                if (write) column_write(flip_v, scaled);
                if (!down) SETW(D[6], W(D[6]) + 1);
            }
            if (!write) {                             /* skip the column's tiles */
                D[2] = 2;
                SETB(D[2], B(D[2]) + B(D[7]));
                A[3] += SX16(W(D[2]));
            }
            if (W(D[7]) < 0x100) { SETW(D[7], W(D[7]) - 0x100); break; }
            SETW(D[7], W(D[7]) - 0x100);
        }
        bool last = D[7] < 0x1000000;
        D[7] -= 0x1000000;                            /* the strip counter is the top byte */
        if (last) break;
    }
end:
    ng_w16(A[4] + (down ? 6 : 4), W(D[6]));
    rts();
}
static void y_pass_up(void) { y_pass(false, false, false, false); }
static void y_pass_up_s(void) { y_pass(false, false, false, true); }
static void y_pass_up_h(void) { y_pass(false, true,  false, false); }
static void y_pass_up_h_s(void) { y_pass(false, true,  false, true); }
static void y_pass_up_v(void) { y_pass(false, false, true, false); }
static void y_pass_up_v_s(void) { PORT_PROBED("mslugx scaled y_pass_up_v"); y_pass(false, false, true, true); }
static void y_pass_up_hv(void) { y_pass(false, true,  true, false); }
static void y_pass_up_hv_s(void) { PORT_PROBED("mslugx scaled y_pass_up_hv"); y_pass(false, true,  true, true); }
static void y_pass_dn(void) { y_pass(true,  false, false, false); }
static void y_pass_dn_s(void) { y_pass(true,  false, false, true); }
static void y_pass_dn_h(void) { y_pass(true,  true,  false, false); }
static void y_pass_dn_h_s(void) { y_pass(true,  true,  false, true); }
static void y_pass_dn_v(void) { y_pass(true,  false, true, false); }
static void y_pass_dn_v_s(void) { PORT_PROBED("mslugx scaled y_pass_dn_v"); y_pass(true,  false, true, true); }
static void y_pass_dn_hv(void) { y_pass(true,  true,  true, false); }
static void y_pass_dn_hv_s(void) { PORT_PROBED("mslugx scaled y_pass_dn_hv"); y_pass(true,  true,  true, true); }
/* $113EA: sorts the draw list, entries of 4 bytes from A1 up to A2 (at least one), by their bytes 3 and 2:
 * two counting passes with the 256 counters at $3964(A5) and the buffer at $3B64(A5). The second pass writes
 * only the first word of each entry back, so the key bytes of the list stay in their old order. */
static void draw_sort(void)
{
    uint32_t cnt = A[5] + 0x3964, tmp = A[5] + 0x3B64, a1 = A[1], p;
    uint16_t d0, d3 = 0, w = 0;
    unsigned k = 0;
    for (int i = 0; i < 256; i++) ng_w16(cnt + 2 * i, 0);
    p = a1;
    do { k = ng_r8(p + 3); p += 4; ng_w16(cnt + 2 * k, ng_r16(cnt + 2 * k) + 4); } while (p < A[2]);
    d0 = ng_r16(cnt);
    for (int i = 1; i < 256; i++) { d0 += ng_r16(cnt + 2 * i); ng_w16(cnt + 2 * i, d0); }
    p = A[2];
    do {
        p -= 4;
        uint32_t v = ng_r32(p);
        k = v & 0xFF;
        d3 = ng_r16(cnt + 2 * k) - 4; ng_w16(cnt + 2 * k, d3);
        ng_w32(tmp + (uint32_t)(int32_t)S16(d3), v);
    } while (a1 < p);
    A[2] = p + (uint32_t)(int32_t)S16(d0);
    for (int i = 0; i < 256; i++) ng_w16(cnt + 2 * i, 0);
    p = a1 + 2;
    do { k = ng_r8(p); ng_w16(cnt + 2 * k, ng_r16(cnt + 2 * k) + 4); p += 4; } while (p < A[2]);
    d0 = ng_r16(cnt);
    for (int i = 1; i < 256; i++) { d0 += ng_r16(cnt + 2 * i); ng_w16(cnt + 2 * i, d0); }
    p = tmp + (uint32_t)(int32_t)S16(d0);
    do {
        p -= 4;
        k = ng_r8(p + 2); w = ng_r16(p);
        d3 = ng_r16(cnt + 2 * k) - 4; ng_w16(cnt + 2 * k, d3);
        ng_w16(a1 + (uint32_t)(int32_t)S16(d3), w);
        d0 -= 4;
    } while (d0);
    D[0] = 0; D[1] = 2 * k; D[2] = w; D[3] = d3; D[4] = D[5] = D[6] = D[7] = 0;
    A[3] = cnt; A[4] = p;
    rts();
}
/* The four palette loaders: 15 colours (the first word is skipped) from A0 to the buffer at A4, each through
 * the table of words around A3 = $224000 (bank ROM) that turns the game's 5-5-5 colour into the hardware's.
 *   $5978 plain            $59FE with the fade levels $191A/$191C/$191E(A5) added to the three parts, 0..31
 *   $5EA0 blend of the palettes A0 and A1 by D0.w (0 = A0 only, 31 and above = A1 only; the steps come from
 *         the table of signed bytes at $51D8, 64 per factor)          $62AE the same with the fade */
static void pal_store(uint32_t idx) { ng_w16(A[4], ng_r16(A[3] + (uint32_t)(int32_t)S16(idx))); A[4] += 2; }
static void fade_clamp(uint32_t *r, uint32_t level_at)
{
    uint8_t b = (uint8_t)(B(*r) + ng_r8(level_at));
    if (b & 0x80) b = 0;
    SETB(D[4], b >= 0x1F ? 0xFF : 0);
    if (b >= 0x1F) b = 0x1F;
    SETB(*r, b);
}
static void pal_plain_body(void)
{
    D[7] = A[4];
    A[4] += 2; A[0] += 2;
    for (int i = 0; i < 15; i++) {
        SETW(D[0], ng_r16(A[0]) * 2); A[0] += 2;
        pal_store(W(D[0]));
    }
    A[4] = D[7];
}
static void pal_faded_body(void)
{
    D[7] = 0x1F; D[6] = A[4];
    A[4] += 2; A[0] += 2;
    for (int i = 0; i < 15; i++) {
        uint16_t c = ng_r16(A[0]); A[0] += 2;
        SETW(D[2], c & 0x1F); SETW(D[1], (c >> 5) & 0x1F); SETW(D[0], (c >> 10) & 0x1F);
        fade_clamp(&D[0], A[5] + 0x191A);
        fade_clamp(&D[1], A[5] + 0x191C);
        fade_clamp(&D[2], A[5] + 0x191E);
        SETW(D[0], (W(D[0]) << 10 | B(D[1]) << 5 | B(D[2])) * 2);
        pal_store(W(D[0]));
    }
    A[4] = D[6];
}
static void pal_blend_body(bool fade)
{
    if (W(D[0])) {
        uint32_t t = A[0]; A[0] = A[1]; A[1] = t;
        D[7] = 0x1F;
    }
    if (!W(D[0]) || W(D[0]) >= 0x1F) { if (fade) pal_faded_body(); else pal_plain_body(); return; }
    D[6] = A[4]; D[5] = A[2];
    SETW(D[0], W(D[0]) << 6);
    A[2] = 0x51D8 + SXW(D[0]);
    A[4] += 2; A[0] += 2; A[1] += 2;
    for (int i = 0; i < 15; i++) {
        SETW(D[0], ng_r16(A[1])); A[1] += 2;
        SETW(D[1], ng_r16(A[0])); A[0] += 2;
        SETW(D[4], W(D[0]) & 0x1F);
        SETW(D[3], (W(D[1]) & 0x1F) - W(D[4]));
        SETB(D[3], ng_r8(A[2] + SXW(D[3])));
        SETW(D[3], W(D[3]) + W(D[4]));
        SETW(D[0], W(D[0]) >> 5); SETW(D[1], W(D[1]) >> 5);
        SETW(D[4], W(D[0]) & 0x1F);
        SETW(D[2], (W(D[1]) & 0x1F) - W(D[4]));
        SETB(D[2], ng_r8(A[2] + SXW(D[2])));
        SETW(D[2], W(D[2]) + W(D[4]));
        SETW(D[0], W(D[0]) >> 5); SETW(D[1], W(D[1]) >> 5);
        SETW(D[1], W(D[1]) - W(D[0]));
        SETB(D[1], ng_r8(A[2] + SXW(D[1])));
        SETW(D[1], W(D[1]) + W(D[0]));
        if (fade) {
            fade_clamp(&D[1], A[5] + 0x191A);
            fade_clamp(&D[2], A[5] + 0x191C);
            fade_clamp(&D[3], A[5] + 0x191E);
        }
        SETW(D[1], W(D[1]) << 5); SETB(D[1], B(D[1]) | B(D[2]));
        SETW(D[1], W(D[1]) << 5); SETB(D[1], B(D[1]) | B(D[3]));
        SETW(D[1], W(D[1]) * 2);
        pal_store(W(D[1]));
    }
    A[2] = D[5]; A[4] = D[6];
}
static void pal_plain(void) { pal_plain_body(); rts(); }
static void pal_faded(void) { pal_faded_body(); rts(); }
static void pal_blend(void) { pal_blend_body(false); rts(); }
static void pal_blend_faded(void) { pal_blend_body(true); rts(); }
/* $698C: palette manager, once per tick. 256 palette slots of 16 bytes at -$1716(A5) ($0A/$0C palette
 * numbers, $0E blend factor, $0F flags: bit 7 = load, bit 1 = not faded), their colours in 32 bytes each from
 * -$706(A5), first word $8000 = to be copied to the palette RAM. A running fade ($192C(A5) steps left, its
 * levels in $191A/$191C/$191E) moves one step and marks every faded slot for loading. Then every marked slot
 * is loaded from the bank ROM ($200000 + number * 32): plain ($5978), faded ($59FE), or as a blend of two
 * palettes ($5EA0, faded $62AE); those four are still the original code. */
static void pal_manage(void)
{
    uint32_t v = A[5];
    SETB(D[7], ng_r8(v + 0x192C));
    if (B(D[7])) {                                    /* fade step */
        SETB(D[0], ng_r8(v + 0x191A)); SETB(D[1], ng_r8(v + 0x191C)); SETB(D[2], ng_r8(v + 0x191E));
        SETB(D[7], B(D[7]) - 1);
        ng_w8(v + 0x192C, B(D[7]));
        if (!B(D[7])) {
            ng_w16(v + 0x191A, ng_r16(v + 0x1920));
            ng_w16(v + 0x191C, ng_r16(v + 0x1922));
            ng_w16(v + 0x191E, ng_r16(v + 0x1924));
        } else {
            SETW(D[7], ng_r16(v + 0x1926)); ng_w16(v + 0x191A, ng_r16(v + 0x191A) + W(D[7]));
            SETW(D[7], ng_r16(v + 0x1928)); ng_w16(v + 0x191C, ng_r16(v + 0x191C) + W(D[7]));
            SETW(D[7], ng_r16(v + 0x192A)); ng_w16(v + 0x191E, ng_r16(v + 0x191E) + W(D[7]));
        }
        SETB(D[0], B(D[0]) - ng_r8(v + 0x191A));
        SETB(D[1], B(D[1]) - ng_r8(v + 0x191C));
        SETB(D[2], B(D[2]) - ng_r8(v + 0x191E));
        SETB(D[0], B(D[0]) | B(D[1]) | B(D[2]));
        if (B(D[0])) {                                /* a level changed: load all faded slots again */
            A[2] = v - 0x1716;
            for (int i = 0; i < 256; i++, A[2] += 0x10) {
                ng_w8(0x300001, B(D[0]));
                uint8_t f = ng_r8(A[2] + 0xF);
                if (!(f & 2)) ng_w8(A[2] + 0xF, f | 0x80);
            }
        }
    }
    if (ng_r8(v + 0x1945) & 0x80) { rts(); return; }  /* the vertical blank has not copied the last ones yet */
    ng_w8(v + 0x192D, ng_r8(0));
    ng_push32(A[6]);
    A[2] = v - 0x1716; A[3] = 0x224000; A[4] = v - 0x706; A[6] = 0x200000;
    SETB(D[0], ng_r8(v + 0x191A) | ng_r8(v + 0x191C) | ng_r8(v + 0x191E));
    bool fade = B(D[0]) != 0;
    do {
        uint8_t f = ng_r8(A[2] + 0xF);
        ng_w8(A[2] + 0xF, f & 0x7F);
        if (f & 0x80) {
            D[7] = ng_r16(A[2] + 0xA); D[6] = ng_r16(A[2] + 0xC);
            bool plain = !fade || (ng_r8(A[2] + 0xF) & 2);
            if (D[6] == D[7]) {
                D[7] <<= 5; A[0] = A[6] + D[7];
                if (!fade) port_call(0x5978, 0x844C);
                else if (plain) port_call(0x5978, 0x84BA);
                else port_call(0x59FE, 0x84C2);
            } else {
                D[6] <<= 5; D[7] <<= 5;
                A[0] = A[6] + D[7]; A[1] = A[6] + D[6];
                D[0] = ng_r8(A[2] + 0xE);
                if (!fade) port_call(0x5EA0, 0x8466);
                else if (plain) port_call(0x5EA0, 0x84E6);
                else port_call(0x62AE, 0x84EE);
            }
            ng_w16(A[4], 0x8000);
            ng_w8(v + 0x192D, 0xFF);
        }
        A[4] += 0x20; A[2] += 0x10;
    } while (A[4] != 0x1098FA);
    ng_w8(v + 0x1945, ng_r8(v + 0x192D));
    A[6] = ng_pop32();
    rts();
}
/* ---- background ----
 * A layer (A0) is a plane of 32 sprites, 32 tiles tall, that wraps around: $2C first sprite - 1 (negative: no
 * sprites), $36/$38 the map column/row of the plane's window, $42 a word per column (upper byte: row shift),
 * $82 flags, $83 row offset, $84/$86 position on the screen, $88 a long per cell (64 x 32 words, two cells
 * of a column side by side $40 apart). A map (A1): two pointers (0 = none, -1 = empty) to the tiles and to the
 * cell data, with the bank in bits 20-23, then width and height in cells; 4 bytes per cell, in columns. */
static void map_bank(void)                            /* D7 = pointer: selects its bank, D7 = address in the window */
{
    SWAP(D[7]);
    SETW(D[7], (uint16_t)(W(D[7]) >> 4 | W(D[7]) << 12));
    SETB(D[7], B(D[7]) - 1);
    ng_w16(A[5] - 0x7FEC, W(D[7]));
    ng_w16(0x2FFFF0, W(D[7]));
    for (int n = 0; ng_r8(0x2FFFFF) != B(D[7]); n++)
        if (n > 100000) { port_log("port: mslugx bg_load: bank %02x does not answer\n", B(D[7])); break; }
    SETB(D[7], 2);
    SETW(D[7], (uint16_t)(W(D[7]) << 4 | W(D[7]) >> 12));
    SWAP(D[7]);
}
static void map_bank_home(void)
{
    ng_w16(A[5] - 0x7FEC, 1);
    ng_w16(0x2FFFF0, 1);
    for (int n = 0; ng_r8(0x2FFFFF) != 1; n++)
        if (n > 100000) { port_log("port: mslugx bg_load: bank 1 does not answer\n"); break; }
}
/* $C714E: loads a rectangle of the map A1 into the layer A0: the tiles into the sprites, the cell data into
 * the table at $88.
 *   in  D0.w/D1.w = column/row in the map (12 bits, signed), D2.w/D3.w = columns/rows,
 *       D4.w/D5.w = column/row of the plane (D5 counts against the sprite's rows)
 *   out carry set if something was loaded; clear if the rectangle lies outside the map */
static void bg_load(void)
{
    uint32_t a0 = A[0], a1 = A[1];
    int r;
    SETW(D[0], S16(W(D[0]) << 4) >> 4);
    SETW(D[1], S16(W(D[1]) << 4) >> 4);
    uint16_t mw = ng_r16(a1 + 8), mh = ng_r16(a1 + 10);
    if (!((uint16_t)(W(D[0]) - mw) & 0x8000)) goto outside;
    if (!((uint16_t)(W(D[1]) - mh) & 0x8000)) goto outside;
    if (S16(W(D[0])) < 0) {                           /* starts left of the map */
        r = S16(W(D[2])) + S16(W(D[0])); SETW(D[2], r); if (r <= 0) goto outside;
        SETW(D[4], W(D[4]) - W(D[0])); D[0] = 0;
    }
    if (S16(W(D[1])) < 0) {
        r = S16(W(D[3])) + S16(W(D[1])); SETW(D[3], r); if (r <= 0) goto outside;
        SETW(D[5], W(D[5]) + W(D[1])); D[1] = 0;
    }
    SETW(D[7], W(D[0]) + W(D[2]) - mw);
    if (!(W(D[7]) & 0x8000)) { r = S16(W(D[2])) - S16(W(D[7])); SETW(D[2], r); if (r <= 0) goto outside; }
    SETW(D[7], W(D[1]) + W(D[3]) - mh);
    if (!(W(D[7]) & 0x8000)) { r = S16(W(D[3])) - S16(W(D[7])); SETW(D[3], r); if (r <= 0) goto outside; }
    SETW(D[4], W(D[4]) & 0x1F);
    SETW(D[5], ~W(D[5]) & 0x1F);
    A[7] -= 12;                                       /* the original keeps D0-D5 on the stack for the second half */
    for (int i = 0; i < 6; i++) ng_w16(A[7] + 2 * i, W(D[i]));
    SETW(D[6], mh);
    D[7] = ng_r32(a1);
    if (D[7] == 0xFFFFFFFFu) {                        /* empty map: tile 0 in every cell */
        SETW(D[0], (ng_r16(a0 + 0x2C) + 1) * 2);
        SETW(D[4], W(D[4]) * 2); SETW(D[5], W(D[5]) * 2);
        A[3] = a0 + 0x42;
        do {
            ng_w8(0x300001, B(D[0]));
            SETB(D[1], (int8_t)ng_r8(A[3] + W(D[4])) >> 2);
            SETB(D[1], B(D[1]) + B(D[5]));
            SETW(D[1], W(D[1]) & 0x3E);
            SETW(D[7], ((W(D[0]) + W(D[4])) << 5) + W(D[1]));
            SETW(D[6], W(D[3]));
            do {
                SWAP(D[7]); SETW(D[7], 0); ng_w32(0x3C0000, D[7]);
                D[7] += 0x10000; ng_w32(0x3C0000, D[7]);
                SWAP(D[7]); SETW(D[7], W(D[7]) - 1 - W(D[1]));
                SETB(D[1], (B(D[1]) + 2) & 0x3E);
                SETB(D[7], B(D[7]) + B(D[1]));
                SETW(D[6], W(D[6]) - 1);
            } while (W(D[6]));
            SETW(D[4], (W(D[4]) + 2) & 0x3E);
            SETW(D[2], W(D[2]) - 1);
        } while (W(D[2]));
    } else if (D[7]) {
        map_bank();
        A[2] = D[7];
        SETW(D[7], ng_r16(a0 + 0x2C));
        if (!(W(D[7]) & 0x8000)) {
            D[0] = (uint32_t)W(D[6]) * W(D[0]);
            D[1] &= 0xFFFF; D[0] += D[1]; D[0] <<= 2;
            A[2] += D[0];
            SETW(D[6], W(D[6]) << 2);
            SETW(D[0], (ng_r16(a0 + 0x2C) + 1) * 2);
            SETW(D[4], W(D[4]) * 2); SETW(D[5], W(D[5]) * 2);
            A[3] = a0 + 0x42;
            do {                                      /* columns: one sprite each */
                SETB(D[1], (int8_t)ng_r8(A[3] + W(D[4])) >> 3);
                SETB(D[1], B(D[1]) + ng_r8(a0 + 0x83));
                SETB(D[1], B(D[1]) * 2);
                SETB(D[1], B(D[1]) + B(D[5]));
                SETW(D[1], W(D[1]) & 0x3E);
                SETW(D[7], ((W(D[0]) + W(D[4])) << 5) + W(D[1]));   /* SCB1: 64 words per sprite */
                A[4] = A[2];
                SWAP(D[6]); SETW(D[6], W(D[3]));
                do {                                  /* rows: tile and attribute word, wrapping in the sprite */
                    SWAP(D[7]); SETW(D[7], ng_r16(A[4])); A[4] += 2; ng_w32(0x3C0000, D[7]);
                    D[7] += 0x10000; SETW(D[7], ng_r16(A[4])); A[4] += 2; ng_w32(0x3C0000, D[7]);
                    SWAP(D[7]); SETW(D[7], W(D[7]) - 1 - W(D[1]));
                    SETB(D[1], (B(D[1]) + 2) & 0x3E);
                    SETB(D[7], B(D[7]) + B(D[1]));
                    SETW(D[6], W(D[6]) - 1);
                } while (W(D[6]));
                SWAP(D[6]); A[2] += (uint32_t)(int32_t)S16(W(D[6]));
                SETW(D[4], (W(D[4]) + 2) & 0x3E);
                SETW(D[2], W(D[2]) - 1);
            } while (W(D[2]));
        }
    }
    for (int i = 0; i < 6; i++) D[i] = (uint32_t)(int32_t)S16(ng_r16(A[7] + 2 * i));
    A[7] += 12;
    map_bank_home();
    D[7] = ng_r32(a1 + 4);
    if (D[7] == 0xFFFFFFFFu) {                        /* no cell data: clears the cells */
        PORT_PROBED("mslugx bg_load: empty cell map");
        SETW(D[4], W(D[4]) << 7); SETW(D[5], W(D[5]) * 2);
        D[0] = 0;
        do {
            ng_w8(0x300001, 0);
            SETW(D[4], W(D[4]) & 0xF80);
            A[3] = a0 + 0x88 + W(D[4]);
            SETW(D[7], W(D[5])); SETW(D[6], W(D[3]));
            do {
                SETW(D[7], W(D[7]) & 0x3E);
                ng_w16(A[3] + W(D[7]), 0); ng_w16(A[3] + 0x40 + W(D[7]), 0);
                SETW(D[7], W(D[7]) + 2);
                SETW(D[6], W(D[6]) - 1);
            } while (W(D[6]));
            SETW(D[4], W(D[4]) + 0x80);
            SETW(D[2], W(D[2]) - 1);
        } while (W(D[2]));
    } else if (D[7]) {
        SETW(D[6], ng_r16(a1 + 10));
        map_bank();
        D[0] = (uint32_t)W(D[6]) * W(D[0]);
        D[1] &= 0xFFFF; D[0] += D[1]; D[0] <<= 2;
        D[7] += D[0];
        A[2] = D[7];
        SETW(D[4], W(D[4]) << 7); SETW(D[5], W(D[5]) * 2);
        do {
            SETW(D[4], W(D[4]) & 0xF80);
            A[3] = a0 + 0x88 + W(D[4]);
            SETW(D[0], W(D[5])); SETW(D[1], W(D[3]));
            do {
                SETW(D[0], W(D[0]) & 0x3E);
                uint32_t c = A[3] + W(D[0]);
                ng_w8(c, ng_r8(A[2])); ng_w8(c + 0x40, ng_r8(A[2] + 1));
                ng_w8(c + 1, ng_r8(A[2] + 2)); ng_w8(c + 0x41, ng_r8(A[2] + 3));
                A[2] += 4;
                SETW(D[0], W(D[0]) + 2);
                SETW(D[1], W(D[1]) - 1);
            } while (W(D[1]));
            SETW(D[7], (W(D[6]) - W(D[3])) * 4);
            A[2] += (uint32_t)(int32_t)S16(W(D[7]));
            SETW(D[4], W(D[4]) + 0x80);
            SETW(D[2], W(D[2]) - 1);
        } while (W(D[2]));
    }
    map_bank_home();
    CPU.n = 0; CPU.z = 1; CPU.v = 0; CPU.c = 1;
    rts();
    return;
outside:
    CPU.c = 0;
    rts();
}
/* $C70FC: the same for a rectangle that is first cut to the plane's window, 32 x 32 cells from $36/$38(A0);
 * returns without loading if nothing is left. */
static void bg_load_window(void)
{
    int r;
    SETW(D[6], ng_r16(A[0] + 0x36) - W(D[4]));
    if (!(W(D[6]) & 0x8000)) {
        SETW(D[4], W(D[4]) + W(D[6])); SETW(D[0], W(D[0]) + W(D[6]));
        r = S16(W(D[2])) - S16(W(D[6])); SETW(D[2], r); if (r <= 0) { rts(); return; }
        D[6] = 0;
    }
    SETW(D[6], W(D[6]) + W(D[2]) - 0x20);
    if (!(W(D[6]) & 0x8000)) {
        PORT_PROBED("mslugx bg_load_window: cut on the right");
        r = S16(W(D[2])) - S16(W(D[6])); SETW(D[2], r); if (r <= 0) { rts(); return; }
    }
    SETW(D[6], ng_r16(A[0] + 0x38) - W(D[5]));
    if (!(W(D[6]) & 0x8000)) {
        PORT_PROBED("mslugx bg_load_window: cut at the first row");
        SETW(D[5], W(D[5]) + W(D[6])); SETW(D[1], W(D[1]) - W(D[6]));
        r = S16(W(D[3])) - S16(W(D[6])); SETW(D[3], r); if (r <= 0) { rts(); return; }
        D[6] = 0;
    }
    SETW(D[6], W(D[6]) + W(D[3]) - 0x20);
    if (!(W(D[6]) & 0x8000)) {
        PORT_PROBED("mslugx bg_load_window: cut at the last row");
        r = S16(W(D[3])) - S16(W(D[6])); SETW(D[3], r); if (r <= 0) { rts(); return; }
    }
    bg_load();
}
/* $C75EE: writes the position of the layer A0 to its 32 sprites when it has changed (bit 7 of $82, layer
 * shown: bit 0): X from $84, 16 pixels apart, and Y from $86, plus the column's word at $42 for the columns
 * left of X = 312. */
static void bg_place(void)
{
    /* experiment NGL_BG_WIDE=1: all 32 columns get their height, so the plane shows over its whole width (the
       picture then differs from the original's video RAM; not for --port-check) */
    static int bg_wide = -1;
    if (bg_wide < 0) {
        bg_wide = getenv("NGL_BG_WIDE") != NULL || ngl_wide;
        /* the HUD in the wide view: rows 3-5 (score, arms and bombs | time | second player) and 28-29 (prisoners,
           credits) of the text layer; the time is in columns 18-21 */
        video_wide_hud_rows = 7u << 3 | 3u << 28; video_wide_hud_l = 18; video_wide_hud_r = 22;
        /* the HUD is there while the time is: its digits are the tiles $800-$81F and $900-$91F, palette 5 */
        video_wide_hud_key_row = 3; video_wide_hud_key_mask = 0xFEE0; video_wide_hud_key = 0x5800;
    }
    uint32_t a0 = A[0];
    if (!(ng_r8(a0 + 0x82) & 1)) { rts(); return; }
    /* wide view: the first layer (full parallax, map at the world's origin) tells where the world begins - its
       pixel 0 is at screen X = $84. Left of it there is nothing to show, so while it lies inside the left
       margin the view stays at the world's edge and the original picture moves left in it instead. */
    if (ngl_wide && a0 == 0x10C72E && ng_r16(a0 + 0x26) == 0x100 && ng_r16(a0 + 0x32) == 0) {
        int s = (int16_t)ng_r16(a0 + 0x84) + WIDE_X0;
        ngl_wide_shift = s < 0 ? 0 : s > WIDE_X0 ? WIDE_X0 : s;
    }
    uint8_t f = ng_r8(a0 + 0x82);
    ng_w8(a0 + 0x82, f & 0x7F);
    if (!(f & 0x80)) { rts(); return; }
    SETW(D[7], ng_r16(a0 + 0x2C));
    if (W(D[7]) & 0x8000) { rts(); return; }
    SETW(D[6], W(D[7]) + 0x8401);                     /* SCB4 */
    SETW(D[7], W(D[7]) + 0x8201);                     /* SCB3 */
    SWAP(D[7]); SWAP(D[6]);
    SETW(D[6], ng_r16(a0 + 0x84) << 7);
    SETW(D[0], ng_r16(a0 + 0x86) << 7);
    A[1] = a0 + 0x42;
    D[5] = 0x10000; SETW(D[4], 0x800); SETW(D[3], 0xA000);
    A[4] = 0x3C0000;
    for (int i = 0; i < 32; i++) {
        SETW(D[7], W(D[0]));
        SETW(D[1], ng_r16(A[1])); A[1] += 2;
        if ((uint16_t)(W(D[6]) + 0x400) < 0xA000 || bg_wide) SETW(D[7], W(D[7]) + W(D[1]));
        ng_w32(0x3C0000, D[6]);
        D[6] += 0x10000; SETW(D[6], W(D[6]) + 0x800);
        ng_w32(0x3C0000, D[7]);
        D[7] += 0x10000;
    }
    rts();
}
/* ---- hit boxes ----
 * Two tables (A4: -$1C1C(A5) and -$1A6A(A5), chosen by the sign of -$1C1E(A5)) hold up to 64 objects each:
 * $000 a long per object, $100 their count, $102 and $162 a bit per object for every 32-pixel column and row
 * its boxes touch (8 bytes = 64 objects per column/row), $1A2/$1AA the objects of the two box kinds. */
static void bit_set(uint32_t a, unsigned bit)       /* bset: Z = the bit was clear */
{
    uint8_t v = ng_r8(a), m = (uint8_t)(1u << (bit & 7));
    CPU.z = !(v & m);
    ng_w8(a, v | m);
}
/* a box D0/D1 (x, y) D2/D3 (width, height) cut to the area the tables cover; then D0/D1 = first column/row
   times 8, D2/D3 = further columns/rows. false = outside. */
static bool hit_clip(void)
{
    int r;
    r = S16(W(D[0])) + 0x20; SETW(D[0], r);
    if (r < 0) { r = S16(W(D[2])) + S16(W(D[0])); SETW(D[2], r); if (r < 0) return false; SETW(D[0], 0); }
    SETW(D[4], 0x17F);
    if (S16(W(D[0])) > 0x17F) return false;
    SETW(D[2], W(D[2]) + W(D[0]));
    if (S16(W(D[2])) > 0x17F) SETW(D[2], 0x17F);
    SETW(D[2], W(D[2]) - W(D[0]));
    if (!W(D[2])) return false;
    r = S16(W(D[1])) - 0x108; SETW(D[1], r);
    if (r < 0) { r = S16(W(D[3])) + S16(W(D[1])); SETW(D[3], r); if (r < 0) return false; SETW(D[1], 0); }
    SETW(D[4], 0xEF);
    if (S16(W(D[1])) > 0xEF) return false;
    SETW(D[3], W(D[3]) + W(D[1]));
    if (S16(W(D[3])) > 0xEF) SETW(D[3], 0xEF);
    SETW(D[3], W(D[3]) - W(D[1]));
    if (!W(D[3])) return false;
    SETW(D[2], W(D[2]) + W(D[0])); SETW(D[3], W(D[3]) + W(D[1]));
    SETW(D[0], W(D[0]) >> 5); SETW(D[1], W(D[1]) >> 5); SETW(D[2], W(D[2]) >> 5); SETW(D[3], W(D[3]) >> 5);
    SETW(D[2], W(D[2]) - W(D[0])); SETW(D[3], W(D[3]) - W(D[1]));
    SETW(D[0], W(D[0]) << 3); SETW(D[1], W(D[1]) << 3);
    return true;
}
/* the box's position on the screen: mirrored by the object's flags $15(A6), plus its position $3C/$40(A6) */
static void hit_place(void)
{
    if (ng_r8(A[6] + 0x15) & 1) SETW(D[0], -(W(D[0]) + W(D[2])));
    SETW(D[0], W(D[0]) + ng_r16(A[6] + 0x3C));
    if (ng_r8(A[6] + 0x15) & 2) SETW(D[1], -(W(D[1]) + W(D[3])));
    SETW(D[1], W(D[1]) + ng_r16(A[6] + 0x40));
}
/* $4C24: enters the object A6 with the boxes of its list $50(A6) (byte 1: kinds; then x, y, w, h words up to
 * $8000) into its table, and its number into $58/$59(A6) (-1 = none).
 *   out D2/D3 = twice the bytes $5C/$5D(A6) and carry set if $5A(A6) is set (the object was hit) */
static void hit_enter(void)
{
    A[3] = ng_r32(A[6] + 0x50);
    if (!A[3]) goto tail;
    port_call(0x4BAC, 0x4C34);
    if (CPU.c) goto tail;
    A[4] = A[5] - 0x1C1C;
    if (ng_r8(A[5] - 0x1C1E) & 0x80) A[4] = A[5] - 0x1A6A;
    SETW(D[7], ng_r16(A[4] + 0x100));
    if (W(D[7]) >= 0x40) goto tail;
    SETW(D[6], W(D[7]) * 4);
    A[2] = A[4] + SXW(D[6]);
    SETW(D[6], (W(D[7]) >> 3) & 7);
    SETW(D[7], ~W(D[7]) & 7);
    D[5] = ng_r8(A[3] + 1);
    A[3] += 2;
    for (;;) {
        SETW(D[0], ng_r16(A[3])); A[3] += 2;
        if (W(D[0]) == 0x8000) break;
        SETW(D[1], ng_r16(A[3])); SETW(D[2], ng_r16(A[3] + 2)); SETW(D[3], ng_r16(A[3] + 4)); A[3] += 6;
        hit_place();
        if (!hit_clip()) continue;
        SETW(D[0], W(D[0]) + W(D[6])); SETW(D[1], W(D[1]) + W(D[6]));
        A[1] = A[4] + 0x102 + SXW(D[0]);
        do { bit_set(A[1], D[7]); A[1] += 8; SETW(D[2], W(D[2]) - 1); } while (W(D[2]) != 0xFFFF);
        A[1] = A[4] + 0x162 + SXW(D[1]);
        do { bit_set(A[1], D[7]); A[1] += 8; SETW(D[3], W(D[3]) - 1); } while (W(D[3]) != 0xFFFF);
        SETW(D[5], W(D[5]) | 0x8000);
        if (ng_r8(0x10F000) & 0x40) {                 /* debug display of the box */
            PORT_PROBED("mslugx hit_enter: box display");
            uint32_t keep[13];
            for (int i = 0; i < 8; i++) keep[i] = D[i];
            for (int i = 0; i < 5; i++) keep[8 + i] = A[i];
            A[7] -= 52;
            for (int i = 0; i < 13; i++) ng_w32(A[7] + 4 * i, keep[i]);
            A[0] = A[3] - 8;
            port_call(0x4DD4, 0x4D56);
            for (int i = 0; i < 8; i++) D[i] = ng_r32(A[7] + 4 * i);
            for (int i = 0; i < 5; i++) A[i] = ng_r32(A[7] + 32 + 4 * i);
            A[7] += 52;
        }
    }
    A[3] = A[6] + 0x58;
    if (ng_r8(A[5] - 0x1C1E) & 0x80) A[3] += 1;
    D[0] = 0xFFFFFFFFu;
    if (W(D[5]) & 0x8000) {
        if (D[5] & 1) { A[1] = A[4] + 0x1A2; bit_set(A[1] + SXW(D[6]), D[7]); }
        if (D[5] & 2) { A[1] = A[4] + 0x1AA; bit_set(A[1] + SXW(D[6]), D[7]); }
        ng_w32(A[2], A[6]);
        SETW(D[0], ng_r16(A[4] + 0x100));
        ng_w16(A[4] + 0x100, W(D[0]) + 1);
    }
    ng_w8(A[3], B(D[0]));
tail:
    D[2] = 0; D[3] = 0;
    SETB(D[0], ng_r8(A[6] + 0x5A));
    if (B(D[0])) {
        SETW(D[2], (int8_t)ng_r8(A[6] + 0x5C) * 2);
        SETW(D[3], (int8_t)ng_r8(A[6] + 0x5D));
        SETW(D[3], ng_add16(W(D[3]), W(D[3])));
        CPU.c = 1;
    } else { CPU.n = 0; CPU.z = 1; CPU.v = 0; CPU.c = 0; }
    rts();
}
/* one word of object bits (D7.w or D6.w, object number from D2 upwards): $4762 for every object in it */
static void hit_each(uint32_t *bits, uint32_t ret)
{
    while (W(*bits)) {
        if (W(*bits) & 0x8000) port_call(0x4762, ret);
        SETW(D[2], W(D[2]) + 1);
        SETW(*bits, W(*bits) * 2);
    }
}
/* $49E8: looks in the other table for objects that share a column and a row with the box at A0 (x, y, w, h
 * words, mirrored and placed like the object A6), and has $4762 test every one of them against the kinds
 * listed from $0A(A0) (longs up to a negative one).
 *   out D0.w = -$18AC(A5), A0 = -$182A(A5), A1 = -$1824(A5): what $4762 found (0 = nothing) */
static void hit_query(void)
{
    if (ng_r8(0x10F000) & 0x20) {
        PORT_PROBED("mslugx hit_query: box display");
        ng_push32(A[0]); port_call(0x4DCA, 0x49FA); A[0] = ng_pop32();
    }
    A[4] = A[5] - 0x1C1C;
    if (!(ng_r8(A[5] - 0x1C1E) & 0x80)) A[4] = A[5] - 0x1A6A;
    D[7] = 0;
    ng_w16(A[5] - 0x18AC, 0); ng_w32(A[5] - 0x182A, 0); ng_w16(A[5] - 0x1826, 0); ng_w32(A[5] - 0x1824, 0);
    ng_w16(A[5] - 0x1820, 0xFFFF);
    for (int i = 0; i < 4; i++) D[i] = (uint32_t)(int32_t)S16(ng_r16(A[0] + 2 * i));
    hit_place();
    SETW(D[6], W(D[1])); SWAP(D[6]); SETW(D[6], W(D[0]));
    SETW(D[5], W(D[3])); SWAP(D[5]); SETW(D[5], W(D[2]));
    if (!hit_clip()) {
        D[0] = 0; A[0] = 0; A[1] = 0;
        CPU.n = 0; CPU.z = 1; CPU.v = 0; CPU.c = 0;
        rts();
        return;
    }
    D[4] = D[6];
    A[2] = A[4] + 0x102; A[1] = A[2] + SXW(D[0]);
    D[7] = 0; D[6] = 0;
    do { D[7] |= ng_r32(A[1]); D[6] |= ng_r32(A[1] + 4); A[1] += 8; SETW(D[2], W(D[2]) - 1); } while (W(D[2]) != 0xFFFF);
    ng_w32(A[5] - 0x18B8, D[6]); ng_w32(A[5] - 0x18B4, D[7]);
    D[7] |= D[6];
    if (!D[7]) goto done;
    A[2] = A[4] + 0x162; A[1] = A[2] + SXW(D[1]);
    D[7] = 0;                                         /* D6 keeps the columns' bits, as in the original */
    do { D[7] |= ng_r32(A[1]); D[6] |= ng_r32(A[1] + 4); A[1] += 8; SETW(D[3], W(D[3]) - 1); } while (W(D[3]) != 0xFFFF);
    ng_w32(A[5] - 0x18B8, ng_r32(A[5] - 0x18B8) & D[6]);
    ng_w32(A[5] - 0x18B4, ng_r32(A[5] - 0x18B4) & D[7]);
    D[7] |= D[6];
    if (!D[7]) goto done;
    A[3] = A[0] + 0xA;
    for (;;) {
        D[3] = ng_r32(A[3]); A[3] += 4;
        if (D[3] & 0x80000000u) break;
        D[6] = ng_r32(A[5] - 0x18B8); D[7] = ng_r32(A[5] - 0x18B4);
        A[2] = A[4] + ((D[3] >> 16) ? 0x1AA : 0x1A2);
        D[7] &= ng_r32(A[2]); D[6] &= ng_r32(A[2] + 4); A[2] += 8;
        if (D[7]) {
            D[2] = 0x10;
            hit_each(&D[7], 0x4B44);
            SWAP(D[7]);
            D[2] = 0;
            hit_each(&D[7], 0x4B5C);
        }
        if (!D[6]) continue;
        D[2] = 0x30;
        hit_each(&D[6], 0x4B76);
        SWAP(D[6]);
        D[2] = 0x20;
        hit_each(&D[6], 0x4B8C);
    }
done:
    SETW(D[0], ng_logic16(ng_r16(A[5] - 0x18AC)));
    A[0] = ng_r32(A[5] - 0x182A); A[1] = ng_r32(A[5] - 0x1824);
    rts();
}
/* every piece of the draw list A0 through a jump table of the passes: upwards from the list's start, or
   downwards from its end */
static void pass_walk(bool down, uint32_t table, uint32_t ret)
{
    A[1] = down ? ng_r32(A[0] + 0x400) : A[0];
    while (down ? A[0] < A[1] : A[1] < ng_r32(A[0] + 0x400)) {
        if (down) A[1] -= 4;
        SETW(D[7], ng_r16(A[1]));
        if (!down) A[1] += 4;
        A[2] = A[0] + SXW(D[7]);
        SETW(D[1], ng_r16(A[2] + 6));
        A[4] = A[5] + 0x3954;
        if (D[1] & 4) { D[1] &= ~4u; A[4] = A[5] + 0x395C; }
        SETB(D[7], ng_r16(A[2] + 4) != 0xFFFF ? 0xFF : 0);
        SETW(D[7], W(D[7]) & 4);
        SETB(D[7], B(D[7]) | B(D[1]));
        SETW(D[7], W(D[7]) * 4);
        A[3] = table;
        port_call(A[3] + SXW(D[7]), ret);
    }
}
/* $11CFE: the tile pass of a tick. The two draw lists (at $1948(A5) and $294E(A5), end pointer at $400, used
 * in turn: $1946(A5)) are sorted and every piece goes through the jump table: the first list upwards from
 * the start of the sprite areas ($A086), the second downwards from their ends ($A0C6). */
static void tile_pass_frame(void)
{
    A[5] = 0x108000;
    SETB(D[0], V8(0x1946));
    if (B(D[0]) != V8(0x1947)) { port_tail(0x11D08); return; }   /* waits for the Y pass: the original does */
    bool down = B(D[0]) & 0x80;
    A[0] = A[5] + (down ? 0x294E : 0x1948);
    A[1] = A[0];
    A[2] = ng_r32(A[0] + 0x400);
    if (A[1] < A[2]) {
        port_call(0x113EA, down ? 0x11DB4 : 0x11D28);
        ng_push32(A[6]);
        A[6] = 0x3C0000;
        int from = down ? 2 : 0;
        A[4] = A[5] + 0x3954; ng_w16(A[4] + from + 4, ng_r16(A[4] + from));
        A[4] = A[5] + 0x395C; ng_w16(A[4] + from + 4, ng_r16(A[4] + from));
        pass_walk(down, down ? 0xA0C6 : 0xA086, down ? 0x11E0E : 0x11D7C);
        A[6] = ng_pop32();
        map_bank_home();
    }
    A[0] = A[5] + 0x1948;
    uint8_t f = (uint8_t)~V8(0x1946);
    ng_w8(A[5] + 0x1946, f);
    if (f & 0x80) A[0] = A[5] + 0x294E;
    ng_w32(A[0] + 0x400, A[0]);
    ng_w16(A[0] + 0x1004, 0x1004);
    rts();
}
/* ---- smaller routines ---- */
/* $1448C: moves the object A6 ($13968), stores the result at $28(A6) and the contact bits D6 in its flags
 * $15/$5F(A6), the ground class in $6C(A6), and updates its position on the screen. */
static void obj_move_collide(void)
{
    port_call(0x13968, 0x14492);
    for (int i = 0; i < 4; i++) ng_w32(A[6] + 0x28 + 4 * i, D[i]);
    ng_w32(A[6] + 0x38, A[0]);
    SETB(D[0], ng_r8(A[6] + 0x15) & 0x3F);
    SETB(D[1], ng_r8(A[6] + 0x5F) & 0xF8);
    if (B(D[6]) & 0x80) {
        
        SETB(D[1], B(D[1]) | 0x80);
        ng_w8(A[6] + 0x5A, 0x0F);
    }
    if (D[6] & 1) SETB(D[0], B(D[0]) | 0x40);
    if (D[6] & 2) SETB(D[0], B(D[0]) | 0x80);
    if (D[6] & 4) SETB(D[1], B(D[1]) | 1);
    if (D[6] & 8) SETB(D[1], B(D[1]) | 4);
    SETW(D[5], (D[6] & 16) ? 2 : 0);
    SETB(D[1], B(D[1]) | B(D[5]));
    ng_w8(A[6] + 0x15, B(D[0]));
    ng_w8(A[6] + 0x5F, B(D[1]));
    A[7] -= 12;
    ng_w32(A[7], D[4]); ng_w32(A[7] + 4, D[6]); ng_w32(A[7] + 8, D[7]);
    D[7] >>= 8;
    ng_w16(A[6] + 0x6C, W(D[7]));
    A[0] = A[6] + 0x28;
    port_call(0x1ABCC, 0x1450C);
    if (ng_r8(A[6] + 0x15) & 0x40) port_call(0x1AD8C, 0x1451C);
    D[4] = ng_r32(A[7]); D[6] = ng_r32(A[7] + 4); D[7] = ng_r32(A[7] + 8);
    A[7] += 12;
    rts();
}
/* $19E40: counts the objects of A6's list (linked through $08) by their kind $69 (0-8) into the nine
 * bytes at $4326(A5). */
static void list_count_kinds(void)
{
    D[0] = 0;
    A[0] = A[5] + 0x4326;
    ng_w32(A[0], 0); ng_w32(A[0] + 4, 0); ng_w8(A[0] + 8, 0);
    A[1] = ng_r32(A[6] + 8);
    for (long n = 0; A[1] != A[6]; n++) {
        if (n > 100000) { port_log("port: mslugx list_count_kinds: list without end\n"); break; }
        SETB(D[0], ng_r8(A[1] + 0x69));
        if (W(D[0]) < 9) ng_w8(A[0] + W(D[0]), ng_r8(A[0] + W(D[0])) + 1);
        A[1] = ng_r32(A[1] + 8);
    }
    rts();
}
/* $1AC3C: adds the speed $08/$0C(A0) to the position $00/$04(A0), then obj_world_pos */
static void obj_advance(void)
{
    D[0] = ng_r32(A[0] + 8);  ng_w32(A[0], ng_r32(A[0]) + D[0]);
    D[0] = ng_r32(A[0] + 12);
    uint32_t y = ng_r32(A[0] + 4);
    ng_w32(A[0] + 4, y + D[0]);
    CPU.x = (uint32_t)(y + D[0]) < y;                 /* the add's carry stays in X */
    obj_world_pos();
}
/* Text layer. $3CF9A writes one character: D0.w = address in the video RAM, D1 = palette (upper byte) and
 * tile page (lower byte), D2.b = character; D0.w moves on by one column ($20). */
static void text_put_body(void)
{
    SWAP(D[0]);
    SETW(D[0], W(D[1]));
    SETB(D[0], B(D[0]) << 4);
    SETW(D[0], W(D[0]) << 4);
    SETB(D[0], B(D[2]));
    ng_w32(0x3C0000, D[0]);
    SWAP(D[0]);
    SETW(D[0], W(D[0]) + 0x20);
    ng_w16(0x3C0000, 0x8200);
}
static void text_put(void) { text_put_body(); rts(); }
/* $3D1B8: next character of the text at A0 into D2.b. Commands start with a backslash: n = next line (D3.w
 * is the start of the line), c = tile page, p = palette, l = position. An address past the layer is an error
 * the original answers with trap 15 and then goes on: that stays original code - for text_next itself to its
 * end (ret = 0, false: the routine is done), for a caller as the rest of its call of text_next (ret = where
 * that call returns to). */
static bool text_next_body(uint32_t ret)
{
    for (;;) {
        SETB(D[2], ng_r8(A[0])); A[0]++;
        if (B(D[2]) != 0x5C) return true;
        SETB(D[2], ng_r8(A[0])); A[0]++;
        switch (B(D[2])) {
        case 0x6E:
            SETW(D[3], W(D[3]) + 1);
            if (W(D[3]) >= 0x7500) { PORT_PROBED("mslugx text: line outside the layer"); }
            if (W(D[3]) >= 0x7500) { if (!ret) { port_tail(0x3D20A); return false; } port_call(0x3D20A, ret); return true; }
            SETW(D[0], W(D[3]));
            break;
        case 0x63:
            SETW(D[1], W(D[1]) & 0xFF00); SETB(D[1], ng_r8(A[0])); A[0]++;
            break;
        case 0x70:
            SETW(D[1], W(D[1]) & 0xFF);
            SETB(D[7], ng_r8(A[0]) & 0x0F); A[0]++;
            SETW(D[7], W(D[7]) << 8);
            SETW(D[1], W(D[1]) | W(D[7]));
            break;
        case 0x6C:
            
            D[3] = ng_r8(A[0]); A[0]++;
            SETW(D[3], W(D[3]) << 5);
            SETB(D[3], B(D[3]) + ng_r8(A[0])); A[0]++;
            SETW(D[3], W(D[3]) + 0x7000);
            if (W(D[3]) >= 0x7500) { PORT_PROBED("mslugx text: position outside the layer"); }
            if (W(D[3]) >= 0x7500) { if (!ret) { port_tail(0x3D224); return false; } port_call(0x3D224, ret); return true; }
            SETW(D[0], W(D[3]));
            break;
        default:
            return true;
        }
    }
}
static void text_next(void) { if (text_next_body(0)) rts(); }
/* $3D244: writes the text at A0 (up to a zero byte) from the address D0.w */
static void text_string(void)
{
    SETW(D[3], W(D[0]));
    for (;;) {
        text_next_body(0x3D24A);
        if (!B(D[2])) break;
        text_put_body();
    }
    rts();
}
/* $8512: in the vertical blank, copies the palettes the manager has loaded (first byte's bit 7 set) from the
 * buffers at -$706(A5) to the palette RAM at $400000, if there are any (bit 7 of $1945(A5)); then selects
 * the palette bank by $1944(A5). With $1942(A5) set it does something else: the original code. */
static void pal_copy(void)
{
    ng_w8(0x300001, B(D[0]));
    if (ng_r16(A[5] + 0x1942)) { port_tail(0x8518); return; }
    uint8_t f = ng_r8(A[5] + 0x1945);
    ng_w8(A[5] + 0x1945, f & 0x7F);
    if (f & 0x80) {
        ng_w8(0x3A000F, B(D[0]));
        A[0] = A[5] - 0x706;
        ng_w16(A[0], ng_r16(A[0]) & 0x8000);
        A[1] = 0x400000;
        D[7] = 7;
        for (uint32_t off = 0; off < 0x2000; off += 0x20) {
            f = ng_r8(A[0] + off);
            ng_w8(A[0] + off, f & 0x7F);
            if (!(f & 0x80)) continue;
            for (int i = 0; i < 6; i++) D[i] = ng_r32(A[0] + off + 4 * i);
            A[2] = ng_r32(A[0] + off + 24); A[3] = ng_r32(A[0] + off + 28);
            for (int i = 0; i < 6; i++) ng_w32(A[1] + off + 4 * i, D[i]);
            ng_w32(A[1] + off + 24, A[2]); ng_w32(A[1] + off + 28, A[3]);
        }
    }
    ng_w8(0x300001, B(D[0]));
    ng_w8(ng_r8(A[5] + 0x1944) ? 0x3A001F : 0x3A000F, B(D[0]));
    rts();
}
/* $C6F9E: background layer A0: speed $08/$0C = D0/D1 (16.16) times 2 times the parallax factors $26/$28
 * (8.8), with the fractions kept in $2A/$2B; then the layer moves (obj_advance). D0/D1 stay. */
static uint32_t parallax(uint32_t v, uint32_t factor_at, uint32_t frac_at, uint32_t *d7)
{
    v += v;
    SETW(*d7, ng_r16(factor_at));
    int16_t k = S16(W(*d7));
    D[6] = (D[6] & 0xFFFF0000u) | (uint16_t)(W(v) >> 1);
    D[6] = (uint32_t)((int32_t)k * (int32_t)S16(W(D[6])));
    unsigned sum = ng_r8(frac_at) + B(D[6]);
    ng_w8(frac_at, (uint8_t)sum);
    D[5] = sum > 0xFF ? 0xFFFFFFFFu : 0;
    D[6] = (uint32_t)(S32(D[6]) >> 8) - D[5];
    v = (uint32_t)((int32_t)k * (int32_t)S16(v >> 16));
    return (v << 7) + D[6];
}
static void bg_scroll(void)
{
    A[7] -= 8; ng_w32(A[7], D[0]); ng_w32(A[7] + 4, D[1]);
    D[0] = parallax(D[0], A[0] + 0x26, A[0] + 0x2A, &D[7]);
    ng_w32(A[0] + 8, D[0]);
    D[1] = parallax(D[1], A[0] + 0x28, A[0] + 0x2B, &D[7]);
    ng_w32(A[0] + 12, D[1]);
    port_call(0x1AC3C, 0xC6FEC);
    D[0] = ng_r32(A[7]); D[1] = ng_r32(A[7] + 4); A[7] += 8;
    rts();
}
/* $469C: once per tick: ages the 16 words at the pointer -$171A(A5) (a ring from -$181A(A5) to $1068E6),
 * takes over two request bytes, swaps the two hit box tables (hit_enter, hit_query) and clears the new
 * one, and drops the entries of the 16 slots at -$18AA(A5) whose object no longer carries the slot's number. */
static void hit_tick(void)
{
    D[7] = 0;
    A[0] = ng_r32(A[5] - 0x171A);
    for (int i = 0; i < 16; i++, A[0] += 2) ng_w16(A[0], ng_r16(A[0]) >> 1);
    if (A[0] >= 0x1068E6) A[0] = A[5] - 0x181A;
    ng_w32(A[5] - 0x171A, A[0]);
    ng_w8(A[5] - 0x181E, ng_r8(A[5] - 0x181D)); ng_w8(A[5] - 0x181D, 0);
    ng_w8(A[5] - 0x181C, ng_r8(A[5] - 0x181B)); ng_w8(A[5] - 0x181B, 0);
    A[4] = A[5] - 0x1C1C; A[3] = A[5] - 0x1A6A;
    uint8_t f = ng_r8(A[5] - 0x1C1E);
    ng_w8(A[5] - 0x1C1E, f ^ 0x80);
    if (!(f & 0x80)) { uint32_t t = A[3]; A[3] = A[4]; A[4] = t; }
    ng_w16(A[4] + 0x100, 0);
    for (int i = 0; i < 7; i++) D[i] = 0;
    for (uint32_t a = A[4] + 0x102; a < A[4] + 0x1B2; a += 2) ng_w16(a, 0);
    A[1] = A[4] + 0x102;
    A[4] = A[5] - 0x18AA;
    D[7] = 0;
    do {
        A[0] = ng_r32(A[4]);
        if (A[0] && ng_r8(A[0] + 0x6B) != B(D[7])) ng_w32(A[4], 0);
        SETW(D[7], W(D[7]) + 1);
        A[4] += 8;
    } while (A[4] < 0x1067D6);
    rts();
}
/* $13CF8: looks through the platforms at D0/D1 (relative to A0) for ground of the class D7.w.
 *   out carry set and D0/D1/A0 = position on that platform; carry clear and D0/D1/A0 unchanged if none */
static void platform_find_class(void)
{
    A[7] -= 12; ng_w32(A[7], D[0]); ng_w32(A[7] + 4, D[1]); ng_w32(A[7] + 8, A[0]);
    ng_w16(A[5] + 0x4016, W(D[7]));
    D[2] = 0; D[3] = 0;
    port_call(0x1381C, 0x13D08);
    port_call(0x1382A, 0x13D0C);
    while (A[1]) {
        if (A[0]) { D[0] += ng_r32(A[0] + 0x14); D[1] += ng_r32(A[0] + 0x18); }
        D[0] -= ng_r32(A[1] + 0x14); D[1] -= ng_r32(A[1] + 0x18);
        A[0] = A[1];
        SWAP(D[0]); SWAP(D[1]);
        port_call(0x12938, 0x13D36);
        SWAP(D[1]); SWAP(D[0]); SWAP(D[7]);
        if (W(D[7]) == ng_r16(A[5] + 0x4016)) {
            
            A[7] += 12; CPU.c = 1; rts(); return;
        }
        port_call(0x1382A, 0x13D48);
    }
    D[0] = ng_r32(A[7]); D[1] = ng_r32(A[7] + 4); A[0] = ng_r32(A[7] + 8); A[7] += 12;
    CPU.c = 0;
    rts();
}
/* $A8498: tick of one kind of object (two points at $6E(A6), 16 bytes each: position and speed): each
 * moves (obj_advance on a copy at $28(A6)) and runs the object's animation; when that has ended the object
 * goes on at $4188. */
static void obj_two_points_tick(void)
{
    A[7] -= 2; ng_w16(A[7], ng_r16(A[6] + 0x26));
    SETW(D[7], 2);
    A[1] = A[6] + 0x6E;
    do {
        A[0] = A[6] + 0x28;
        for (int i = 0; i < 4; i++, A[0] += 4) ng_w32(A[0], ng_r32(A[1] + 4 * i));
        ng_push32(A[1]);
        A[7] -= 2; ng_w16(A[7], W(D[7]));
        port_call(0x1AC38, 0xA84C0);
        port_call(0x427A, 0xA84C6);
        if (CPU.c) ng_w8(A[6] + 0x5F, ng_r8(A[6] + 0x5F) | 0x80);
        ng_w16(A[6] + 0x26, 0);
        SETW(D[7], ng_r16(A[7])); A[7] += 2;
        A[1] = ng_pop32();
        ng_w32(A[1], ng_r32(A[6] + 0x28)); ng_w32(A[1] + 4, ng_r32(A[6] + 0x2C));
        A[1] += 0x10;
        SETW(D[7], W(D[7]) - 1);
    } while (W(D[7]));
    ng_w16(A[6] + 0x26, ng_r16(A[7])); A[7] += 2;
    if (ng_r8(A[6] + 0x5F) & 0x80) { port_tail(0x4188); return; }
    rts();
}
/* $145BC: one step of an object that moves by a speed $62(A6) in the direction $6D(A6): sets the movement
 * options at $4004-$4009(A5) from its flags, turns speed and direction into D2/D3 ($2E98), drops the step
 * if a wall on that side was met last time (bits 3/4 of $15(A6)), and moves (obj_move_collide).
 *   out D0 = the ground result D7, halves swapped */
static void obj_step(void)
{
    uint32_t o = A[6];
    ng_w32(A[5] + 0x4004, 0);
    ng_w8(A[5] + 0x4009, 0xFF);
    ng_w8(A[5] + 0x4008, (ng_r8(o + 0x15) & 0x20) ? 0 : 0xFF);
    D[0] = ng_r32(o + 0x28); D[1] = ng_r32(o + 0x2C); A[0] = ng_r32(o + 0x38);
    if (!(ng_r8(o + 0x15) & 0x40)) {
        
        D[2] = ng_r32(o + 0x62); D[3] = 0;
    } else {
        if (!(ng_r8(o + 0x5F) & 0x20) && ng_r8(o + 0x6D) == 0x40) ng_w32(A[5] + 0x4004, ng_r32(A[5] + 0x4004) | 0x7FE);
        if (ng_r8(o + 0x5F) & 0x10) {
            ng_w32(A[5] + 0x4004, ng_r32(A[5] + 0x4004) | 0x28009800);
            if (ng_r8(o + 0x6D) != 0x40) ng_w32(A[5] + 0x4004, ng_r32(A[5] + 0x4004) | 0x7FE);
        }
        D[0] = ng_r32(o + 0x62);
        SETB(D[1], ng_r8(o + 0x6D));
        SETW(D[1], W(D[1]) << 8);
        port_call(0x2E98, 0x14642);
        D[3] = 0u - D[0]; D[2] = D[1];
        if (ng_r8(o + 0x6C) == 0x0D) {
            PORT_PROBED("mslugx obj_step: ground class $0D");
            D[0] = ng_r32(o + 0x30); D[1] = ng_r32(o + 0x34) - 0x4000;
            D[2] = (uint32_t)(S32(D[2] - D[0]) >> 5) + D[0];
            D[3] = (uint32_t)(S32(D[3] - D[1]) >> 5) + D[1];
        }
    }
    D[0] = ng_r32(o + 0x28); D[1] = ng_r32(o + 0x2C); A[0] = ng_r32(o + 0x38);
    uint8_t f = ng_r8(o + 0x15);
    ng_w8(o + 0x15, f & ~8);
    if ((f & 8) && S32(D[2]) >= 0) { D[2] = 0; D[3] = 0; }
    f = ng_r8(o + 0x15);
    ng_w8(o + 0x15, f & ~0x10);
    if ((f & 0x10) && S32(D[2]) < 0) { D[2] = 0; D[3] = 0; }
    port_call(0x1448C, 0x146A2);
    D[0] = D[7];
    SWAP(D[0]);
    D[0] = ng_logic32(D[0]);
    rts();
}
/* $13F82: enters the platform A0 into the search grid: its box (position $14/$1C, extended by the four
 * bytes at $26(A0) times 8) to $2C(A0), and the platform's bit (number $42A4(A5)) into the bytes of the
 * 32-pixel columns at $426E(A5) and rows at $4280(A5) it covers. */
static void platform_grid_enter(void)
{
    A[1] = ng_r32(A[0] + 0x26);
    D[0] = ng_r32(A[0] + 0x1C); D[1] = ng_r32(A[0] + 0x20); D[2] = ng_r32(A[0] + 0x14); D[3] = ng_r32(A[0] + 0x18);
    if (S32(D[0]) > S32(D[2])) { uint32_t t = D[0]; D[0] = D[2]; D[2] = t; }
    if (S32(D[1]) > S32(D[3])) { uint32_t t = D[1]; D[1] = D[3]; D[3] = t; }
    for (int i = 4; i < 8; i++) {
        D[i] = ng_r8(A[1]); A[1]++;
        SETW(D[i], (int8_t)B(D[i]));
        if (i == 7) SETW(D[7], W(D[7]) + 1);
        SETW(D[i], W(D[i]) << 3);
    }
    SETW(D[6], W(D[6]) + W(D[4])); SETW(D[7], W(D[7]) + W(D[5]));
    for (int i = 4; i < 8; i++) { SWAP(D[i]); D[i - 4] += D[i]; }
    for (int i = 0; i < 4; i++) ng_w32(A[0] + 0x2C + 4 * i, D[i]);
    for (int i = 0; i < 4; i++) SWAP(D[i]);
    /* from here on with the 68000's flags: callers get them through platform_register */
    SETW(D[4], 0xFF80);
    SETW(D[2], ng_sub16(0xFF80, W(D[2]))); if (CPU.n) { rts(); return; }
    SETW(D[0], ng_sub16(0xFF80, W(D[0]))); if (CPU.n) { D[0] = ng_logic32(0); }
    SETW(D[4], ng_logic16(0x80));
    SETW(D[3], ng_sub16(0x80, W(D[3]))); if (CPU.n) { rts(); return; }
    SETW(D[1], ng_sub16(0x80, W(D[1]))); if (CPU.n) { PORT_PROBED("mslugx platform_grid_enter: cut at the top"); D[1] = ng_logic32(0); }
    SETW(D[4], ng_logic16(0x23F));
    ng_cmp16(0x23F, W(D[0])); if (CC_GT) { rts(); return; }
    ng_cmp16(0x23F, W(D[2])); if (CC_GT) { SETW(D[2], ng_logic16(0x23F)); }
    SETW(D[4], ng_logic16(0x1FF));
    ng_cmp16(0x1FF, W(D[1])); if (CC_GT) { rts(); return; }
    ng_cmp16(0x1FF, W(D[3])); if (CC_GT) { PORT_PROBED("mslugx platform_grid_enter: cut at the bottom"); SETW(D[3], ng_logic16(0x1FF)); }
    SETW(D[0], W(D[0]) >> 5); SETW(D[2], (uint16_t)(W(D[2]) >> 5) - W(D[0]));
    SETW(D[1], W(D[1]) >> 5); SETW(D[3], ng_sub16(W(D[1]), (uint16_t)(W(D[3]) >> 5)));
    SETW(D[7], ng_logic16(ng_r16(A[5] + 0x42A4)));
    if (!ng_logic8(ng_r8(A[1]))) bit_set(A[5] + 0x4290, D[7]);
    A[1] = A[5] + 0x426E + SXW(D[0]);
    do { bit_set(A[1], D[7]); A[1]++; SETW(D[2], W(D[2]) - 1); } while (W(D[2]) != 0xFFFF);
    A[1] = A[5] + 0x4280 + SXW(D[1]);
    do { bit_set(A[1], D[7]); A[1]++; SETW(D[3], W(D[3]) - 1); } while (W(D[3]) != 0xFFFF);
    rts();
}
/* $1945C: has the box at A0 (x, y, w, h words, mirrored by the object's flags) of the moving object A6 left
 * the area whose limits are the words at $04-$0A of the record at $42F0(A5)? Only the side it moves towards
 * (position $3C/$40 against $44/$48 of A6) is tested.   out carry set = outside */
static void area_left(void)
{
    A[1] = ng_r32(A[5] + 0x42F0);
    A[2] = ng_r32(A[1]);
    for (int i = 0; i < 4; i++) D[i] = ng_r32(A[6] + 0x3C + 4 * i);
    if (A[2]) {
        PORT_PROBED("mslugx area_left: area relative to an object");
        D[0] -= ng_r32(A[2] + 0x14); D[1] -= ng_r32(A[2] + 0x18); D[2] -= ng_r32(A[2] + 0x1C); D[3] -= ng_r32(A[2] + 0x20);
    }
    D[2] -= D[0]; D[3] -= D[1];
    SWAP(D[0]); SWAP(D[1]);
    for (int i = 4; i < 8; i++) { SETW(D[i], ng_r16(A[0])); A[0] += 2; }
    SETW(D[6], W(D[6]) + W(D[4]));
    if (ng_r8(A[6] + 0x15) & 1) {
        uint32_t t = D[4]; D[4] = D[6]; D[6] = t;
        SETW(D[4], -W(D[4])); SETW(D[6], -W(D[6]));
    }
    bool out = false;
    if (D[2]) {
        if (S32(D[2]) < 0) { SETW(D[4], W(D[4]) + W(D[0])); out = !((uint16_t)(W(D[4]) - ng_r16(A[1] + 8)) & 0x8000); }
        else { SETW(D[6], W(D[6]) + W(D[0])); out = ((uint16_t)(W(D[6]) - ng_r16(A[1] + 4)) & 0x8000) != 0; }
    }
    if (!out) {
        SETW(D[7], W(D[7]) + W(D[5]));
        if (ng_r8(A[6] + 0x15) & 2) {
            
            uint32_t t = D[5]; D[5] = D[7]; D[7] = t;
            SETW(D[5], -W(D[5])); SETW(D[7], -W(D[7]));
        }
        if (D[3]) {
            if (S32(D[3]) < 0) { SETW(D[5], W(D[5]) + W(D[1])); out = !((uint16_t)(W(D[5]) - ng_r16(A[1] + 10)) & 0x8000); }
            else { SETW(D[7], W(D[7]) + W(D[1])); out = ((uint16_t)(W(D[7]) - ng_r16(A[1] + 6)) & 0x8000) != 0; }
        }
    }
    CPU.c = out;
    rts();
}
/* $11E60: the Y pass of a frame, called in the vertical blank. When a new frame is ready ($1946(A5) differs
 * from $1947(A5)) it walks that frame's draw list through the Y pass table and hides the sprites that are left
 * ($103A6, $10BC8: the original code); carry set if it did. For the host renderer the columns the Y pass shows
 * are the frame's draw list. */
static void y_pass_frame(void)
{
    A[5] = 0x108000;
    SETB(D[0], V8(0x1946));
    if (B(D[0]) == V8(0x1947)) { CPU.c = 0; rts(); return; }
    if (ngl_port_render) pr_begin();
    ng_w8(A[5] + 0x1947, B(D[0]));
    bool down = !(B(D[0]) & 0x80);
    A[0] = A[5] + (down ? 0x294E : 0x1948);
    ng_push32(A[6]);
    A[6] = 0x3C0000;
    int from = down ? 2 : 0;
    A[4] = A[5] + 0x3954; ng_w16(A[4] + from + 4, ng_r16(A[4] + from));
    A[4] = A[5] + 0x395C; ng_w16(A[4] + from + 4, ng_r16(A[4] + from));
    pass_walk(down, down ? 0xA0E6 : 0xA0A6, down ? 0x11F90 : 0x11ED2);
    for (int k = 0; k < 2; k++) {                     /* hide the sprites of both areas that are left over */
        A[4] = A[5] + (k ? 0x395C : 0x3954);
        SETW(D[0], ng_r16(A[4] + 4)); SETW(D[1], ng_r16(A[4] + 6));
        if (down) {
            if (!(S16(W(D[0])) < S16(W(D[1])))) SETW(D[0], W(D[1]));
            SETW(D[1], -(ng_r16(A[4]) - W(D[0])));
            port_call(0x10BC8, k ? 0x11FD0 : 0x11FB2);
        } else {
            if (!(S16(W(D[0])) > S16(W(D[1])))) SETW(D[0], W(D[1]));
            SETW(D[1], ng_r16(A[4] + 2) - W(D[0]));
            port_call(0x103A6, k ? 0x11F14 : 0x11EF6);
        }
    }
    A[6] = ng_pop32();
    map_bank_home();
    CPU.c = 1;
    if (ngl_port_render) pr_end();
    rts();
}
static void render_frame_start(void) { pr_frame_start(); }

/* the callers load everything again for the next piece: the scratch registers are not compared */
#define TILE_PASS_IGN (0xFF | PORT_IGN_A(3) | PORT_IGN_FLAGS)

/* ---------- constructed inputs (--port-probe) ----------
 * For the paths no test run reaches: an input that takes the path, made from the state of a real call. The
 * positions and movements are drawn at random, so that the paths around them are compared as well. */
static int32_t rnd_range(int32_t lo, int32_t hi) { return lo + (int32_t)(port_rnd() % (uint32_t)(hi - lo + 1)); }
static uint32_t probe_scratch(void) { return (A[7] & 0xFFFFFF) - 0x300; }   /* unused RAM below the stack */
static void probe_text(const char *t, int n)
{
    A[0] = probe_scratch();
    for (int i = 0; i < n; i++) ng_w8(A[0] + i, (uint8_t)t[i]);
}
static uint32_t probe(uint32_t addr, int v)
{
    uint32_t t;
    switch (addr) {
    case 0x013214: case 0x01351A: {                   /* a step over the ground */
        if (v < 0) return addr;
        int h = addr == 0x013214;
        uint32_t *pos = &D[h ? 0 : 1], *other = &D[h ? 1 : 0], *mov = &D[h ? 2 : 3];
        switch (v) {
        case 0: *mov = 0; break;                                                   /* no movement */
        case 1: *pos = (*pos & 0xFFF80000u) | (port_rnd() & 0x7FFFF);              /* anywhere in its cell */
                *mov = (uint32_t)rnd_range(-0xC0000, 0xC0000); break;
        case 2: *pos = (*pos & 0xFFF80000u) | (port_rnd() & 0x7FFFF);
                *other = (*other & 0xFFF80000u) | (port_rnd() & 0x7FFFF);
                *mov = (uint32_t)rnd_range(-0x20000, 0x20000); break;
        case 3: *pos += (uint32_t)rnd_range(-0x200000, 0x200000);                  /* near by, on the class it stood on */
                *other += (uint32_t)rnd_range(-0x200000, 0x200000);
                *mov = (uint32_t)rnd_range(-0xC0000, 0xC0000); break;
        case 4: SETW(D[7], (port_rnd() % 0x10) * 4);                               /* on another class */
                *pos = (*pos & 0xFFF80000u) | (port_rnd() & 0x7FFFF);
                *mov = (uint32_t)rnd_range(-0xC0000, 0xC0000); break;
        case 5: SETW(D[7], (port_rnd() % 0x10) * 4);                               /* and anywhere in the cell */
                *pos = (*pos & 0xFFF80000u) | (port_rnd() & 0x7FFFF);
                *other = (*other & 0xFFF80000u) | (port_rnd() & 0x7FFFF);
                *mov = (uint32_t)rnd_range(-0xC0000, 0xC0000); break;
        case 6: SETW(D[7], (port_rnd() % 0x10) * 4);                               /* a short movement at a cell's edge */
                *pos = (*pos & 0xFFF80000u) | (port_rnd() & 1 ? 0x70000 + (port_rnd() & 0xFFFF) : port_rnd() & 0xFFFF);
                *other = (*other & 0xFFF80000u) | (port_rnd() & 0x7FFFF);
                *mov = (uint32_t)rnd_range(-0x18000, 0x18000); break;
        default: return 0;
        }
        return addr;
    }
    case 0x014160:                                    /* platform_search_begin: boxes over the edges of the grid */
        if (v < 0) return addr;
        if (v > 1) return 0;
        D[0] = (uint32_t)rnd_range(-0x100, 0x380) << 16; D[1] = (uint32_t)rnd_range(-0x100, 0x380) << 16;
        D[2] = (uint32_t)rnd_range(-0x100, 0x100) << 16; D[3] = (uint32_t)rnd_range(-0x100, 0x100) << 16;
        if (v == 1) SET8(0x4008, 0xFF);
        return addr;
    case 0x0140C4:                                    /* platform_register: a slot number that is none */
        if (v < 0) return addr;
        if (v > 0) return 0;
        ng_w8(A[6] + 0x6A, (uint8_t)rnd_range(8, 0xFE));
        return addr;
    case 0x00427E:                                    /* anim_run: a state without a script */
        if (v < 0) return addr;
        if (v > 0) return 0;
        ng_w32(A[0], 0);
        return addr;
    case 0x00427A:
        if (v < 0) return addr;
        if (v > 0) return 0;
        ng_w32(A[6] + 0x20, 0);
        return addr;
    /* scaled pieces are never mirrored vertically: the mirrored routine on the input of its sibling */
    case 0x00A096: t = 0x00A09E; goto sibling;
    case 0x00A09A: t = 0x00A0A2; goto sibling;
    case 0x00A0D6: t = 0x00A0DE; goto sibling;
    case 0x00A0DA: t = 0x00A0E2; goto sibling;
    case 0x00A0B6: t = 0x00A0BE; goto sibling;
    case 0x00A0BA: t = 0x00A0C2; goto sibling;
    case 0x00A0F6: t = 0x00A0FE; goto sibling;
    case 0x00A0FA: t = 0x00A102; goto sibling;
    sibling:
        return v <= 0 ? t : 0;
    case 0x0C714E:                                    /* bg_load: a map header without cell data */
        if (v < 0) return addr;
        if (v > 0) return 0;
        t = probe_scratch();
        for (int i = 0; i < 16; i += 2) ng_w16(t + i, ng_r16(A[1] + i));
        ng_w32(t + 4, 0xFFFFFFFFu);
        A[1] = t;
        return addr;
    case 0x0C70FC:                                    /* bg_load_window: rectangles over the edges of the window */
        if (v < 0) return addr;
        if (v > 2) return 0;
        SETW(D[2], rnd_range(1, 0x28)); SETW(D[3], rnd_range(1, 0x28));
        SETW(D[4], ng_r16(A[0] + 0x36) + rnd_range(-8, 0x28)); SETW(D[5], ng_r16(A[0] + 0x38) + rnd_range(-8, 0x28));
        return addr;
    case 0x004C24:                                    /* the debug display of the boxes */
        if (v < 0) return addr;
        if (v > 0) return 0;
        ng_w8(0x10F000, ng_r8(0x10F000) | 0x40);
        return addr;
    case 0x0049E8:
        if (v < 0) return addr;
        if (v > 0) return 0;
        ng_w8(0x10F000, ng_r8(0x10F000) | 0x20);
        return addr;
    case 0x03D1B8: case 0x03D244:                     /* text: the position command, addresses outside the layer */
        if (v < 0) return addr;
        switch (v) {
        case 0: probe_text("\\l\x05\x03" "AB\\l\x10\x1F" "C\0\0", 12); break;
        case 1: probe_text("A\\l\x30\x00" "B\0\0", 8); break;
        case 2: probe_text("AB\\nC\0\0", 7); SETW(D[0], 0x74FF); SETW(D[3], 0x74FF); break;
        default: return 0;
        }
        return addr;
    case 0x0145BC:                                    /* obj_step: an object on ground class $0D */
        if (v < 0) return addr;
        if (v > 0) return 0;
        ng_w8(A[6] + 0x6C, 0x0D); ng_w8(A[6] + 0x15, ng_r8(A[6] + 0x15) | 0x40);
        return addr;
    case 0x013F82:                                    /* platform_grid_enter: boxes over the edges of the grid */
        if (v < 0) return addr;
        if (v > 1) return 0;
        ng_w32(A[0] + 0x1C, (uint32_t)rnd_range(-0x100, 0x380) << 16); ng_w32(A[0] + 0x20, (uint32_t)rnd_range(-0x100, 0x380) << 16);
        ng_w32(A[0] + 0x14, ng_r32(A[0] + 0x1C) + ((uint32_t)rnd_range(-0x80, 0x80) << 16));
        ng_w32(A[0] + 0x18, ng_r32(A[0] + 0x20) + ((uint32_t)rnd_range(-0x80, 0x80) << 16));
        return addr;
    case 0x01945C:                                    /* area_left: an area that moves with an object */
        if (v < 0) return addr;
        if (v > 0) return 0;
        t = probe_scratch();
        for (int i = 0; i < 16; i += 2) ng_w16(t + i, ng_r16(ng_r32(A[5] + 0x42F0) + i));
        ng_w32(t, A[6]);
        ng_w32(A[5] + 0x42F0, t);
        return addr;
    }
    return 0;
}

static const PortRoutine routines[] = {
    { 0x0C79FE, terrain_cell,  "terrain_cell",  0 },
    { 0x01AC4C, obj_distance,  "obj_distance",  0 },
    { 0x01ABCC, obj_world_pos, "obj_world_pos", 0 },
    { 0x012938, ground_probe,  "ground_probe",  0 },
    { 0x01382A, platform_next, "platform_next", PORT_IGN_STACK },   /* its end, platform_search_next, keeps registers off the stack */
    { 0x013968, move_collide,  "move_collide",  PORT_IGN_STACK },
    { 0x013214, ground_step_h, "ground_step_h", PORT_IGN_STACK },
    { 0x01351A, ground_step_v, "ground_step_v", PORT_IGN_STACK },
    { 0x014160, platform_search_begin, "platform_search_begin", PORT_IGN_STACK },
    { 0x01424C, platform_search_next,  "platform_search_next",  PORT_IGN_STACK },
    { 0x0140C4, platform_register,     "platform_register",     0 },
    { 0x00A03E, piece_queue,   "piece_queue",   PORT_IGN_STACK },
    { 0x004364, anim_piece,    "anim_piece",    PORT_IGN_STACK },
    { 0x00427E, anim_run,      "anim_run",      PORT_IGN_STACK },
    { 0x00427A, anim_run_obj,  "anim_run (object)", PORT_IGN_STACK },   /* where most calls arrive */
    { 0x00A106, tile_pass_up,    "tile_pass_up",    TILE_PASS_IGN },
    { 0x00A3A0, tile_pass_up_h,  "tile_pass_up_h",  TILE_PASS_IGN },
    { 0x00A63C, tile_pass_up_v,  "tile_pass_up_v",  TILE_PASS_IGN },
    { 0x00A8DA, tile_pass_up_hv, "tile_pass_up_hv", TILE_PASS_IGN },
    { 0x00D26E, tile_pass_dn,    "tile_pass_dn",    TILE_PASS_IGN },
    { 0x00D506, tile_pass_dn_h,  "tile_pass_dn_h",  TILE_PASS_IGN },
    { 0x00D7A0, tile_pass_dn_v,  "tile_pass_dn_v",  TILE_PASS_IGN },
    { 0x00DA3C, tile_pass_dn_hv, "tile_pass_dn_hv", TILE_PASS_IGN },
    /* the same through their entries in the jump tables at $A086 and $A0C6, where the calls arrive */
    { 0x00A086, tile_pass_up,    "tile_pass_up (table)",    TILE_PASS_IGN },
    { 0x00A08A, tile_pass_up_h,  "tile_pass_up_h (table)",  TILE_PASS_IGN },
    { 0x00A08E, tile_pass_up_v,  "tile_pass_up_v (table)",  TILE_PASS_IGN },
    { 0x00A092, tile_pass_up_hv, "tile_pass_up_hv (table)", TILE_PASS_IGN },
    { 0x00A0C6, tile_pass_dn,    "tile_pass_dn (table)",    TILE_PASS_IGN },
    { 0x00A0CA, tile_pass_dn_h,  "tile_pass_dn_h (table)",  TILE_PASS_IGN },
    { 0x00A0CE, tile_pass_dn_v,  "tile_pass_dn_v (table)",  TILE_PASS_IGN },
    { 0x00A0D2, tile_pass_dn_hv, "tile_pass_dn_hv (table)", TILE_PASS_IGN },
    /* Y pass: the entries of the jump tables at $A0A6 and $A0E6, and the routines themselves */
    { 0x00A0A6, y_pass_up,    "y_pass_up (table)",    TILE_PASS_IGN },
    { 0x00A0AA, y_pass_up_h,  "y_pass_up_h (table)",  TILE_PASS_IGN },
    { 0x00A0AE, y_pass_up_v,  "y_pass_up_v (table)",  TILE_PASS_IGN },
    { 0x00A0B2, y_pass_up_hv, "y_pass_up_hv (table)", TILE_PASS_IGN },
    { 0x00A0E6, y_pass_dn,    "y_pass_dn (table)",    TILE_PASS_IGN },
    { 0x00A0EA, y_pass_dn_h,  "y_pass_dn_h (table)",  TILE_PASS_IGN },
    { 0x00A0EE, y_pass_dn_v,  "y_pass_dn_v (table)",  TILE_PASS_IGN },
    { 0x00A0F2, y_pass_dn_hv, "y_pass_dn_hv (table)", TILE_PASS_IGN },
    { 0x00B8F6, y_pass_up,    "y_pass_up",    TILE_PASS_IGN },
    { 0x00BBAC, y_pass_up_h,  "y_pass_up_h",  TILE_PASS_IGN },
    { 0x00BE64, y_pass_up_v,  "y_pass_up_v",  TILE_PASS_IGN },
    { 0x00C128, y_pass_up_hv, "y_pass_up_hv", TILE_PASS_IGN },
    { 0x00EA4E, y_pass_dn,    "y_pass_dn",    TILE_PASS_IGN },
    { 0x00ED00, y_pass_dn_h,  "y_pass_dn_h",  TILE_PASS_IGN },
    { 0x00EFB4, y_pass_dn_v,  "y_pass_dn_v",  TILE_PASS_IGN },
    { 0x00F274, y_pass_dn_hv, "y_pass_dn_hv", TILE_PASS_IGN },
    { 0x011E60, y_pass_frame, "y_pass_frame", TILE_PASS_IGN | PORT_IGN_STACK },
    /* the scaled variants: the upper halves of the four jump tables */
    { 0x00A096, tile_pass_up_s, "tile_pass_up scaled (table)", TILE_PASS_IGN },
    { 0x00A09A, tile_pass_up_h_s, "tile_pass_up_h scaled (table)", TILE_PASS_IGN },
    { 0x00A09E, tile_pass_up_v_s, "tile_pass_up_v scaled (table)", TILE_PASS_IGN },
    { 0x00A0A2, tile_pass_up_hv_s, "tile_pass_up_hv scaled (table)", TILE_PASS_IGN },
    { 0x00A0B6, y_pass_up_s, "y_pass_up scaled (table)", TILE_PASS_IGN },
    { 0x00A0BA, y_pass_up_h_s, "y_pass_up_h scaled (table)", TILE_PASS_IGN },
    { 0x00A0BE, y_pass_up_v_s, "y_pass_up_v scaled (table)", TILE_PASS_IGN },
    { 0x00A0C2, y_pass_up_hv_s, "y_pass_up_hv scaled (table)", TILE_PASS_IGN },
    { 0x00A0D6, tile_pass_dn_s, "tile_pass_dn scaled (table)", TILE_PASS_IGN },
    { 0x00A0DA, tile_pass_dn_h_s, "tile_pass_dn_h scaled (table)", TILE_PASS_IGN },
    { 0x00A0DE, tile_pass_dn_v_s, "tile_pass_dn_v scaled (table)", TILE_PASS_IGN },
    { 0x00A0E2, tile_pass_dn_hv_s, "tile_pass_dn_hv scaled (table)", TILE_PASS_IGN },
    { 0x00A0F6, y_pass_dn_s, "y_pass_dn scaled (table)", TILE_PASS_IGN },
    { 0x00A0FA, y_pass_dn_h_s, "y_pass_dn_h scaled (table)", TILE_PASS_IGN },
    { 0x00A0FE, y_pass_dn_v_s, "y_pass_dn_v scaled (table)", TILE_PASS_IGN },
    { 0x00A102, y_pass_dn_hv_s, "y_pass_dn_hv scaled (table)", TILE_PASS_IGN },
    { 0x0113EA, draw_sort,      "draw_sort",      PORT_IGN_FLAGS },
    { 0x00698C, pal_manage,     "pal_manage",     PORT_IGN_FLAGS },
    { 0x005978, pal_plain,      "pal_plain",      PORT_IGN_FLAGS },
    { 0x0059FE, pal_faded,      "pal_faded",      PORT_IGN_FLAGS },
    { 0x005EA0, pal_blend,      "pal_blend",      PORT_IGN_FLAGS },
    { 0x0062AE, pal_blend_faded, "pal_blend_faded", PORT_IGN_FLAGS },
    { 0x004C24, hit_enter,      "hit_enter",      PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x0049E8, hit_query,      "hit_query",      PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x011CFE, tile_pass_frame, "tile_pass_frame", TILE_PASS_IGN | PORT_IGN_STACK },   /* the passes leave other data registers */
    { 0x01448C, obj_move_collide, "obj_move_collide", PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x019E40, list_count_kinds, "list_count_kinds", PORT_IGN_FLAGS },
    { 0x01AC3C, obj_advance,    "obj_advance",    0 },
    { 0x03CF9A, text_put,       "text_put",       PORT_IGN_FLAGS },
    { 0x03D1B8, text_next,      "text_next",      PORT_IGN_FLAGS },
    { 0x03D244, text_string,    "text_string",    PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x008512, pal_copy,       "pal_copy",       PORT_IGN_FLAGS },
    { 0x00469C, hit_tick,       "hit_tick",       PORT_IGN_FLAGS },
    { 0x013CF8, platform_find_class, "platform_find_class", PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x0A8498, obj_two_points_tick, "obj_two_points_tick", PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x0145BC, obj_step,       "obj_step",       PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x013F82, platform_grid_enter, "platform_grid_enter", 0 },
    { 0x01945C, area_left,      "area_left",      PORT_IGN_FLAGS },
    /* background */
    { 0x0C6F9E, bg_scroll,      "bg_scroll",      PORT_IGN_FLAGS | PORT_IGN_STACK },
    { 0x0C714E, bg_load,        "bg_load",        PORT_IGN_FLAGS },
    { 0x0C70FC, bg_load_window, "bg_load_window", PORT_IGN_FLAGS },
    { 0x0C75EE, bg_place,       "bg_place",       PORT_IGN_FLAGS },
};

const PortGame port_mslugx = {
    "mslugx", 0xec135ed9,
    yield, (int)(sizeof yield / sizeof *yield),
    routines, (int)(sizeof routines / sizeof *routines),
    0x10008A, 2,                              /* -$7F76(A5), written at $3A42 */
    render_frame_start,
    probe,
};
