# Metal Slug X: port map

Working notes for the experimental port data in `src/port_mslugx.c`. Set `mslugx` (NGH 250); addresses are
68000 addresses in the P-ROM after the launcher's protection patch, whose first MiB has the hash `ec135ed9`.
Tools and the test run are the same as for Metal Slug 3 (`mslug3.md`); the test run uses `--aes`.

## Program structure

| Address | What | Evidence |
|---|---|---|
| `$0022AC` | vblank interrupt handler | vector `$64` |
| `$002322` | timer interrupt handler | vector `$68`; not checked whether it runs |
| `$0039B0` | main loop: stirs the random number at `$700C(A5)` until the vblank handler sets bit 7 of `-$7F75(A5)`, then one logic tick from `$003A42` | idle addresses `$39B0`, `$39B6`, `$3A38`, `$3A3E` |
| `$001B4C`, `$001B8C` | sound commands with handshake over `$320000`, with a time limit | disassembly |
| `$003BB0` | sends data bit by bit through `(A4)`, several frames of work | disassembly; untimed mode falls back to the clock there |
| `$10091C` | routine in work RAM that waits for the vblank handler | disassembly of a RAM dump |

Same structure as Metal Slug 3: 30 logic ticks per second, counted in vblanks.

## Variables (A5 = `$108000`)

| Address | A5 offset | What |
|---|---|---|
| `$10F009` | `$7009` | vblank counter, cleared at the start of a tick |
| `$10008A` | `-$7F76` | vblanks the last tick took: 2 normally, 3 or more is slowdown |
| `$10008B` | `-$7F75` | bit 7: the vblank handler asks for the next tick |
| `$10F00C`, `$10F00A` | `$700C`, `$700A` | random number state, stirred while waiting |

## Slowdown

Share of frames that belong to a tick of more than 2 vblanks, frames 1,800-14,000 of the test run:

| Mode | Slowed frames | Longest tick |
|---|---|---|
| as on the hardware | 21.4 % | 10 vblanks |
| `--untimed` | 0.00 % | 2 |

## Routines by work

From `tools/port_map.py`; "Work" is the share of the 68000 cycles outside the main wait loop, for the whole
test run and for its heaviest stretch (frames 9,800-10,800). `$00A086` is object code behind jump tables, not
split yet; `$0038EC` contains the work the main loop does while it waits.

Routines found in the first MiB: 4809 (from 200319 listed instructions; 4580 indirect calls not followed).
Routines executed in the profiles: 908.
Profile whole-run: 0.0% of the work outside these routines (bank window, RAM).
Profile heavy-scene: 0.0% of the work outside these routines (bank window, RAM).

| Routine | Name | Instr. | Callers | Calls | Work whole-run | Work heavy-scene |
|---|---|---|---|---|---|---|
| `$00A086` |  | 10918 | 0 | 33250 | 15.8 % | 15.8 % |
| `$00698C` |  | 1793 | 3 | 5592 | 7.2 % | 4.3 % |
| `$0113EA` |  | 1120 | 0 | 5479 | 6.2 % | 4.8 % |
| `$0038EC` |  | 148 | 0 | 4 | 6.0 % | 2.7 % |
| `$013968` |  | 191 | 11 | 44358 | 4.2 % | 6.8 % |
| `$012938` | ground_probe (native) | 62 | 18 | 194046 | 3.5 % | 5.4 % |
| `$01ABCC` | obj_world_pos (native) | 35 | 6 | 171075 | 3.4 % | 4.0 % |
| `$004364` |  | 59 | 2 | 129805 | 3.3 % | 3.3 % |
| `$00427E` |  | 78 | 2 | 111099 | 3.2 % | 3.1 % |
| `$0059FE` |  | 536 | 1 | 9737 | 2.3 % | 0.0 % |
| `$0140C4` |  | 135 | 37 | 3397 | 2.1 % | 3.3 % |
| `$01382A` |  | 41 | 10 | 134086 | 1.9 % | 2.5 % |
| `$00A03E` |  | 22 | 4 | 111809 | 1.9 % | 1.9 % |
| `$013214` |  | 250 | 1 | 67637 | 1.5 % | 2.4 % |
| `$004C24` |  | 136 | 355 | 20550 | 1.5 % | 0.9 % |
| `$011E60` |  | 125 | 1 | 5592 | 1.4 % | 1.4 % |
| `$011CFE` |  | 98 | 1 | 5592 | 1.4 % | 1.4 % |
| `$0C79FE` | terrain_cell (native) | 12 | 1 | 186507 | 1.2 % | 2.0 % |
| `$01AC4C` | obj_distance (native) | 23 | 18 | 98682 | 1.2 % | 1.8 % |
| `$013776` |  | 53 | 1 | 50516 | 1.1 % | 1.6 % |
| `$03CF9A` |  | 13 | 3 | 144129 | 1.1 % | 0.6 % |
| `$01448C` |  | 53 | 2 | 32502 | 1.0 % | 1.2 % |
| `$0049E8` |  | 159 | 298 | 14023 | 1.0 % | 1.7 % |
| `$0A83CA` |  | 93 | 0 | 0 | 0.9 % | 0.0 % |
| `$0C75EE` |  | 406 | 4 | 22368 | 0.8 % | 0.6 % |
| `$01351A` |  | 198 | 1 | 33807 | 0.7 % | 1.4 % |
| `$008512` |  | 1400 | 1 | 12140 | 0.7 % | 0.3 % |
| `$004234` |  | 11 | 0 | 4 | 0.7 % | 0.7 % |
| `$019E40` |  | 18 | 2 | 4167 | 0.6 % | 0.7 % |
| `$0C6F9E` |  | 32 | 8 | 16712 | 0.6 % | 0.4 % |

These 30 routines: 78.3 % of the work in whole-run.

## Native routines so far

Every call of every native routine matched the original in the test run (`--port-check`). A routine called from
inside another native routine is checked through that one, so the direct counts fell when `move_collide` was
added; each was checked directly before that.

| Address | Name | What it does |
|---|---|---|
| `$0C79FE` | `terrain_cell` | byte of the terrain map for a pixel position |
| `$012938` | `ground_probe` | slope class of the ground under an object |
| `$01ABCC` | `obj_world_pos` | object position plus the position of the object it is attached to |
| `$01AC4C` | `obj_distance` | offset and extent between two objects |
| `$01382A` | `platform_next` | next platform object in vertical reach (list at `$406A(A5)`, then `$1424C`) |
| `$013968` | `move_collide` | moves an object by D2/D3 and collides with limits, ground and platforms; 44,552 calls checked |
| `$013214` | `ground_step_h` | one horizontal step of at most 8 pixels over the ground, slopes included |
| `$01351A` | `ground_step_v` | the same vertically |
| `$014160` | `platform_search_begin` | box of a movement and the mask of platform slots that may touch it |
| `$01424C` | `platform_search_next` | next platform slot of the mask whose box overlaps |
| `$0140C4` | `platform_register` | an object enters its platform slot (finding a free slot is still original code) |
| `$00427E` | `anim_run` | runs an object's animation script: frame timing, pieces, end; 114,618 calls checked |
| `$004364` | `anim_piece` | script command "piece": position, flip and palette of one sprite piece |
| `$00A03E` | `piece_queue` | puts a sprite piece into the frame's draw list |

Inside `move_collide`, as plain C functions: `move_clamp` (`$0138A0`) and `move_over_ground` (`$013776`). Still
original code, called from these routines: `$01381C`/`$014160` (start of the platform list), `$01424C` (rest of
the platform search), `$012AD4` and `$012CBA` (distance to the end of a slope), `$0129EC` (selects the routine of
a ground class), `$012EE2` and `$013204` (move the object at the end of a slope), `$01431A` (ground probe for
other objects), and the end of `move_collide` from `$013B92`.

The ground steps are checked through `move_collide` (44,552 calls). Paths in them that the test run never
reached are marked with `PORT_UNTESTED` in the source and report their first use: ground class `$38` and the
step after it, a new cell while on a slope, a slope class without ground, a step without movement.

By the profile the native routines are about 28 % of the work in the whole run and 40 % in the heaviest
stretch.

Animation scripts are byte code, mostly in the bank ROM: command 2 = end of frame with its duration, 6 = sprite
piece (7 bytes), `$2A` = end; the other ten commands (`$0A`-`$32`) are still original code and are reached
through `port_tail`. Animation state (A0): `$00` script pointer, `$04` time left, `$06` speed. Object fields used
by it: `$12` flip bits, `$16` palette, `$19` four alternative palettes, `$1E` priority, `$3C/$40` screen position,
`$4D` half pixel bits, `$5F` bit 3 blinking, `$17` a counter. The draw list of a frame: pieces of 12 bytes
stacked down from `$1004` of the buffer at `$1948(A5)` or `$294E(A5)`, sorted through the pointer list at `$400`.

## Sprite drawing

A frame's draw list becomes hardware sprites in two passes over its pieces, through four jump tables of five
routines each:

| Table | Pass | Sprite area | State |
|---|---|---|---|
| `$00A086` | tile pass: tiles, attributes, X, full zoom | filled upwards | native (`tile_pass`), scaled variant original |
| `$00A0C6` | tile pass | filled downwards | native, scaled variant original |
| `$00A0A6` | Y pass: Y position and height, called from `$011E60` in the vertical blank | upwards | original |
| `$00A0E6` | Y pass | downwards | original |

The five routines of a table are: plain, mirrored horizontally, mirrored vertically, both, scaled. Frames
alternate between the two sprite areas, so a frame's sprites are prepared while the previous frame is still
shown, and the Y pass switches over in the vertical blank. The eight unscaled tile pass routines are one
native routine with three switches; 116,289 calls checked, with the sequence of video RAM writes compared.

Piece (12 bytes): `$00` x, `$02` y, `$04` scale (`$FFFF` = none), `$06` attributes and flip bits (bit 2 selects
the second allocator), `$08` shape. Shape address: bank number in bits 20-27; the routines switch the bank at
`$2FFFF0` and wait until the bank's last byte shows its number. Shape: header word (flip bits to toggle, number
of strips), per strip x offset, y offset and a word with the numbers of columns and of tiles per column, then
the tile numbers. One column is one hardware sprite of up to 16 tiles; columns off screen are skipped.
Allocator (`$3954(A5)` and `$395C(A5)`): `$00` start, `$02` end, `$04` next sprite upwards, `$06` downwards.

By the profile the native routines are now about 37 % of the work in the whole run and 49 % in the heaviest
stretch.

Still to do for a host renderer (stage 5): the Y pass (about 6 % of the work), the scaled variants, the
routines that hide unused sprites (`$0103A6`, `$010BC8`), and the background, which does not go through the
draw list (*guess*: `$00698C`, 7 %).

Object layout seen so far (16.16 fixed point): `$00/$04` own position, `$10` parent object, `$14/$18` world
position, `$1C/$20` world position of the previous frame, `$24` frame stamp, `$25` carry flags, `$2E` shape
(`$04` data, `$0C` rows, `$10`, `$14` row range), `$34` and `$18` vertical placement of the shape. The two objects
at `$10C72E` and `$10D7B6` use the terrain map and head the platform list (*guess*: players 1 and 2, or their
vehicles).

Movement variables (offsets from A5): `$4012` result flags (bit 7 blocked, bit 9, bit 3), `$4016` ground class
under the start, `$4024`-`$4027` cut at the right/left/lower/upper limit, `$4028` step remainder, `$402C`
start position, `$4034`-`$4040` position and movement before a platform, `$4044`-`$404C` first platform that
changed the movement, `$4050` platform just handled, `$405C`/`$4060`/`$4064` best support (height, object,
ground class), `$401C`-`$4022` limits, `$69CC` vertical offset.

## Open points

- Next candidates by work: `$00698C` (7 %) and `$0113EA` (6 %), both large; the other animation commands.
- The main wait loop stirs the random number, so untimed mode draws other random numbers than the hardware.
- The test run only covers the start of mission 1 and the attract demos.
