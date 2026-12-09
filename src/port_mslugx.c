/* Metal Slug X (set mslugx, NGH 250): port data. Addresses are 68000 addresses in the P-ROM; A5 is the game's
 * variable base $108000. Same engine family as Metal Slug 3 (port_mslug3.c), other addresses. */
#include "port.h"

/* Loops in which the game waits for time to pass (every instruction of each loop):
 *   $39B0  main loop: stirs the random number at $700C(A5) until the vblank handler sets bit 7 of -$7F75(A5),
 *          then one logic tick from $3A42 (30 logic ticks per second). Now and then the loop does a little work
 *          at $39BA-$3A34 on the way.
 *   $1B4C, $1B8C  sound commands with handshake: poll the Z80's reply at $320000 with a time limit
 *   $10091C routine the game copies into work RAM: sets $7E8C(A5) and waits until the vblank handler clears it */
static const uint32_t yield[] = {
    0x39B0, 0x39B6, 0x3A38, 0x3A3E,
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

static const PortRoutine routines[] = {
    { 0x0C79FE, terrain_cell,  "terrain_cell",  0 },
    { 0x01AC4C, obj_distance,  "obj_distance",  0 },
    { 0x01ABCC, obj_world_pos, "obj_world_pos", 0 },
    { 0x012938, ground_probe,  "ground_probe",  0 },
};

const PortGame port_mslugx = {
    "mslugx", 0xec135ed9,
    yield, (int)(sizeof yield / sizeof *yield),
    routines, (int)(sizeof routines / sizeof *routines),
    0x10008A, 2,                              /* -$7F76(A5), written at $3A42 */
};
