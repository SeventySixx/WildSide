# WildSide level format (`.wsl`), version 1

The engine's own level file. The engine knows nothing about any original game layout: converters in `tools/` produce this
format, and tests build it from invented data. All integers are **little-endian**.

```
file  = "WSLV" u16 version (= 1) u16 reserved (= 0) chunk*
chunk = 4 char id, u32 payload size, payload
```

Unknown chunk ids are skipped. Every chunk below appears once and is required, except `PHYS`, `TRIG`, `NEXT`, `EXIT` and `ENMY`.

| Id | Payload |
|---|---|
| `INFO` | u16 width, u16 height (in 16x16 blocks, 1..1024); i16 start x, start y, goal x, goal y (pixels) |
| `PALT` | 64 x (u8 r, u8 g, u8 b): 4 lines of 16 colours; entry 0 is the backdrop |
| `TILE` | u16 count (1..2048); count x 64 bytes: 8x8 pixels, row-major, values 0..15, 0 = transparent |
| `BLCK` | u16 count (1..65535); count x 4 u16 cells: top-left, top-right, bottom-left, bottom-right |
| `MAPB` | width x height u16 block indices, row-major |
| `COLL` | width x height u8 collision shapes, row-major |
| `HURT` | optional: u32 count; count x u32 map index, strictly increasing: solid cells that hurt the player on contact (collision class 7) |
| `SPWN` | u16 count; count x (u8 kind, u8 hits (bits 0-5: extra hits needed; bits 6-7: pace 0..2), i16 x, i16 y, u8 mode (0 once, 1 comes back after 360 frames, 2..5 generator: one every (mode - 1) x 240 frames, up to 3 alive)): enemy spawn points (pixels) |
| `PHYS` | optional, 24 x u32: walk max, walk accel, walk decel, turn decel rightwards, turn decel, run max, run accel, air accel, air max, air friction, air overspeed decel, gravity, gravity while rising with jump held, max fall, jump unit (all 16.16 per frame; take-off speed = unit x (256 + |vx| x 16)), half width, height (pixels), then crouch half width, crouch height, crawl max, crawl accel, crawl overspeed decel, crawl friction, crawl turn decel. Without it the engine uses its own defaults |
| `SLID` | optional: 5 x u16 block, a bumped slider: four pictures of it turning, then its face |
| `TRIG` | optional: u16 used block, u16 block of a two-hit prize after its first hit, u16 count; count x 12 bytes: u32 cell (map index, strictly increasing), u8 kind (ws::Block: 0 plain, 1 breakable, 2 prize, 3 rubber, 4 ice, 5 riser, 6 grower, 7 slider, 8 crumbling, 9 spiked, 10 countdown), u8 content of a prize (0..15), u16 revealed block, u16 block left when broken, u8 its collision shape, u8 flags (bit 0: a prize needs two hits). A hidden cell (shape 4) shows the revealed block once hit from below |
| `NEXT` | optional: u16 number of the next level (file `level_%02x.wsl` in the same folder). Without it there is no goal |
| `EXIT` | optional: u16 count; count x 10 bytes: u32 cell (map index), u16 destination level, i16 x, i16 y (arrival, pixels). Standing on such a solid cell for 90 frames leaves the level |
| `BGND` | optional: u16 width, u16 height (8x8 cells); width x height u16 cells as in `BLCK` (the layer behind the blocks, repeating sideways); height x u8 speed of each row in sixteenths of the camera (0..16); vertically it moves at a quarter of the camera |
| `TIMD` | optional: u16 count; per group of timed blocks: u16 frames to the first change, u16 state (as in the game, see RESEARCH.md), u16 frames solid, u16 frames gone, u16 block while solid, u16 cell count; per cell u32 map index, u16 block while gone |
| `SURF` | optional: ground movement by surface: 9 tables of 7 u32 (normal, ice, rubber; each for other helmets, 9, 5), then 3 crawl tables of 5 |
| `CHNG` | optional: helmet-change animations, for helmets 0..9: u16 n, then n x (u8 flags: 1 helmet's sprite file, 2 helmet above the head; u8 frame in the file's change action) |
| `SPIK` | optional: 20 u16, the blocks of the spikes: five stages, each up, right, down, left |
| `FXBK` | optional: 3 x u16 blocks: the two pictures of a growing block's copy appearing, the face of a counting block |
| `GROW` | optional: u16 the block of an empty cell, where growing blocks may put copies |
| `SCPT` | optional: u32 count, count x i32: movement scripts of bosses (number of legs, then per leg frames, vx, vy); HeadParam in level.hpp holds the offsets |
| `HELM` | optional: 10 x (u32 jump unit, u32 air acceleration, u32 air top speed, u32 half width), per helmet 0..9; 0 keeps the value of `PHYS` |
| `ENMY` | optional: u16 player hit points, u16 invulnerability frames, u32 bounce speed after a stomp (16.16), u16 count; count x 988 bytes: u8 kind, u8 colour variant, u32 speed, u32 fast speed (pace 1), u16 half width, u16 height, 4 x i16 contact box (x, y, width, height from the bottom centre), u16 first turn, u16 second turn, u16 stun frames after a hit, u16 death frames; attack: u16 first delay, u16 period, u16 duration (0 = none), i16 reach ahead, 4 x i16 hurting box (given facing left); then u8 flags (1 turns at ledges, 2 stops when hit, 4 cannot be stomped, 8 waits at walls, 16 helmet attacks do nothing, 32 dies in the common puff), u8 style (0 walker, 1 hopper, 2 flyer, 3 thrower, 4 nest, 5 turret, 6 bouncer, 7 charger, 8 pouncer, 9 spike ball, 10 path flyer, 11 bat, 12 pursuer: PursuerParam, 13 shy walker: ShyParam, 14 splitter: SplitterParam, 15 hurler: HurlerParam, 16 archer: ArcherParam, 17 dropper: DropperParam, 18 bounder: BounderParam, 19 guard: GuardParam, 20 boss head: HeadParam, 21 column of a boss: PillarParam, 22 the last boss: FaceParam, in level.hpp), u32 fastest speed (pace 2), u32 fall acceleration, u32 fall cap, i16 head lift (0 = one piece); projectile: u16 period (0 = none), u16 period at pace 2, u16 delay into the period, u32 speed, i16 start ahead, i16 start height, 4 x i16 hurting box; 32 x i32 style parameters, then 192 x i32 style tables, then 8 x u8 sound sequences (ws::EnemyCue: attack, shot, hurt, die, out, in, two spare; 0 = silent) (headings of a path flyer, scripts and swoop of a bat; see PathFlyerParam and BatParam in level.hpp) (see FlyerParam in level.hpp for the flyer; hopper: wake distance sideways and below, drop speed, jump vy and vx, strong jump vy and vx, rest frames, crouch frames, fall speed when stomped in the air). A first turn of 0 means no timed turns. The charger's parameters are in ChargerParam in level.hpp; a walker with side parts uses WalkerParam. Spawns of other kinds stay inert |

**Cell:** bits 0-10 tile index, bit 11 horizontal flip, bit 12 vertical flip, bits 13-14 palette line, bit 15 priority (drawn
in front of actors). A pixel's colour is `line * 16 + value`.

**Collision shapes:** 0 empty, 1 solid, 2 slope rising to the right, 3 slope rising to the left, 4 hidden (not solid until
revealed by a hit from below). Slopes are 45 degrees, corner to corner.

A loader must reject: a wrong magic or version, truncated chunks, sizes that do not match the counts, out-of-range tile,
block or pixel values, unknown collision shapes, and missing chunks.

# Player sprites (`player.wss`), version 1

Optional, read from the directory of the level. All little-endian, no chunks:

| Field | Type |
|---|---|
| magic, version (= 1), reserved | `"WSLS"`, u16, u16 |
| palette | 16 x (r, g, b); entry 0 is transparent |
| frame count | u16 (1..1024) |
| each frame | i16 left, i16 top (from the actor's bottom centre, facing right), u16 width, u16 height (1..256), width x height bytes (0..15) |
| 6 animations: idle, walk, skid, rise, fall, crouch | each u16 n (1..64), n x u16 frame index |

Facing left mirrors a frame about the actor position. No bytes may follow the last animation.

`player.wss` itself has three more: the frames of the helmet-change animation, the struck-down frame, and the haul onto a
ledge (21 frames, one per simulation frame).

Every player file, helmet or not, ends with two more: walking up a slope and coming down it (6 frames each). A file
converted before they existed is still read; that player walks on slopes as on the flat.

**Helmet files `player_N.wss`** (N = helmet 1..9, same layout) hold the six animations above for that helmet, then 8 more, one
frame index per simulation frame, in the order of `PowerAction` (sprites.hpp): pose of the bolt power, the bolt, pose of the
strike, pose of the sweep, the sweep, pose of the dig, the toss, the spin (the loop of a spinning jump), the helmet's own movement (three poses on a wall, the flutter, or the sword pointing down). A helmet without a power in a slot repeats its idle frame there.
The game loads all nine and shows the one the player wears (it changes with a pick-up); a missing file falls back to `player.wss`.

# Pick-up pictures (`items.wss`, `items_a.wss`, `items_b.wss`)

Same layout as `player.wss`, with their own action lists; all optional (a missing file draws boxes).

- `items.wss`, 27 actions (after these seven: two pictures of a vanishing timed block, the shard of a ice block
  pointing up, right, down, left, the piece left of a crumbled block, then a countdown block's shaking copy, ten
  digits, four flash pictures and lid; then the two pictures of helmet 5's skull, the nine pieces of helmet 4's wave,
  the four first shapes of its beam and the three pieces of the long beam, what stays of a breaking rock or ice block and
  its fragment, then the goal flag's waving cloth and the foot of its pole): diamond; bonuses of prize kinds 11, 12, 13; digit "1" and digit "0" of the score burst; the small
  diamond of the diamond burst. One frame per tick. Its own palette is unused: the values index line 0 of the level palette.
- `items_a.wss` (4 actions: helmets 1..4) and `items_b.wss` (5 actions: helmets 5..9), one frame each, with a palette each
  (drawn as palette lines 2 and 3, which level art does not use).

# Enemy sprites (`enemy_KK_V.wss`)

Same layout as `player.wss` (KK = kind, V = colour variant, both hexadecimal) with eight animations instead of six: walk (the legs of a two-piece
enemy), fast walk, death, attack pose, attack effect or projectile, head, fast head, hit legs. Each lists one frame index per simulation frame (up to 1024); walks loop, death holds its last entry.
Enemy art faces left.
Styles other than the walker use the animation slots for their own poses; the hopper: drop, rising, death, sitting, crouching, falling, (unused), hurt.
The thrower (see ThrowerParam): walk legs, running legs, transforming, head turning and throwing, projectile, head, running head, staggered head. It takes speed, offset and box of its projectile from the shot fields.
The nest (see NestParam): crawl, hatch, die, drip, falling drop, splash, puddle sizes, (unused). Its box and die time are those of the creatures.
The turret (see TurretParam): out, rising, die, shooting, projectile, lamp, sinking, hurt.

## `cards.wsc` (cards between levels)

`WSCD`, u16 version 2, u16 number of pictures; each: 32 RGB colours (16 of the picture, 16 of the letters) and 320 x 224
pixels (0..15). Then u16 number of letters, each as a `.wss` frame (i16 left, i16 top, u16 width, u16 height, pixels). Then
u16 number of levels, by level number: u8 picture, u8 letters, and for each u8 letter, i16 x, i16 y where it comes to rest. Last, three u8 letter numbers: "PLAYER", "1" and
"2", shown when two play.

## `tally.wst`: the screen at the end of a level

`"WSTL"`, u16 version 3; 15 RGB triplets (colours 1..15 of the plan, the room and the words); six 16x16 blocks of one byte a pixel (empty, slope
up right, slope up left, solid, spikes, special); the room behind the plan, 320x224 pixels of one byte; u16 21 and as many frames as in `cards.wsc` (i16 left, i16 top, u16 width,
u16 height, pixels): BONUS, CONTINUES, "NO HIT", "NO PRIZE", PATH, SCORE, SECONDS!, SPEED, TIME, UNDER, then the digits
0..9 and "EXTRA LIFE"; u16 level count and for each level u8 path bonus in thousands, u8 seconds for the speed bonus (0 = none).

## Level chunk `ANIM` (optional)

u8 frames between turns of colours 7..10 (0 = none), u8 track count; each track: u16 tiles, u16 steps, the tile ids (u16),
the frames of each step (u16), then steps x tiles pictures of 64 bytes. Then u8 wave (0 none, 1 water, 2 hot air); if not
0: u16 first background line, u16 lines, u16 table size, the signed offsets. In `BGND`, row speeds 17 and 18 are an eighth
of the camera plus 1 or 1/2 pixel of drift a frame.

## hud.wss

The status bar as a `.wss` file (palette unused: the pictures are in the level's first colour line) with two animations: the
lives' picture and the diamonds' picture, tick by tick. Pictures: 0..9 digits, 10 colon, 11 "x", 12 hit point, 13 lost hit
point, 14..16 lives, 17..20 diamonds.

## sound.wsa

`WSAU`, u16 version 1; four blocks (u32 size, bytes): instruments, pitch envelopes, sequences, samples, laid out as in
RESEARCH.md "The sound driver" (little-endian inside); then 13 u16 FM frequency numbers and 64 u16 square periods.

## Level chunk MUSC

u8 sequence of `sound.wsa` played as the level's music, u8 its tempo in beats a minute.

## Level chunk TRAP (levels with timed traps)

u16 count; per trap u16 x, u16 base y, u8 ball (0/1), u16 length in segments, u16 starting delay in frames. Then the
column's two streams (coming out, going back), each u16 frames and one picture number (u8) per frame; the ball's flight,
u16 frames of u8 picture and s16 height from the base; and 15 times u16 picture height, s8 top and s8 bottom correction
of the ball's box. Pictures are those of `trap.wss` (one animation each).

## Level chunk PLAT (levels with platforms outside the block map)

u16 count; per platform u16 x, u16 y (pixels, top left), u16 window left, right, top, bottom, u8 width, u8 height
(blocks), u8 shape (0 single row, 2 capped row, 4 capped column, 6 tiled), u8 behaviour (0 script, 1 sinks, 2 falls,
3 rises, 4 made together with the record before), 3 x u16 block pictures (shape 0: upper and lower; 2 and 4: first,
middle, last), u16 leg count, u16 loop leg; per leg u16 frames (0 = 65536), s32 vx, s32 vy (16.16).

## Before the title: intro.wsi

`WSIN`, u16 version 1. u16 picture count; per picture s16 left, s16 top, u16 width, u16 height and one byte a pixel
(0 transparent, below 64). u16 scene count (the first is the maker's logo); per scene u16 length in frames, u16 frames
of fade from black, u16 frames of fade out, the RGB colour faded to, 64 RGB colours, then:

- u16 element count, in drawing order: u16 picture, u16 first frame, u16 frame after the last, then s32 x, y, speed x,
  speed y and gravity, all 16.16 fixed point. `n` frames after the first, the element is at `x + vx*n`,
  `y + vy*n + gravity*n*(n-1)/2`, and its picture is drawn at that point plus the picture's left and top;
- u16 sound count; per sound u16 frame and u8 sequence of the sound bank.

A round of the story is not always the same. `intro.wsi` is the first one; files of the same layout hold the scenes
that change and are put in their place: `intro_1.wsi` and `intro_2.wsi` three scenes from the eleventh on (the hero's,
the wait, the arrival of the title) for the other two sets of art, `intro_figures_1.wsi` to `_3.wsi` the seventh scene
with the other three groups of figures. The set is the number of stories already told (finished or skipped) modulo 3,
the group the number of times the seventh scene has been reached modulo 4; `title_1.wsi` and `title_2.wsi` are the
title screen of the other two sets.

## Game over screen: over.wss

A sprite file (`WSLS`) with one animation listing its frames: "GAME", "OVER", "CONTINUE", "SCORE" and the digits 0..9.

## The ending: ending.wsi

The layout of intro.wsi (`WSIN`): two scenes, the machine breaking up and the credits.

## Options screen: options.wsi

The layout of title.wsi with `WSOP` and 25 pictures: background, two ornaments (alternate frames), then each row of the
menu for each of its values in the plain and in the chosen colour: one or two controllers (4), the six button modes
(12), the run button as it is or inverted (4), "exit" (2).

## Recorded demos: demo.wsd

`WSDM`, u16 version 2, u16 count; per demo u16 level file number, u16 flags (1: without the level's enemies), u16
frame count and a controller byte per frame (up,
down, left, right, B, C, A, start from bit 0).

## Pause menu: pause.wsi

The layout of title.wsi with `WSPA` and 3 pictures: the box with "restart round", the box with "give up", the cursor.

## Title screen: title.wsi

`WSTI`, u16 version 1, 64 RGB colours, u16 count (13), then per picture s16 left, s16 top, u16 width, u16 height and one
byte a pixel (0 transparent, below 64). Pictures: backdrop, four of the lettering, "KID", trade mark sign, menu box,
cursor on its first item, four drawings of the sparkle at its first place.
