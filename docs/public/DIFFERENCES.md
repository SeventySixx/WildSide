# Differences from the original

One list of the places where the engine knowingly differs from the original game, or may differ because something is
not understood yet. They are to be fixed later. Details and code addresses are in [RESEARCH.md](RESEARCH.md).

**Rule:** whoever finds or introduces a difference adds it here in the same change, and removes it once it is fixed.

Kinds: **Simplified** (we know what the original does and did something easier), **Missing** (not built),
**Unverified** (our reading or guess). Compared with the original running in an emulator: the start of every level picture by picture (`tools/compare_levels.py`),
the player's movement frame by frame on the first level (`tools/compare_play.py`) and the enemies' positions with the
player standing still (`tools/compare_enemies.py`); later also long games, the ways out, the boss fights and the ending
(see [TOOLS.md](TOOLS.md)).

## Added by the port

The F1 / L3+R3 menu and its settings (scaling, 4:3, smoothing, volume, dead zone of the stick) are not in the original,
nor are the brightness and contrast settings, the screen filters, the rewind, saved games and autosave, and the controller's vibration.

Creatures light up when a blow lands (an option, on by default): in the original only a few show it, by their own pictures.

Sound effects are centred: in the original a few lean to one side, and a sample keeps the side of the instrument that had
its channel before.

The hacks of the menu (lives, time, diamonds, items, jumps, invincibility, speed, hit points, mirror, solid players) are not the original's
and are off unless asked for.

Two players at once in one level is not in the original: the shared camera, three shared lives spent only when both are down, the line of text then shown, the tougher bosses, the co-op difficulty setting (on hard, every creature takes a blow more and one in four moves a pace faster), the bubble that brings a player back, the
pair of helmets from a box, the second player's colours, the separate save slots and the screen that chooses the controls (put together from the
story's art) are all the port's.

So is "Helmet help", a third line of the pause's box (in its letters; H and L drawn to match) that opens pages of the
port's own on the helmets put on in this game.

So is the sound's mix: the music, the sounds of each who plays and the sounds of the level (creatures, shots, traps,
weather) are each played apart, with one volume in the F1 menu for the music and one for all effects. On the console all
share the chips and take voices (and the sample channel) from each other; here they do not.

So are the diamonds of two: each has a counter of their own (rows level with their hit points, the first's diamond always
green and the second's always blue, whatever the level's colours). A prize box that holds one diamond throws out up to five (out of 100: 25 give one, 45 two, 15 three, 8 four, 7
five), hurled to the sides with a little slide where they land, an odd one falling straight down; each counts for who
picks it up. A burst of ten, which needs no touch, goes to who struck the box.

The title's menu has four entries in a wider box: one player, two in turn, two at once, options. Its letters are the
original's where it has them; L, Y, U, C, D, M, the 2 and the dash are the port's.

The widescreen picture (F1, Video; on by default, off in scripted and headless runs) is not in the original: 400 pixels in place of 320, with 40 more of
the level on either side. With it on, everything that goes by the sides of the picture goes by the wider ones: creatures
come to life, shoot and are left behind further out, so a level does not play quite as in the original; the two who
play together can go further apart before one goes into the bubble; the advancing wall keeps to the side of the picture.
The towers, as wide as the original's picture, have their sides filled with one of their own blocks, repeated (two by
turns in one), which is only drawn. With it on, "WIDESCREEN" is written under the game's name, in the story's letters, and slides in with it. The name and its mark come in from beyond the wider picture's left side, a few frames earlier, at the same speed. The introduction and the title fill the sides
with what the port adds: the outermost columns of the scenery run on, the castle's sky is carried on in its plain blue with its cut clouds finished by their mirror image and a few more stars, the lines of the yellow room are carried on towards
the edges with one more upright line, and boxes are stacked at both sides of the alley and of the screen that chooses the controls. The ending, in the same yellow room, is
widened the same way; in its shake the sides move with the screen, and the strip it would leave empty inside the wider
picture shows the room. The tally at a level's end takes the
whole width too: the room's lines are carried on, the level is redrawn as a plan over all of it, and the words stay laid
out in the middle. The level cards carry their flat ground out to the sides. The recorded demos play in the wide picture too: enemies wake
earlier in it, but in both demos the player's path, sampled every 32 steps, is the same as at 320. With the setting off nothing differs.

## Terrain, movement, levels

| Kind | Difference |
|---|---|
| Changed | The clinging enemy (type 23), once shaken off, cannot cling again or hurt until it has landed: without this a player on the ground could never get rid of it (reported by a player). How the original gets out of this is unverified. |
| Unverified | Collision probes: which points of the body test walls, ceiling, ground and slopes is our own choice (the slope shape itself is the original's). The two sides of the body resting on solid blocks may differ. |
| Simplified | Hidden blocks are not solid. Classes 1 and 3 are empty: the floor, wall and slope probes read do not look at them; other code might. |
| Unverified | What a sliding block (type 5) does to a pick-up in its way; here nothing. |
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
| Simplified | Effects (RESEARCH, "Effects"): shells meet walls and floors with their middle point, not their whole box; a fragment group that once left the screen may show again. Only block fragments were compared frame by frame. |
| Unverified | A sound of the level card, if the original has one (none was identified). |
| Unverified | The rubber's sound. |
| Approximated | The sound driver is rewritten: it acts once a picture frame or tick, without the console's processor time, sample stalls or the writes' exact order; the square and noise chip is our own, its level against the FM chip chosen by ear-less guess. |
| Simplified | Level-end screen: the whole backdrop dissolves (the original's dissolve touches the background tiles); the plan appears over the view without the plane being rewritten first; only the plan dims before the counting. |
| Unverified | Level-end screen: whether the score and diamond bursts of a box lose the "no prize" bonus (here they do not). |
| Unverified | Demo play: the 16 frames of the recording that pass before the player moves are measured from the two demos, not read from code; it is silent, and it ends by going back to the logo. Both were compared position by position: the first demo agrees for its whole length (three frames are a pixel off), the second for its first 890 frames; why they part there is not analysed. The first demo is played without enemies because the original shows none there; why is not known. |
| Simplified | End of level: the count starts up to 50 frames sooner and runs at 40 points a frame, while the original often slows to half that. |
| Unverified | On the first frame after a new helmet has gone on the original's player moves 0.375 px/frame whatever is held, although its code clears the speed; the engine starts from standing. |
| Changed | Options screen: the row of the six button modes is left out (its place stays empty); keys and buttons are bound in the port's own menu. |
| Simplified | Options: kept for the session only. The way in and out was compared frame by frame: the fades' steps differ slightly and the panel is a pixel off in some frames of its way down. |
| Simplified | Two players: whoever's turn it is restarts their level afresh, as after any death; the card's "PLAYER" and number come in straight lines. |
| Simplified | Logo, story and title: the waits while the original unpacks each scene's tiles are fixed, measured ones, and the console's 36 black frames at power-on are not shown. Compared picture by picture (`tools/compare_intro.py`): within 2 frames; the steps inside fades and turning glints are not exact. |
| Unverified | Game over screen: that the player stays in the picture follows our reading. |
| Simplified | Pause menu: every pure white pixel of the top 48 lines stays bright (the original spares one colour entry wherever it is). |
| Unverified | The wait after a fade lasts a fixed time, measured on level `02`; the original's depends on what it loads. The logo, story and title screens do not have it. |

## Helmets

| Kind | Difference |
|---|---|
| Simplified | The board's rider looks about on the level's frame count, so the phase differs; the skull is drawn over the smoke of its own shot. |
| Unverified | Helmet 9 ends a run or a wall jump a pixel off in two of the compared scripts; helmet 6 landing from a climb clears the vertical speed a frame early (same position). |
| Unverified | Board on a ceiling against a wall: the original's speed stays 0 where ours cycles (no visible effect). Enemies and water with helmets were not compared. |

## Found by comparison, not reproduced

| Kind | Difference |
|---|---|
| Simplified | A ball (type 6) meets full blocks with a simpler test than the original's: after a few hundred frames of bouncing its path can differ (seen on level `5D`). Slopes are never walls for it, as in the original; other enemies still take them for walls or floors. |
| Unverified | Enemies that pick headings, delays or attacks at random (types 3, 15, 24, 25, 27 and others) do not repeat the original's choices. |
| Simplified | The guard (type 17) leaps a frame early and stands a moment after landing where the original walks on, so it can end up a few pixels behind; its contact box is one pixel higher than the original's. |
| Unverified | After some landings the player is a pixel ahead of the original (a fraction of x the original drops and this engine keeps); 6 of 105 levels in the four test runs. |
| Unverified | The chargers (types 4, 8, 16) wait from the moment they are made; the original's come down one pixel first and wait from the landing, about 4 frames later. Adding them alone did not help while their walking is itself off (next row). |
| Unverified | Some walkers are a frame or two ahead or behind the original from the start of a level (a few pixels). |
| Unverified | Contacts with enemies' shots, flames and attacks use boxes a pixel narrower than the rule of the enemies' bodies, which counts edges that only meet. Giving them that rule was tried (2026-12-27, long games on every level) and agreed worse for shots and no better for the rest, so the original's rule for them is not understood. |
| Unverified | Several enemy routines compare heights with the player without the one-pixel difference between the two `y` conventions (fixed for the flying ice's aim and the bat's dive). |

## Platforms

| Kind | Difference |
|---|---|
| Unverified | A wall that ends while pushed in the air can be left two frames early (level `4C`). |
| Unverified | Crouching at the very edge of a ledge starts to fall one frame early (level `2F`). |
| Unverified | After a fall off a ledge the original sometimes stays in its walking state, where a wall met in the air does not stop the steering (seen on level `0B`); the port always treats it as a fall after a jump. Treating every such fall that way agreed much worse, so the condition is not known. |
| Unverified | Pushing into a wall while sliding down it, the original sometimes lets the speed build up to the next pixel; here it stays at zero (level `0B`). Only a later jump from there can tell. |
| Unverified | Pick-ups pass through platforms here; creatures do in the original too (its platform collision is the player's alone). |
| Verified | A boss head that only comes into range during play is shown (still) two frames before the original shows it. |
| Unverified | A little head of the last boss that has fired stays 80 frames as a picture only; whether it can still hurt or be stomped in the original is not known. |
| Unverified | Arriving through an exit block next to certain cells, the original moves the player 5 px aside and the engine does not (2 of 187 ways out: levels `29`, `3F`). |

## Contact with a falling pick-up (open, 2026-12-28)

A diamond falling past a jumping player can be taken by the engine and missed by the original, by a pixel or two (seen
on level `39`, game 5 of `long_play`; the diamond counters then differ). The engine's contact box was measured on an item
at rest. The cause is UNVERIFIED: the original's test is its general object collision (around `0x1C00`-`0x1D5A`), not yet
reconstructed, and its boxes may differ with the player's pose.

## Found by the creature review (2026-12-31)

- **Unverified.** The whirlwind (type 24) above the picture kept one heading in the original for 270 frames; the engine
  goes on changing it.
- **Kept on purpose.** The flames of the burning walker show on level `06` too, where the original does not draw them.
- **Not compared.** The last boss (type 32), and creatures beaten by the helmets' own weapons rather than stomped.
- **Not compared.** Deaths of types 5, 26, 29 and of the boss heads (34, 35, 36): the bench could not reach or finish them in
  the original. Type 17 had no creature in reach, type 28 neither.

## Sounds and weather (2026-12-31)

See RESEARCH.md, "Sound review" and "Weather".

- Not checked: whether every sound is played in all the situations the original plays it, and the music level by level.
- Not compared: the new sounds were put in from the code; they were not heard side by side with the original.
- **Simplified:** a hailstone appears where the two cells under its top edge are empty or hidden (the original tests
  bits of the two map words). The random waits of lightning and hail come from the port's generator.
- **Unverified:** snow and rain in levels `56`, `29` and `4E` were not put side by side with the original (`0C`, `0F`
  were), nor the colours of the bonus count after a level that has turned to night.

## Found by the inverse review (2026-12-31)

- **Simplified:** the diamond power's gems are not the original's objects. On the last boss a gem is used up by its one
  blow; in the original emulator runs never showed two blows in a row from a gem either, but what becomes of it there was
  not read.
- **Simplified:** the flying machine's pilot finds walls, floors and ledges with probes of the port's own.
- **Added:** with two playing, each has their own diamond effect, paid from their own counter, and the
  slow one of either slows the creatures for both.
