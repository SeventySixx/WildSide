# Differences from the original

One list of the places where the engine knowingly differs from the original game, or may differ because something is
not understood yet. They are to be fixed later. Details and code addresses are in [RESEARCH.md](RESEARCH.md).

**Rule:** whoever finds or introduces a difference adds it here in the same change, and removes it once it is fixed.

Kinds: **Simplified** (we know what the original does and did something easier), **Missing** (not built),
**Unverified** (our reading or guess). Nothing has been compared against the original running side by side.

## Terrain, movement, levels

| Kind | Difference |
|---|---|
| Unverified | Collision probes: which points of the body test walls, ceiling, ground and slopes is our own choice (the slope shape itself is the original's). The two sides of the body resting on solid blocks may differ. |
| Simplified | Hidden blocks are not solid. Classes 1 and 3 are empty: the floor, wall and slope probes read do not look at them; other code might. |
| Simplified | Prize boxes, sliders and risers bounce or climb as in the original, but with the block's own picture, and what a box holds comes out at once instead of after the bounce. Growing or vanishing blocks (type 9) change at once; the original animates them over 16 frames. |
| Unverified | What a sliding block (type 5) does to enemies or items in its way; here nothing. |
| Simplified | Crumbling blocks (type 10): the debris shown after they go is not drawn. |
| Missing | Looks only: a type 11 block (25 levels, 108 cells) hit from below does not shake, flash and throw off its lid. |
| Missing | On ice the walking animation keeps its usual pace; the original holds it constant. |
| Unverified | Conveyor belts: listed as missing before, but no block or object has been found that acts as one. |
| Unverified | A timed block that comes back where the player stands: what the original does is not known; here the usual wall and floor rules apply. |
| Unverified | The lava jets follow the code read, not compared by eye; their sound always starts (one condition of the original is not understood). |
| Unverified | Drift, water and hot air follow the code read, not compared by eye; at the screen's edge a waving line repeats its last pixel. |
| Simplified | Animated tiles and turning colours follow the session's frame count, so their phase at the start of a level differs. |
| Unverified | Colour 8 of line 1, used by some backgrounds, is not loaded with the theme palette; drawn black. |
| Unverified | Palettes of colour lines 2 and 3 are not applied (no level art seems to use them). |
| Simplified | Card between levels: the edge each letter flies in from follows from the level, not from a random draw; jump as well as start leaves it; the plane behind the picture is taken to be empty. |
| Unverified | That the card is shown exactly after a death and a flag, and not through exit blocks (read from the flag `0xFFFFFC29`). |
| Simplified | The ending (`0x1D128`): where the original draws random numbers (explosions, shaking, the falling pieces) we use a fixed sequence; the letters fade in four steps instead of eight; start or jump can leave it after two seconds. Not compared with the running game. |
| Unverified | Enemy and helmet sounds: each sequence number comes from the code of its type; when it starts is our reading of the surrounding code and has not been compared by ear. Enemies are heard only when in view. |
| Missing | Footsteps of type 0, the drill of type 26, the hopper's and the guard's sounds, those of the flying machine's motion, some puffs of helmet powers, the glide, the pound; a sound of the level card, if the original has one (none was identified). |
| Unverified | The rubber's sound. |
| Approximated | The sound driver is rewritten: it acts once a picture frame or tick, without the console's processor time, sample stalls or the writes' exact order; the square and noise chip is our own, its level against the FM chip chosen by ear-less guess. |
| Simplified | Level-end screen: the whole backdrop dissolves (the original's dissolve touches the background tiles); the plan appears over the view without the plane being rewritten first; only the plan dims before the counting. |
| Unverified | Level-end screen: whether the score and diamond bursts of a box lose the "no prize" bonus (here they do not). |
| Missing | Knock-back when the player is hurt (not known whether the original has it). |
| Unverified | Demo play: the 16 frames of the recording taken to pass before the player moves are our reading (both demos then play through); it is silent, and it ends by going back to the logo. Whether the player takes the same hits as in the original has not been compared. |
| Simplified | Options: kept for the session only; the fades and the scroll with which the screen comes in are left out. |
| Simplified | Two players: whoever's turn it is restarts their level afresh, as after any death; the card's "PLAYER" and number come in straight lines. |
| Simplified | Logo and story: only the first of the three sets of lettering, title figure and story pieces the original takes in turn (language byte `0xFC82`), and the first of its four groups of figures in the third scene. |
| Unverified | Logo and story are composed from the code read and were not compared with the running game; every scene starts from black. |
| Unverified | Game over screen: which of the level's colours dim, and that the player stays in the picture, follow our reading; the status bar goes at once instead of sliding out. |

## Player and helmets

| Kind | Difference |
|---|---|
| Unverified | Helmet 3 pointing its sword down: the speed from which it starts (any fall here); whether it also hurts enemies. |
| Unverified | Helmet 4: the beam and the wave are drawn as boxes; whether the wave hits each enemy once or every frame. |
| Simplified | Helmet 6 on a wall: only solid cells count (slopes and harmful blocks are not told apart); the upward kick's sound and the jump's horizontal push are not reproduced. |
| Simplified | Helmet 7's charge: it kills whatever it touches from the side or below (the guard takes a hit), while the original chooses per enemy; blocks already sliding do not react to it. |
| Simplified | Helmet 9: the wall kick does not restrict steering afterwards; the short body is 16 px (the original probes 15); the flutter sound. |
| Simplified | Helmet 1 upside down: only solid cells hold on the ceiling (no slopes or block reactions there), the top of the level stops the player, and the turning board is not animated. |
| Missing | Helmet 2 while spinning: ignoring one contact code and the whirlwind's push. The spin turns at a fixed speed (the original's follows the lift). |
| Missing | The thrown object of helmet 5 and the wave have no art. |
| Simplified | Helmet change: the helmet above the head is not mirrored for helmets 3, 6 and 7. |
| Unverified | Helmet change: what goes on around the player meanwhile (here enemies move and cannot hurt). |
| Unverified | How each enemy reacts to each power; hurt boxes of the powers against enemy shots. |
| Unverified | Helmet 8's bolt in the air; whether helmet 5's sweep hits one enemy or all; the run button for helmet 1. |

## Items, HUD, sound

| Kind | Difference |
|---|---|
| Missing | The list of already emptied boxes (`0x10848`): a life, clock or continue can be taken again after a death. |
| Simplified | Life, clock and continue act when touched; the original first flies the first two to the counters. The continue screen is our banner and takes 10 seconds. |
| Unverified | The warning under 30 seconds (here the time turns red); what stops the clock besides dying. |
| Unverified | Kind 14 gives 4 diamonds; kind 0 is a diamond. Their pictures and the bonuses' take their colours from line 0 of the level palette, so they change with the level kind. |
| Simplified | The score and diamond bursts fly approximately as in the original; they are not part of its sprite engine (priority, screen limits). |
| Unverified | The status bar follows the code and tables read, not compared by eye. Under 30 seconds the digits follow the player every frame (the original may move them only once a second). It stays on the level-end screen. Score and helmet number are not shown, as no code showing them was found. |
| Simplified | Without `sound.wsa` the game only beeps. |

## Enemies: general

| Kind | Difference |
|---|---|
| Missing | The three-head bosses 34, 35 and 36: no hits count for 10 frames after one; at death the eyes vanish instead of flying off; the eyes are not touchable on their own; the orb pops without its animation; the flag is simply hidden until all heads are gone. The column of boss 34 is removed 300 frames after it starts to fall, not when it leaves the view; its pieces drop the fraction the script left in their upward speed. |
| Missing | The last boss: the little head and its dart vanish without their popping animation; the colour cycling at `0x379E8` is not there. |
| Simplified | Slopes act as walls or floors for almost every enemy; the original has its own handling. |
| Simplified | Creation and removal of enemies follow the original, but the camera is our own and "objects active" counts live enemies only (the original also counts shots and effects). |
| Simplified | Random choices use the engine's generator or the spawn order, not the original's sequence. |
| Missing | Being knocked away when the player has flag `0xFFFFFA6E` set (types 4, 8, 9, 16, 17, 19, 20, 27; meaning of the flag unknown). |
| Missing | Death puffs and debris whose graphics are in another set. |
| Simplified | Hit points are capped at 64; a few spawns ask for 68 or more. |

## Enemies: by type

| Type | Kind | Difference |
|---|---|---|
| 0 | Missing | The objects it drops and its palette cycling. |
| 3 | Unverified | "Every third head cycle" replaces the random throw test; no random turns while fleeing. |
| 4 | Missing | Knock-back from a helmeted player's side hit. |
| 7 | Simplified | The first wait follows the spawn order instead of being random; every arrow has one 8 x 6 box instead of the box of its frame. |
| 8 | Missing | Turning back on slopes during the leap, and the crouch on slopes. |
| 10, 11 | Unverified | The 5-frame stagger after a hit. |
| 12 | Missing | Splash of the egg; its death puff. |
| 14 | Missing | Bolt graphics not located: drawn as a box. |
| 15, 24 | Unverified | Bombs assumed harmful; no debris; the whirlwind does not push the player. |
| 17 | Missing | Helmet 7 hurting it from the side; the low shield against helmet 8 is our reading; ledge behaviour before its first guard. |
| 18 | Simplified | On slopes the orb bounces as on a block; the original swaps its two velocities. |
| 19 | Missing | An invisible collision object over its rear half, of unknown purpose. |
| 20 | Missing | The rising effect at the split; the pace of the circling piece is our choice. |
| 22 | Simplified | No random part in the drip wait; creature frames are rotated on walls and ceilings (original art unknown). |
| 23 | Unverified | One plain-form action stays enabled while it clings (that action does not exist yet). |
| 25 | Missing | Slope behaviour, sparks, death puff; frames cycle instead of following the direction. |
| 26 | Unverified | That touching a drill hurts. |
| 27 | Unverified | The random part of its wait. |
| 29 | Simplified | No slope handling; it does not fall while dying. |
