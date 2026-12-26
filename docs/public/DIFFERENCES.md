# Differences from the original

One list of the places where the engine knowingly differs from the original game, or may differ because something is
not understood yet. They are to be fixed later. Details and code addresses are in [RESEARCH.md](RESEARCH.md).

**Rule:** whoever finds or introduces a difference adds it here in the same change, and removes it once it is fixed.

Kinds: **Simplified** (we know what the original does and did something easier), **Missing** (not built),
**Unverified** (our reading or guess). Compared with the original running in an emulator: the start of every level picture by picture (`tools/compare_levels.py`),
the player's movement frame by frame on the first level (`tools/compare_play.py`) and the enemies' positions with the
player standing still (`tools/compare_enemies.py`); later also long games, the ways out, the boss fights and the ending
(see [TOOLS.md](TOOLS.md)).

## Terrain, movement, levels

| Kind | Difference |
|---|---|
| Unverified | Collision probes: which points of the body test walls, ceiling, ground and slopes is our own choice (the slope shape itself is the original's). The two sides of the body resting on solid blocks may differ. |
| Simplified | Hidden blocks are not solid. Classes 1 and 3 are empty: the floor, wall and slope probes read do not look at them; other code might. |
| Simplified | Prize boxes, sliders and risers bounce or climb as in the original, but with the block's own picture, and what a box holds comes out at once instead of after the bounce. |
| Unverified | What a sliding block (type 5) does to enemies or items in its way; here nothing. |
| Unverified | Conveyor belts: listed as missing before, but no block or object has been found that acts as one. |
| Unverified | A timed block that comes back where the player stands: what the original does is not known; here the usual wall and floor rules apply. |
| Unverified | The lava jets follow the code read, not compared by eye; their sound always starts (one condition of the original is not understood). |
| Unverified | Drift, water and hot air follow the code read, not compared by eye; at the screen's edge a waving line repeats its last pixel. |
| Simplified | Animated tiles and turning colours follow the session's frame count, so their phase at the start of a level differs. |
| Unverified | Palettes of colour lines 2 and 3 are not applied (no level art seems to use them). |
| Simplified | Card between levels: the edge each letter flies in from follows from the level, not from a random draw; jump as well as start leaves it; the plane behind the picture is taken to be empty. |
| Unverified | That the card is shown exactly after a death and a flag, and not through exit blocks (read from the flag `0xFFFFFC29`). |
| Simplified | The ending (`0x1D128`): where the original draws random numbers (explosions, shaking, the falling pieces) we use a fixed sequence; the letters fade in four steps instead of eight. Compared picture by picture with the running game; its music was not. |
| Unverified | Enemy and helmet sounds: each sequence number comes from the code of its type; when it starts is our reading of the surrounding code and has not been compared by ear. Enemies are heard only when in view. |
| Simplified | Effects (RESEARCH, "Effects"): shells bounce off full blocks only, slopes are air to them; a fragment group that once left the screen may show again; sparks left on slopes are missing. Only block fragments were compared frame by frame. |
| Missing | Some sounds (puffs of noise) of helmet powers, the glide, the pound; a sound of the level card, if the original has one (none was identified); the sound of a continue arriving at its counter (`0x6A`). |
| Unverified | The rubber's sound. |
| Approximated | The sound driver is rewritten: it acts once a picture frame or tick, without the console's processor time, sample stalls or the writes' exact order; the square and noise chip is our own, its level against the FM chip chosen by ear-less guess. |
| Simplified | Level-end screen: the whole backdrop dissolves (the original's dissolve touches the background tiles); the plan appears over the view without the plane being rewritten first; only the plan dims before the counting. |
| Unverified | Level-end screen: whether the score and diamond bursts of a box lose the "no prize" bonus (here they do not). |
| Unverified | Demo play: the 16 frames of the recording taken to pass before the player moves are our reading (both demos then play through); it is silent, and it ends by going back to the logo. Both were compared position by position: the first demo still parts from the original when the spinning helmet breaks through a ceiling (the engine gets through about 36 frames sooner, frame 442 after the first step), the second after some 800 frames, where the original bounces off something and the engine is hit. The first demo is played without enemies because the original shows none there; why is not known. |
| Simplified | End of level: the count starts up to 50 frames sooner and runs at 40 points a frame, while the original often slows to half that; "EXTRA LIFE" does not fly round the screen. |
| Unverified | On the first frame after a new helmet has gone on the original's player moves 0.375 px/frame whatever is held, although its code clears the speed; the engine starts from standing. |
| Missing | The plain kid's animation while hauling onto a ledge: the engine holds him as long as the original does but shows him standing. |
| Simplified | Options: kept for the session only. The way in and out was compared frame by frame: the fades' steps differ slightly and the panel is a pixel off in some frames of its way down. |
| Simplified | Two players: whoever's turn it is restarts their level afresh, as after any death; the card's "PLAYER" and number come in straight lines. |
| Simplified | Logo and story: only the first of the three sets of lettering, title figure and story pieces the original takes in turn (language byte `0xFC82`), and the first of its four groups of figures in the third scene. |
| Simplified | Logo, story and title: the waits while the original unpacks each scene's tiles are fixed, measured ones, and the console's 36 black frames at power-on are not shown. Compared picture by picture (`tools/compare_intro.py`): within 2 frames; the steps inside fades and turning glints are not exact. |
| Unverified | Game over screen: that the player stays in the picture follows our reading; the status bar goes at once instead of sliding out. |
| Simplified | Pause menu: every pure white pixel of the top 48 lines stays bright (the original spares one colour entry wherever it is). |
| Unverified | The wait after a fade lasts a fixed time, measured on level `02`; the original's depends on what it loads. The logo, story and title screens do not have it. |
| Simplified | A death that finds a helmet on (crushed, out of time) shows the player without it at once; the original first plays the helmet coming off. |

## Found by comparison, not reproduced

| Kind | Difference |
|---|---|
| Simplified | A ball (type 6) meets full blocks with a simpler test than the original's: after a few hundred frames of bouncing its path can differ (seen on level `5D`). Slopes are never walls for it, as in the original; other enemies still take them for walls or floors. |
| Unverified | Enemies that pick headings, delays or attacks at random (types 3, 15, 24, 25, 27 and others) do not repeat the original's choices. |
| Simplified | The guard (type 17) leaps a frame early and stands a moment after landing where the original walks on, so it can end up a few pixels behind; its contact box is one pixel higher than the original's. |
| Unverified | After some landings the player is a pixel ahead of the original (a fraction of x the original drops and this engine keeps); 6 of 105 levels in the four test runs. |
| Unverified | Some walkers are a frame or two ahead or behind the original from the start of a level (a few pixels). |
| Unverified | Contacts between enemies and the player use boxes one pixel narrower on three sides than the original's, which counts edges that only meet (only the swooping bat uses the original rule). |
| Unverified | Several enemy routines compare heights with the player without the one-pixel difference between the two `y` conventions (fixed for the flying ice's aim and the bat's dive). |

## Platforms

| Kind | Difference |
|---|---|
| Simplified | Being crushed kills at once; the original's death animation differs. |
| Unverified | A crumbling block can be set off two frames earlier than in the original (level `45`), so a head bump into it is missed. |
| Unverified | A wall that ends while pushed in the air can be left two frames early (level `4C`). |
| Unverified | Crouching at the very edge of a ledge starts to fall one frame early (level `2F`). |
| Unverified | The guard (type 17) stands 4 frames after a leap, where the original walks on; its next leap can be a frame or two off. |
| Unverified | Pushing into a wall while sliding down it, the original sometimes lets the speed build up to the next pixel; here it stays at zero (level `0B`). Only a later jump from there can tell. |
| Unverified | Enemies and objects pass through platforms. |
| Verified | A boss head that only comes into range during play is shown (still) two frames before the original shows it. |
| Unverified | A little head of the last boss that has fired stays 80 frames as a picture only; whether it can still hurt or be stomped in the original is not known. |
| Unverified | Arriving through an exit block next to certain cells, the original moves the player 5 px aside and the engine does not (2 of 187 ways out: levels `29`, `3F`). |
