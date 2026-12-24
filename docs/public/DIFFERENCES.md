# Differences from the original

One list of the places where the engine knowingly differs from the original game, or may differ because something is
not understood yet. They are to be fixed later. Details and code addresses are in [RESEARCH.md](RESEARCH.md).

**Rule:** whoever finds or introduces a difference adds it here in the same change, and removes it once it is fixed.

Kinds: **Simplified** (we know what the original does and did something easier), **Missing** (not built),
**Unverified** (our reading or guess). Compared with the original running in an emulator: the start of every level picture by picture (`tools/compare_levels.py`),
the player's movement frame by frame on the first level (`tools/compare_play.py`) and the enemies' positions with the
player standing still (`tools/compare_enemies.py`). Nothing else has been.

## Terrain, movement, levels

| Kind | Difference |
|---|---|
| Unverified | Collision probes: which points of the body test walls, ceiling, ground and slopes is our own choice (the slope shape itself is the original's). The two sides of the body resting on solid blocks may differ. |
| Simplified | Hidden blocks are not solid. Classes 1 and 3 are empty: the floor, wall and slope probes read do not look at them; other code might. |
| Simplified | Prize boxes, sliders and risers bounce or climb as in the original, but with the block's own picture, and what a box holds comes out at once instead of after the bounce. |
| Unverified | What a sliding block (type 5) does to enemies or items in its way; here nothing. |
| Missing | On ice the walking animation keeps its usual pace; the original holds it constant. |
| Unverified | Conveyor belts: listed as missing before, but no block or object has been found that acts as one. |
| Unverified | A timed block that comes back where the player stands: what the original does is not known; here the usual wall and floor rules apply. |
| Unverified | The lava jets follow the code read, not compared by eye; their sound always starts (one condition of the original is not understood). |
| Unverified | Drift, water and hot air follow the code read, not compared by eye; at the screen's edge a waving line repeats its last pixel. |
| Simplified | Animated tiles and turning colours follow the session's frame count, so their phase at the start of a level differs. |
| Unverified | Palettes of colour lines 2 and 3 are not applied (no level art seems to use them). |
| Simplified | Card between levels: the edge each letter flies in from follows from the level, not from a random draw; jump as well as start leaves it; the plane behind the picture is taken to be empty. |
| Unverified | That the card is shown exactly after a death and a flag, and not through exit blocks (read from the flag `0xFFFFFC29`). |
| Simplified | The ending (`0x1D128`): where the original draws random numbers (explosions, shaking, the falling pieces) we use a fixed sequence; the letters fade in four steps instead of eight; start or jump can leave it after two seconds. Not compared with the running game. |
| Unverified | Enemy and helmet sounds: each sequence number comes from the code of its type; when it starts is our reading of the surrounding code and has not been compared by ear. Enemies are heard only when in view. |
| Missing | Some puffs of helmet powers, the glide, the pound; a sound of the level card, if the original has one (none was identified); the sound of a continue arriving at its counter (`0x6A`). |
| Unverified | The rubber's sound. |
| Approximated | The sound driver is rewritten: it acts once a picture frame or tick, without the console's processor time, sample stalls or the writes' exact order; the square and noise chip is our own, its level against the FM chip chosen by ear-less guess. |
| Simplified | Level-end screen: the whole backdrop dissolves (the original's dissolve touches the background tiles); the plan appears over the view without the plane being rewritten first; only the plan dims before the counting. |
| Unverified | Level-end screen: whether the score and diamond bursts of a box lose the "no prize" bonus (here they do not). |
| Unverified | Demo play: the 16 frames of the recording taken to pass before the player moves are our reading (both demos then play through); it is silent, and it ends by going back to the logo. Whether the player takes the same hits as in the original has not been compared. |
| Simplified | Options: kept for the session only; the fades and the scroll with which the screen comes in are left out. |
| Simplified | Two players: whoever's turn it is restarts their level afresh, as after any death; the card's "PLAYER" and number come in straight lines. |
| Simplified | Logo and story: only the first of the three sets of lettering, title figure and story pieces the original takes in turn (language byte `0xFC82`), and the first of its four groups of figures in the third scene. |
| Unverified | Logo and story: the story's first scenes were compared by eye with the running game (same pictures and text); their lengths differ by some tens of frames, and the logo and title were not compared. Every scene starts from black. |
| Unverified | Game over screen: which of the level's colours dim, and that the player stays in the picture, follow our reading; the status bar goes at once instead of sliding out. |

## Player and helmets

| Kind | Difference |
|---|---|
| Unverified | Helmet 3 pointing its sword down: the speed from which it starts (any fall here); whether it also hurts enemies. |
| Unverified | Helmet 4: whether the wave hits each enemy once or every frame. |
| Simplified | Helmet 7's charge: a beaten enemy plays its usual death instead of being thrown up; the shy walker is not shoved along; the charger's and the guard's finer cases are not read; blocks already sliding do not react to it. |
| Simplified | Helmet 9: the flutter sound. |
| Simplified | Helmet 1 upside down: only solid cells hold on the ceiling (no slopes or block reactions there), the top of the level stops the player, and the turning board is not animated. |
| Unverified | Helmet 2 while spinning against the whirlwind: which touches push (here every one). |
| Unverified | Helmet change: what goes on around the player meanwhile (here enemies move and cannot hurt). |
| Unverified | How each enemy reacts to each power; hurt boxes of the powers against enemy shots. |
| Simplified | The plain kid's climb onto a ledge moves him at once; the climbing picture (`0x8BB4`) and its short pause are not shown. |
| Unverified | Helmet 1 running off a ledge: it could not be compared. |
| Unverified | Helmet 8's bolt in the air; whether helmet 5's sweep hits one enemy or all. |
| Different | Random choices are our own: the headings of the flying machine and the whirlwind (types 15, 24) and the speed added to a fireball's bounce (type 25) do not follow the original frame by frame. |

## Items, HUD, sound

| Kind | Difference |
|---|---|
| Simplified | Life, clock and continue act when touched; the original first flies the first two to the counters. The continue screen is our banner and takes 10 seconds. |
| Unverified | The warning under 30 seconds (here the time turns red); what stops the clock besides dying. |
| Unverified | Kind 14 gives 4 diamonds; kind 0 is a diamond. Their pictures and the bonuses' take their colours from line 0 of the level palette, so they change with the level kind. |
| Simplified | The score and diamond bursts fly approximately as in the original; they are not part of its sprite engine (priority, screen limits). |
| Unverified | The status bar follows the code and tables read, not compared by eye. Under 30 seconds the digits follow the player every frame (the original may move them only once a second). It stays on the level-end screen. Score and helmet number are not shown, as no code showing them was found. |
| Simplified | Without `sound.wsa` the game only beeps. |

## Enemies: general

| Kind | Difference |
|---|---|
| Missing | The three-head bosses 34, 35 and 36: no hits count for 10 frames after one; the eyes are not touchable on their own; the flag is simply hidden until all heads are gone. The column of boss 34 is removed 300 frames after it starts to fall, not when it leaves the view; its pieces drop the fraction the script left in their upward speed. |
| Simplified | Walkers turn at slopes, uphill and down, as their probes in the original do; for the other enemies slopes act as walls or floors, where the original may have its own handling. |
| Simplified | Creation and removal of enemies follow the original, but "objects active" counts live enemies only (the original also counts shots and effects). |
| Unverified | A few walkers end up on another floor than in the original, and fireballs drift apart after their first bounces (`compare_enemies.py` lists them). |
| Simplified | Random choices use the engine's generator or the spawn order, not the original's sequence. |
| Missing | The debris of the bombs of types 15 and 24. |
| Simplified | Hit points are capped at 64; a few spawns ask for 68 or more. |

## Enemies: by type

| Type | Kind | Difference |
|---|---|---|
| 0 | Missing | The objects it drops and its palette cycling. |
| 3 | Unverified | "Every third head cycle" replaces the random throw test; no random turns while fleeing. |
| 4 | Missing | Knock-back from a helmeted player's side hit; landing on it while it turns hurts in the original. |
| 7 | Simplified | The first wait follows the spawn order instead of being random; every arrow has one 8 x 6 box instead of the box of its frame. |
| 8 | Missing | Turning back on slopes during the leap, and the crouch on slopes. |
| 10, 11 | Unverified | The 5-frame stagger after a hit. |
| 12 | Missing | Splash of the egg. |
| 14 | Missing | Bolt graphics not located: drawn as a box. |
| 15, 24 | Unverified | Bombs assumed harmful; no debris; |
| 17 | Missing | Helmet 7 hurting it from the side; the low shield against helmet 8 is our reading; ledge behaviour before its first guard. |
| 18 | Simplified | On slopes the orb bounces as on a block; the original swaps its two velocities. |
| 19 | Missing | An invisible collision object over its rear half, of unknown purpose. |
| 20 | Missing | The rising effect at the split; the pace of the circling piece is our choice. |
| 22 | Simplified | No random part in the drip wait; creature frames are rotated on walls and ceilings (original art unknown). |
| 23 | Unverified | One plain-form action stays enabled while it clings (that action does not exist yet). |
| 25 | Missing | Slope behaviour and sparks; frames cycle instead of following the direction. |
| 27 | Unverified | The random part of its wait. |
| 29 | Simplified | No slope handling; it does not fall while dying. |

- The original does not let the player run into a wall from the top of a slope (it stops him 8 px into the cell); the
  engine uses its ordinary wall check there.

## Player

| Kind | Difference |
|---|---|
| Timing | Level `4d`: a head bump moving sideways under a ceiling edge can come one frame later than in the original. |

## Platforms

| Kind | Difference |
|---|---|
| Simplified | A platform that leaves its window under the player lets him go; the original goes on moving him at its speed for a while. |
| Simplified | Being crushed kills at once; the original's death animation differs. |
| Unverified | Enemies and objects pass through platforms. |
