# Metal Slug X: port map

Working notes for the experimental port data in `src/port_mslugx.c`. Set `mslugx` (NGH 250); addresses are
68000 addresses in the P-ROM after the launcher's protection patch, whose first MiB has the hash `ec135ed9`.
Tools and the test run are the same as for Metal Slug 3 (`mslug3.md`); the test run uses `--aes`.

## Program structure

| Address | What | Evidence |
|---|---|---|
| `$0022AC` | vblank interrupt handler | vector `$64` |
| `$002322` | timer interrupt handler | vector `$68`; not checked whether it runs |
| `$0039B0` | main loop: adds to the counter at `$700C(A5)` (every 65th pass runs the cartridge's protection check, `$39BA`-`$3A34`) until the vblank handler sets bit 7 of `-$7F75(A5)`, then one logic tick from `$003A42` | idle addresses `$39B0`, `$39B6`, `$3A38`, `$3A3E` |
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

## Background

A background layer is a wrapping plane of 32 hardware sprites, each 16 pixels wide and up to 32 tiles tall:
512 x 512 pixels, of which the screen shows 320 x 224. The layers of the first scene use the sprites 1-136
(ranges such as 1-110, 7-119, 16-127, 24-136 for the 32 columns of different layers).

Layer (A0): `$00`-`$25` position data as in an object (`$1ABCC` works on it), `$26`/`$28` parallax factors with
fractions in `$2A`/`$2B`, `$2C` first sprite - 1 (negative = none), `$2E` map, `$32`/`$34` offset of the map,
`$36`/`$38` map column/row of the plane's window of 32 x 32 cells (`$3A`/`$3C` the previous ones), `$42` a
word per column (upper byte row shift, lower byte the sprite's height in tiles), `$82` flags (bit 0 on, bit 1
loads tiles when scrolling, bit 7 position changed), `$83` row offset, `$84`/`$86` screen position, `$88` a
long of cell data per cell. Map (A1): pointers to the tiles and to the cell data (0 = none, -1 = empty; bank
in bits 20-23), width and height in cells; 4 bytes per cell, stored in columns.

| Address | What | |
|---|---|---|
| `$0C75EE` | writes X and Y of the 32 sprites when the position changed | native: `bg_place` |
| `$0C714E` | loads a rectangle of the map into the plane: tiles to the sprites, cell data to `$88`; carry = loaded | native: `bg_load` |
| `$0C70FC` | the same, first cut to the plane's window; callers between `$0B58A6` and `$0BDF32` (single scenes) | native: `bg_load_window` |
| `$0C748E` | scroll: new window origin from the position; loads the columns/rows that entered the window (`$0C6BDE` sets their words at `$42`, then `$0C714E`) | |
| `$0C741A` | loads the whole window | |
| `$0C6F9E` | position times the parallax factors, then `$1AC3C` | |
| `$0C702A` | clears the cell table; `$0C703C` clears the tiles of the layer's sprites in the video RAM | |
| `$0C70BC` | tells whether a rectangle lies inside the window | |

Checked: 3,530 `bg_place`, 739 `bg_load` and 221 `bg_load_window` calls in the test run without a mismatch,
and the four save states of mission 2 (they also cover the cut on the left in `bg_load_window`). Not reached
by any run: maps marked empty (-1) and the other three cuts of `bg_load_window`.

### Wider view (experiment)

The plane is always loaded over its whole width: the window starts 64 pixels left of the picture and ends
128 pixels right of it (-64 to 448), and the scroll code loads every column that enters it. The game hides
the columns outside the picture itself: `$0C75EE` adds a column's word from `$42` - which holds the sprite's
height - to the Y word only for columns with -8 <= X < 312, so the others get height 0.

`NGL_BG_WIDE=1` (with `--port`) makes `bg_place` give all 32 columns their height. `NGL_WIDESHOT=file.ppm@frame`
then shows the background over all 512 pixels (start and helicopter of mission 1, the train of the demo):
continuous scenery from 64 pixels left to 128 pixels right of the picture, with the seam where the plane
wraps at X = 448. The game state (RAM hash per frame) is the same with and without the switch; only the video
RAM differs.

What a wider screen would still need:
- the video chip's limit of 96 sprites per line: with all columns shown the backgrounds alone take up to 32
  sprites per layer, and objects drop out on the chip (visible in the dumps). The host renderer draws the
  objects without that limit; the backgrounds would have to go there too, or the limit be lifted.
- objects: their visibility test (`$3F64(A5)`, called by `piece_queue`) and the on-screen tests of the tile and
  Y pass cut at the 320 pixels. Not looked at: where the game logic itself assumes the 320-pixel view (enemies
  appearing at the edge, the scroll limits).
- the view is not centred in the window (64 left, 128 right), so a symmetric wider picture needs the window
  origin moved (`$FFC0` in `$0C748E`/`$0C741A`) or stays within 64 pixels per side: 448 pixels.
- a wider picture in the launcher (frame buffer, presentation), and the text layer (HUD), which is 320 wide.

### Wide view (`--port-wide`)

A picture of 448 x 224 pixels: the 320 of the original and 64 more on each side, the widest symmetric view
that needs no change to what the game loads. Stages:

1. The wide picture in the launcher (frame buffer, screenshots, presentation with the pixels' shape kept).
2. The backgrounds in the margins. The video chip's sprite line is 512 pixels around, so what lies left and
   right of the picture is already computed and only has to be shown: the wide picture takes pixels -64 to -1
   and 320 to 383 of the line. With the option `bg_place` gives all 32 columns their height (as `NGL_BG_WIDE`),
   the chip's limit of 96 sprites per line is lifted, and the text layer's outermost columns are left out of
   the wide picture - the game fills them with black tiles to hide the edges, so the original shows only 304
   pixels of the planes. The host renderer draws its columns into the margins as well.
3. Objects in the margins. Nothing decides per object whether it is shown: the routine at `$3F64(A5)` that
   `piece_queue` asks is a plain `rts` unless a scene sets another (`$A02E`/`$A038`; no direct caller found).
   The cut is per column, in the tile pass and the Y pass: a column is written for -8 <= X < 312. With the
   option both passes take -72 <= X < 376.
4. The world's left edge. The camera starts a level with the picture's left edge at the world's pixel 0, so
   the left margin would show nothing (the backdrop colour). The first layer (`$10C72E`: full parallax, map at
   the origin) has the world's pixel 0 at screen X = `$84`; while that lies inside the left margin the view
   stays at the world's edge (`ngl_wide_shift`, 0 to 64: the view shows the chip's X from shift - 64 on) and
   the original picture moves left inside it. The planes are loaded up to X = 448, which is just enough for
   that. The text layer is drawn over the middle of the view, wherever the view is. Not done: the world's
   right edge, which would need the planes loaded further left (the window's origin moved), and layers with
   another parallax or a narrower map, whose own edges can still show.
5. The HUD at the edges. The rows 3-5 (score, arms and bombs | time | second player) and 28-29 (prisoners,
   credits) of the text layer are spread: what is left of column 18 goes to the left edge of the view, what
   is right of column 21 to the right edge, the time stays in the middle. A row is only spread while its
   columns 22-25 are empty, so a line of text that runs through stays whole. And only while the time is
   shown (the cell at column 18 of row 3 holds one of its digits: tiles `$800`-`$81F`, `$900`-`$91F`, palette
   5): every other screen that uses these rows - the "data load" box over the title, the soldier select - is
   left as the original has it. Seen in screenshots: in the game,
   the continue count, the soldier select (its credits go to the edges, the screen itself stays 320 wide),
   title and warning screen unchanged.
   Objects placed on the screen instead of in the world - the letters of "mission start", the continue count
   - have no parent (`$38(A6)` = 0; the world's objects have the camera object `$10E968`). `piece_queue` moves
   their pieces by the view's shift, so they stay in the middle of the view while it is held at the world's
   edge. Seen in mission 1's start.
   Those in the HUD's rows at the top (screen Y below 48: the soldiers to choose from when joining in) go to
   the edges with the HUD instead. Not seen in a test run yet.
6. The game logic that assumes the 320-pixel view: the players cannot walk into the margins, enemies appear
   and are removed at the old edges, the scroll limits. Not yet.

Checked:
- Stage 2 alone, standard run (4,000 frames, lifted code alone): RAM in every frame and the chip's own
  320-pixel picture are the same with and without the option; only the video RAM differs.
- With stage 3 the objects' columns take more sprites, so the sprite allocators differ. RAM compared at one
  frame each of three save states (600 to 900 frames after the state): 5 to 7 bytes
  differ, the allocators' words at `$3959(A5)` and stack residue at `$10F2BA`; everything else is the same.
- Looked at in screenshots of mission 1's start and of six save states from mission 2 to the final boss: the
  scenery continues into both margins, objects are drawn there (soldiers left of the old edge, the final
  boss's ship over the whole width).

Seen there, open:
- a layer that is a single screen-sized backdrop (the sky before the final boss) has nothing to load beyond
  its width and leaves part of the right margin black;
- objects still appear and are removed by the game's logic at the old edges (stage 6).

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
reached are marked with `PORT_UNTESTED` in the source and report their first use (later verified by save
states or by constructed inputs, see Open points; a new cell while on a slope turned out to be dead code).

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
| `$00A086` | tile pass: tiles, attributes, X, zoom | filled upwards | native (`tile_pass`) |
| `$00A0C6` | tile pass | filled downwards | native |
| `$00A0A6` | Y pass: Y position and height, called from `$011E60` in the vertical blank | upwards | native (`y_pass`) |
| `$00A0E6` | Y pass | downwards | native |

The eight routines of a table are: plain, mirrored horizontally, mirrored vertically, both, and the same four
scaled. A scaled piece (`$04` width scale, `$05` height scale, 255 = full size) gets narrower columns - the x
offsets and a running fraction times (scale + 1) / 256 - the chip's zoom values, a height rounded up, and the
unused tile slots of its sprites cleared. Checked: scaled plain and mirrored horizontally, in both directions
and both passes; scaled and mirrored vertically never ran in any test (compared with constructed inputs
instead, `PORT_PROBED`). Frames
alternate between the two sprite areas, so a frame's sprites are prepared while the previous frame is still
shown, and the Y pass switches over in the vertical blank. The eight unscaled routines of each pass are one
native routine with three switches; 116,289 calls of the tile pass and 116,227 of the Y pass checked, with the
sequence of video RAM writes compared. The Y pass also writes a column itself when the tile pass has not
prepared its sprite; the test run never needed that (marked `PORT_UNTESTED`).

Piece (12 bytes): `$00` x, `$02` y, `$04` scale (`$FFFF` = none), `$06` attributes and flip bits (bit 2 selects
the second allocator), `$08` shape. Shape address: bank number in bits 20-27; the routines switch the bank at
`$2FFFF0` and wait until the bank's last byte shows its number. Shape: header word (flip bits to toggle, number
of strips), per strip x offset, y offset and a word with the numbers of columns and of tiles per column, then
the tile numbers. One column is one hardware sprite of up to 16 tiles; columns off screen are skipped.
Allocator (`$3954(A5)` and `$395C(A5)`): `$00` start, `$02` end, `$04` next sprite upwards, `$06` downwards.

By the profile the native routines are now about 43 % of the work in the whole run and 55 % in the heaviest
stretch.

### Who draws what

Video RAM writes by the code that makes them, frames 1,900-3,400 of the test run (start of mission 1, about 295
writes per tick), measured with `NGL_VRAMPROF`:

| Sprites | Drawn by | What |
|---|---|---|
| 1-136 | `$0C7200`-`$0C79FF` (routine `$0C75EE` and its neighbours) | background: X and Y of its sprites every tick, tiles only when new columns scroll in |
| 137-195 | tile pass and Y pass, upwards | objects of every second frame |
| 325-380 | tile pass and Y pass, downwards | objects of the other frames |
| unused of both areas | `$0103A6`, `$010BC8` (Y writes) | hidden |
| text layer | `$03CF9A` | score, time, credits |

Nothing else was written there. The background has the lowest sprite numbers, so every object is in front of
every background sprite: a host renderer can draw the objects from the draw list on top of the background
that the video chip still draws, with the text layer above both. Whether later scenes put anything between
the two areas (sprites 196-324, the second allocator at `$395C(A5)`) is not known yet.

`$00698C` is not the background but the palette manager: 256 palette slots (16 bytes each at `-$1716(A5)`,
their colours in buffers of 32 bytes at `-$706(A5)`); a slot with bit 7 of `$0F` set is loaded from the bank ROM
(`$200000` + number * 32), through a fade (`$5978`, `$59FE`) or a blend of two palettes (`$5EA0`, `$62AE`).
Nearly all of its 7 % is the loop over the 256 slots.

Native as `pal_manage` (the fade step and the loop over the slots) and `pal_plain`, `pal_faded`, `pal_blend`,
`pal_blend_faded` (the four loaders: 15 colours each through the conversion table around `$224000`).

Hit boxes: `$004C24` (`hit_enter`) enters an object's boxes into one of two tables of 64 objects (a bit per
object for every 32-pixel column and row), `$0049E8` (`hit_query`) finds the objects of the other table that
share a column and a row with a box and has `$4762` test each. Both native; not reached by any run: the debug
display of the boxes and objects 32-63 of a table in `hit_query`.

`$011CFE` is native as `tile_pass_frame` (the wait for the Y pass falls back to the original code).

`$011CFE` drives the tile pass once per tick: it sorts the draw list (`$0113EA`, 6 %, native as `draw_sort`: two
counting passes over bytes 3 and 2 of the 4-byte entries) and calls the table for every piece. With these
two, the palette loaders, the hit boxes and the driver the native routines are about 63 % of the work in the
whole run by the profile's shares (not measured again; without the main loop's waiting work about 67 %). `$011E60` does the same for the Y pass in the vertical blank.

### Host renderer (`--port-render`)

`src/port_render.c` draws the objects on the host. The native Y pass hands every column it shows to the
renderer (sprite number, X, Y and height, attributes, tile numbers from the shape); `$011E60` as
`y_pass_frame` marks the start and end of a frame's list. The video chip emulation leaves out the sprites of
the list and tells, per pixel, which of its own sprites is there; the renderer draws the columns in between,
ordered by sprite number, under the text layer.

A sprite is only taken over while the video RAM holds exactly what the list says. Otherwise the chip keeps
it: scaled pieces (the renderer does not scale), sprites hidden since, and the first frames of a scene before the tile
pass has written the tiles (0.14 columns per frame in the test run).

The chip shows at most 96 sprites per line; the renderer shows all (`--port-render`) or applies the same limit
for comparison (`--port-render-limit`). Test run, untimed: 39 object columns per frame, up to 107 sprites on a
line, 1,108 lines in 80 frames above the limit. With the limit the picture is the chip's in all but 22 of
14,000 frames (single frames: one scene change, otherwise a few pixels of sparks at the top edge, not looked
into); the game state is the same in every frame. Without the untimed mode more single frames differ (131),
where a late Y pass changes sprites while the picture is being drawn.

The frames that still differ with the limit, looked into (4 in the test run now: 5194, 7798, 9621, 12225,
all in the attract mode's blueprint screens, each a single frame with identical frames before and after):
the page of the blueprint changes, and for one frame the chip shows the new page half built - the upper part
drawn, the lower part and the cursor missing - while the host renderer shows it whole. That is the split
described above: the tile pass ran out of its share of sprites for that frame, the Y pass writes the rest of
the columns in the next vertical blank, and the chip shows them a frame late. The renderer draws the frame's
whole list at once. So the difference is the game's own one-frame tearing on the chip, not an error of the
renderer; the comparison allows for it (fewer than 0.5 % of the frames).

Still to do (stage 5): scaled pieces in the host renderer (they stay with the chip); the two loops that walk
the draw list; the routines that hide unused sprites; the background (below), which is still the chip's.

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

## Measured: what is left to the 68000

`NGL_FNPROF=file@from-to` (translated code, `src/recomp_rt.c`) adds up the cycles of the translated code by
the address the dispatcher starts it at; native routines take no cycles. Test run, frames 1800-13990,
`--untimed`, without the main loop's waiting (`$39B0`-`$3A3E`):

| | 68000 cycles of work |
|---|---|
| translated code only | 1,604 million |
| with the 82 native routines (`--port`) | 465 million (29 %) |
| after `anim_run` really ran natively, and the rest of `y_pass_frame` and `move_collide` | 373 million (23 %) |

So 77 % of the work is native.

The first measurement showed `anim_run` as the largest part of the remainder, and the reason was a mistake:
its command numbers were off by two. The script's command bytes are multiples of 4 (offsets into the branch
table at `$42C0`): `$00` frame, `$04` piece, `$08` jump, `$0C` conditional jump, `$10` piece chosen by an
object byte, `$14` call, `$18`/`$1C`/`$20` set a byte/word/long of the object, `$24` count down, `$28` end,
`$2C` jump table, `$30` sound. The native routine compared with 2, 6 and `$2A`, never matched, and handed
every call to the original code - which is why the checker never complained. It is fixed and now checked for
real; a command the native code does not know is logged once. The lesson for the checker: a native routine
that always falls back passes every check, so the cycle profile is the test that it does any work. In the
last profile no native routine has 68000 code of its own range left running.

Also native now: the loop of `y_pass_frame` and the end of `move_collide`. What they call out to stays
original: the routines of command `$14`, `$12E64`, and `$103A6`/`$10BC8`, which hide the left-over sprites.
`$013776` (the ground steps in turn) is only called from inside `move_collide`, whose native version does
that itself, so it needs no native routine.

A further batch from the top of the remainder: `pal_copy` (`$008512`, the palette copy in the vertical
blank), `bg_scroll` (`$0C6F9E`, parallax), `hit_tick` (`$00469C`, swaps and clears the hit box tables once per
tick), `platform_find_class` (`$013CF8`), `platform_grid_enter` (`$013F82`), `obj_step` (`$0145BC`), `area_left`
(`$01945C`) and `obj_two_points_tick` (`$0A8498`, the tick of one kind of object - `$0A83CA` in the map is
its code). With them (90 native routines):

| | 68000 cycles of work |
|---|---|
| translated code only | 1,604 million |
| 90 native routines | 304 million (19 %) |

So 81 % of the work is native. Not ported on purpose: `$004234` (the loop over the objects: four
instructions per object that never return, the objects leave it by switching the stack) and `$01AAC2` (clears
the video RAM, four times in the run). Paths of this batch no run has reached: the cuts and the fifth byte
in `platform_grid_enter`, a found class in `platform_find_class`, an object in the air, ground class `$0D`
and a wall on the other side in `obj_step`, an area relative to an object and vertical mirroring in
`area_left`.

`tools/port_test.py` now fails a run that ends with an exit code (a native routine that fell back to its
own address crashed the launcher without any check reporting it).

Shape of the remaining 19 % (profile with the 90 native routines; shares of the remainder): the largest
routine is 3.8 %, 26 routines are at 1 % or more, 58 at 0.5 % or more. The 10 largest make up 22 %, the 20
largest 36 %, 40: 54 %, 80: 72 %, 160: 88 %. Largest that can be ported: `$004ED2` 2.4 %, `$0022AC` (vertical
blank handler) 2.4 %, `$0C135C` 2.0 %, `$0C7CA6` 2.0 %, `$0182BC` 1.8 %, `$0C81C0` 1.7 %, `$0040AC`, `$0036CC`,
`$03CB3A` 1.5 % each, `$0C748E` (background scroll), `$01444A`, `$0C0FEA` 1.4 % each.

## Lifted code: every routine native, in 68000 design

The goal is to need no 68000 execution at all, so that features can be built on the game's code; a clean
redesign comes after. First step: every routine as a native routine that keeps the 68000's design - its
registers, flags and memory layout - like the hand-written ones. That cannot be done by hand (4,809 routines,
897 of them run in the test run), so a converter does it.

`tools/port_lift.py <work dir> --game mslugx` reads the translator's C code for the first MiB (`gen/m0`) and writes it again
without the 68000's time: the cycle counting and the event check after every instruction go, the routine
itself stays. A check remains at every taken branch; it counts a budget down, so a loop that waits for time
hands back instead of running for ever. Result: `lift/*.c` and `lift.so` in the work folder (derived from the
game, stays local): 39,148 pieces of code, 200,319 instructions.

`--port-lift lift.so` (with `--recomp game.so`) loads it. In the untimed mode's work phase the dispatcher
then runs lifted routines one after the other - and the hand-written native routines where there is one -
until the program reaches code that is not lifted: a wait loop, the BIOS, the bank ROM, RAM.
Calls that native routines make into the game's code use the lifted routines too. A status register write
ends the run, so interrupts are taken where the 68000 takes them.

To compare the two, the work phase got an exact form, `--untimed-exact`: it advances in single steps with
the time standing still and stops at the first instruction of a wait loop (the old form samples every 512
cycles and gives up after 8 frames of work, which depends on how fast the code is). `--port-lift` implies it.

Checked: game state (RAM and video RAM hash) and picture are identical in every frame between
`--untimed-exact --port` and `--port-lift`, over the 14,000 frames of the test run and 6,000 frames from each
of the four save states of mission 2. No lifted routine ran out of its budget. `tools/port_test.py` runs this
comparison when `lift.so` lies beside the game library.

| | 68000 cycles of work (test run) |
|---|---|
| translated code only | 1,604 million |
| 90 hand-written native routines | 303 million (19 %) |
| plus lifted code | 15 million (0.9 %) |
| plus handler and main loop lifted | 52 thousand (bank ROM only) |

The vertical blank handler and the main loop were the 15 million: the handler because it started while the
time passed, the main loop because a routine that holds a wait loop was left out as a whole. Both are lifted
now:

- `port_lift.py --game mslugx` takes the port's list of wait loop instructions (`yield` in `port_mslugx.c`)
  and makes the routines hand back on arriving at one (`WAIT(addr)` in the code). No routine is left out
  any more; the main loop runs lifted from one wait to the next.
- The work phase of `--untimed-exact` no longer starts at the end of the scanline but at once: the dispatcher
  asks before every dispatch of the timed run (`recomp_work_hook`), so the timed run only ever executes
  wait loops. The interrupt the program waits for is taken there, and its handler is the first thing the
  work phase runs.
- A write to the sound latch carries its place in the line. Translated code counted the instruction's
  cycles into it, lifted code cannot, and the sound CPU's RAM differed between the two (game state and
  picture did not). The place in the line now stands still for the whole work phase, for both.

At that point the translated code that still ran with `--port-lift` was the wait loops themselves
(`$0039B0`-`$003A3E`: all the time the 68000 has left, 2,471 million cycles) and 52 thousand cycles in the
bank ROM. The next steps took the 68000's clock and the translation out altogether.

### No loop waits by the clock

How often a wait loop spins on the hardware depends on the 68000's speed, so a program without the 68000's
time needs a rule. `--untimed-exact` now has one, the same for translated and lifted code (`exact_work` in
`main.c`). The program only works and sleeps:

- work: step by step, the time standing still, until the program arrives at a wait loop;
- sleep: no instruction runs while the time passes, until an interrupt is taken (its handler is work) or the
  next frame starts (so that a loop that waits for something else - the sound CPU's answer - cannot sleep for
  ever);
- then the loop is passed once: its instructions run as work, and the program either leaves the loop or comes
  back to an instruction it has passed since it woke, where it sleeps again.

Lifted routines hand back at a wait loop instruction (`WAIT`) and carry out exactly one when they are entered
with `ngl_lift_pass` set. The main wait loop (`$39B0`) does not stir a random number, as these notes said
before: every 65th pass it runs the cartridge's protection check and counts `$700A(A5)` on. With the rule it
makes two passes a frame instead of about 3,000; the check still runs, about twice a second. `$2622`, a
branch to itself where the start-up ends and the interrupts take over, joined the list of wait loops.
The work phase starts with the first instruction (the start-up is work too), so there is no timed run at all.

### All modules, and the lifted code alone

`port_lift.py` lifts every module of the translation: the first MiB, the four bank ROMs and the 95 pieces of
code the game copies into its RAM (100 modules, 41,460 routines, 220,297 instructions). The library carries
the translation's own module list and entry tables (`ngl_modules`) with the lifted routines in them. Above
the first MiB an address does not say which routine it is (the banks share a window, RAM is written), so
with `--port-lift` the launcher finds the lifted routine through the translated one that is there right now.

`--port-only lift.so` loads the lifted library in place of the translation: the same runtime (bank tables,
RAM modules by their bytes), every routine a lifted one, no `game.so`. The launcher counts the instructions
the 68000 interpreter executes and prints the number at the end. Seven of the save states still reached
addresses the translation had never seen (8 to 297 instructions); the translator's learn step
(`--learn <work dir>` while playing, then `recomp_ngcd.py --learn`) added them. Since then: 0 instructions on
the test run and all twenty-four save states.

Checks 5 and 7 of `tools/port_test.py`: game state (RAM, video RAM and the sound CPU's RAM) and picture are
identical in every frame between `--untimed-exact --port` (translated code), `--port-lift` and
`--port-only`, and the interpreter's count is 0.

### Calls as C calls

A call of a routine in the first MiB is a C call of that routine's function (`CALL_FN`, `CALL_ABS_FN`,
`CALL_REL_FN`; 20,902 calls), and a call of a routine with a hand-written native version calls
`port_dispatch` (`CALL_NATIVE`...). When the program is back at the instruction after the call, the caller
goes on. Anything else - a wait loop, a status register write, a STOP, a return to somewhere else, a native
routine that is switched off in a check run - goes back to the dispatcher, which continues from the 68000's
state as before. That is the same program because nothing of the 68000's state lives in C variables across
instructions: going on after the call and being entered again at that address are the same thing. The
library lists the addresses it took to have a native routine; the launcher refuses it if the port has got
another one since (lift again). Calls into the bank ROMs, into RAM and through registers stay the
dispatcher's.

### Without the interpreter

`cmake -DNGL_NO_INTERPRETER=ON` builds the launcher without Musashi. `src/m68k_none.c` stands in for its
interface: it keeps the registers in Musashi's own structure, because the BIOS replacement and the save
states read and write the CPU through that interface (so states of both builds load in both), does the
reset, and counts instead of executing. That build has no 68000 instruction handler in it (the normal one
has 1,967) and runs `--port-only` with the same result in every frame as the normal build: test run and four
save states compared.

Check 8 of `tools/port_test.py` (`--no-interpreter <build folder>`) runs it beside the normal build. The whole
test set with it: fifteen results per run, all passing on the test run and the twenty-four save states, with
the calls as C calls.

What that build cannot do: run a game without lifted code, the interpreter comparisons (check 1 of the
test), and code that has no lifted routine - it says so and goes on without executing it.

The lifted code is written in a readable form: one statement per line, the registers as `D0`-`A7`, writes to
a register's lower word or byte as `SET_W`/`SET_B`, hexadecimal offsets, the instruction as a comment on its
label, and the ways a routine is entered and left as macros (`ENTRY`, `CALL`, `CALL_ABS`, `CALL_FN`, `WAIT`, `RETURN`, `BRANCH`,
`CONTINUE_AT` in `lift_common.h`); calls of hand-written native routines carry their names. A temporary
that is used once, in the next statement, is folded into it when it stays the first thing the statement
evaluates, so most instructions are one line: `D0 = ng_add32(ng_r32(A0 + 0x14), D0);`.

That this form is the same program is proven, not assumed: `port_lift.py --verify` also builds the plain
form (the translator's text with only the time taken out) and compares the object files byte by byte. All
800 (eight per module, 100 modules) are identical. The compiler writes a helper function it did not inline
where the file first uses it, and the readable form can use two helpers in another order than the plain one;
the header names them all once in a fixed order, which takes that out of the comparison. Two things were tried and left out because they did not pass that test, although the
code they compile to is equivalent: folding two register reads in another order than they were read, and
folding into `SET_W`/`SET_B`.

Limits:
- The lifted routines are still the translator's output, instruction by instruction, with the 68000's
  flags computed everywhere. They read like annotated assembly, not like source; a routine a feature has to
  change is rewritten by hand, as before.
- They still return to a dispatcher at every call and return; they do not call each other as C functions yet.
- Only code the translator has seen is lifted: what ran in its training runs. Other code falls back to the
  interpreter as before. More play (save states of all missions) extends both.
- The bank ROM (modules m1 and up) is not lifted; in the test run it holds 0.1 % of the work at most.

## Open points

- `$0038EC` (6 % in the profile) is the main loop: its share is the work it does while waiting (`$39BA`), which
  the untimed mode leaves out. Not a candidate.
- What is left is a long tail: no routine above about 0.5 % of the work. Native from it so far: `obj_move_collide` (`$01448C`), `list_count_kinds` (`$019E40`),
  `obj_advance` (`$01AC3C`), and the text layer: `text_put` (`$03CF9A`), `text_next` (`$03D1B8`, with the
  backslash commands n, c, p, l), `text_string` (`$03D244`). Not reached by any run: the position command and
  an address outside the layer in the text (compared with constructed inputs), bit 7 of the contact
  bits in `obj_move_collide`.
- Next by work: `$008512` (palette copy in the vertical blank), `$0C6F9E`, `$00469C`, `$0145BC`, `$013CF8`,
  `$004ED2`, `$0C7CA6`, `$013F82`, `$01945C`; the other animation commands; the rest of the background
  (`$0C748E`, `$0C6BDE`); `$4762` (the box test `hit_query` calls).
- The main wait loop counts at `$700C(A5)` and runs the cartridge's protection check on every 65th pass; in
  `--untimed-exact` it makes two passes a frame (see "No loop waits by the clock"). Followed up what else
  depends on the two counters: nothing. Every instruction of the lifted code that touches `$700A(A5)` or
  `$700C(A5)` belongs to a copy of that same check - 461 copies of the block (count, on the carry compare a bit
  of the table at `$DEDD2` with the protection chip's answer, count `$700A` on) are spread through the
  program's routines - or to the start-up code at `$3B7C`-`$3C5A` that sets the chip up. No game logic reads
  them. The rule only changes which of the copies happens to run the check; a failed check is the only way
  they act on the game (`$35A0`).
- Test coverage: the test run (start of mission 1, the attract demos) and twenty-four save states in arcade
  mode (`tools/port_test.py --state slot.state --mvs`, 6,000 frames each): four of mission 2, five of mission
  3, four of mission 4, six of mission 5 and five of mission 6 (the last one). All checks (nine with the constructed inputs below) pass on all twenty-five runs. The states of
  missions 3 to 6 reached sixteen paths of native routines no run had covered before; the checker found them
  right, and their markers are gone. Every mission has states now; what they miss is what lies between them (of mission 1, only the
  start).
- The auto player (`NGL_AUTOPLAY`) only walks right and fires ahead; it reaches the boss of mission 1 and stays
  there. `NGL_AUTOPLAY2=1` adds a second pattern (half of every 20 seconds it fires upwards while moving left,
  then right, with more grenades). With it and the arcade mode's continues a run from power-on beats mission
  1 and 2 and reaches the tower of mission 3 after 60,000 frames (where it stays: the tower has to be climbed),
  and a run from the save state at the last boss beats it, shows the ending and the credits (about 24,000
  frames in) and starts over. Both ran with the lifted code alone, 0 instructions interpreted. They are the
  way to cover mission 1 and the ending in the test without more save states:
  `NGL_AUTOPLAY2=1 tools/port_test.py set.zip game.so --mvs --frames 60000` from power-on, and the same with
  `--state` of the last boss. Both pass all fifteen results (7.2 and 8.0 million native routine calls checked
  without a mismatch; the host renderer's picture differs from the chip's in 43 and 40 of 60,000 frames).
  Three paths that only constructed inputs had reached came up in these real runs and were checked there: a
  ground class `$38` in the vertical step, a state without an animation script (ending), and the position
  command in a text (credits). Their markers are gone: 24 `PORT_PROBED` and the 4 dead `PORT_UNTESTED` remain.
- Constructed inputs (`--port-probe`, check 6 of `tools/port_test.py`) for the paths no run reaches. The game
  runs the original code; at every call of a routine that has a native version, the game's `probe` function
  (end of `port_mslugx.c`) turns the state of the call into an input that takes such a path - a register or a
  RAM byte changed, a text or a map header built below the stack, positions and movements drawn at random, a
  mirrored routine run on the input of its sibling. Native routine and original run from it and are compared
  like in the checker, then the state of the real call comes back. Over the twenty-five runs: 17.6 million
  comparisons, no mismatch left, 26 of the 30 open paths reached (now `PORT_PROBED`: compared, but with inputs
  the game may never produce). Two errors of the native code came out, both where the original raises trap
  15: `text_string` gave up at an address past the text layer where the original goes on after the trap, and
  `platform_register` entered the trap for a slot number above 7 without the flags of the test before it
  (they end up on the stack). The last four paths - a new cell on a slope or at its end, in both ground steps
  - are dead code: the distance `$12AD4` / `$12CBA` return always ends inside the 8 pixel cell the position
  is in (read from the code; 2.6 million random steps never got there either). They keep `PORT_UNTESTED`.
  An input whose original mostly does not return (the slot number above 7 in arcade mode: the trap, then
  writes past the slot table) is given up after a few tries; `recomp_run_until_return` had no limit for code
  that stays in the interpreter and now has one.
- Save states held addresses of the process that saved them (the interpreter's context is stored as a block,
  with its table and callback pointers). Loading one crashed as soon as the interpreter ran an instruction:
  always in an interpreter run, and in a translated run at the first code the translation does not cover.
  `savestate.c` now sets those pointers again after loading; states load in the interpreter, and the test
  compares translated code and interpreter from a state too.
- `platform_grid_enter` left the 68000's flags to chance; two of the later states showed it through
  `platform_register` (X flag). It computes them now and is checked with flags.
