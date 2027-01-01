# WildSide 0.8.4

Two players in the same level at once, widescreen, and the diamond power. WildSide is a native reimplementation in C++20
of a 16-bit Mega Drive platform game, *Kid Chameleon*, for modern Windows and Linux. It is neither an emulator nor a
static recompilation.

**The packages contain no game data.** You need a dump of your own cartridge (USA / Europe).

**Coming from 0.6.0:** you will be asked for your ROM once more, because the converted files have changed. Saves and
settings are kept.

## New features

### Two players at once
- Chosen on the title screen: both players in the level, each with their own helmet, hit points and diamonds; the clock,
  the score and three lives are shared. It needs at least one controller; with only one, the other player uses the
  keyboard. A screen before the game chooses who holds what.
- One who falls while the other plays on comes back in a bubble at no cost of a life (the helmet is lost); one left out
  of the picture comes along in a bubble. A life is spent only when both are down, with a few words flying in over the
  level before it starts again.
- The camera looks between the two while they are close; far apart it goes with whoever is going away faster, in any of
  the four directions.
- A box of one diamond may throw out up to five; the bosses take more blows; the co-op difficulty setting (F1, hard at
  first) makes creatures a blow tougher and some of them faster.
- Games of two at once have their own save slots.

### Widescreen
- A 16:9 picture, on by default (F1, Video turns it off): more of the level on either side, with enemies active over all
  of it. The introduction, the title screen, the choice of controls, the cards before the levels, the tally, the demos
  and the ending fill it too.

### Game
- **The diamond power** of the original, which was missing: with run held, press Start to spend 20 diamonds (50 for a
  stronger form) on an effect that depends on the helmet: gems that circle, hunt or rain down, a shield, slowed
  creatures, an extra hit point or a life.
- **The secret way out of level 4** of the original.
- **Helmet help** in the pause menu: a page for each helmet you have put on, with what it does, its diamond power and
  the keys and buttons you have bound.
- **Creatures light up when a blow lands** (F1, Game, "Enemies flash when hit", on by default). In the original only a
  few show it.
- The music and the sound effects are played apart, each with its own volume: a sound no longer cuts the tune or
  another sound.

## Fixes

### Movement, blocks and creatures
- A block sent sliding kills the creatures in its way.
- The lid that flies off a countdown block carries whoever stands on it.
- The tank's gunner ducks when a creature comes by at the height of his head.
- The Eyeclops' ray treats each creature as the original does (some take it as a stomp, one not at all).
- Sliding off the foot of a slope, you fall instead of catching on the corner of the next block.
- The pair of creatures that comes apart at a blow goes up in a ball between the two, and only the hat falls (a third
  creature was drawn in its place).
- The headless thrower throws as often as it should, in its own colours; a bouncing ball lands on the edge of a pillar
  instead of turning back; chains of crumbling blocks run at the right pace.

### Pictures
- The weather of the original: in eight levels night falls as you play, with rain or snow, thunder and lightning in the
  mountains, and hail that hurts.
- The walking creatures are drawn a pixel lower and the player a pixel higher, as in the original.
- Where the background waves (water, hot air) its lines no longer smear at the left edge while the picture scrolls.
- Lightning bolts of a flying creature are drawn (they were yellow boxes); a flying machine's pilot jumps out as it is
  brought down; the eyes of the boss heads roll while a diamond power runs; some blocks beside slopes are drawn in front
  of the player; the winged dragon bursts in its own colours; a boss's head that is hit flashes instead of vanishing.
- Black is no longer see-through in the helmets waiting to be picked up.

### Sound
- Sounds of what comes out of the prize boxes, of the helmets, and of dying, as in the original.
- A note struck again on the same voice is heard again (it was silent after the first time).
- A creature's looping sound stops when it is killed or left behind.
- Missing sounds are heard (biting heads, the count after a level, the bosses among them), and three that went on until
  the level was left now stop.

### Controls and saving
- The F1 menu opens and is moved about with the keyboard and the first player's controller only.
- The analog stick crouches, crawls, slides and looks up, as the D-pad does.
- With running set to "always", Run and Start together use the diamond power and the Eyeclops ray again.
- The eyed helmet's wave is fired with Start while run is held, as in the original.
- A drill breaks prize boxes and ice; a pound on a sliding block throws the player up.
- The automatic save is made only on reaching another level: never when a game starts or a level starts over.

## Downloads

| System | File |
|---|---|
| Windows 10 / 11, 64-bit | `WildSide-v0.8.4-Windows-x64.zip` |
| Linux x86-64, glibc 2.35 or later | `WildSide-v0.8.4-Linux-x64.AppImage` |
| Linux, unpacked folder | `WildSide-v0.8.4-Linux-x64.tar.gz` |

## Getting started

1. Windows: unpack the zip and run `wildside-setup.exe`. Linux: make the AppImage executable
   (`chmod +x WildSide-*.AppImage`) and start it, or unpack the `.tar.gz` and run `./wildside`.
2. Drop your ROM on the installer, or click it to browse. It may be inside a zip, rar, 7z or tar.gz.
3. When the conversion is done, press **PLAY**.

In game, **F1** (or both sticks pressed) opens the WildSide menu.

## What is in it

- The whole game, from the Sega logo to the ending: all levels, enemies and bosses, the nine helmets and their powers,
  lives and continues, one or two players (in turn or at once), level cards and bonus screens, music and sound effects.
- Rewind: hold Backspace or L1 to go back up to 10 seconds.
- Quick save and load, five save slots and an automatic one, each with a picture, date and time.
- Rebindable keyboard and controller, always-run option, stick dead zone, vibration.
- Screen filters (CRT, scanlines, composite video, edge smoothing and more), brightness, contrast, separate volumes for music and
  effects.
- A `recomplauncher.json` for [RecompLauncher](https://recomplauncher.com).

## Known limits

- It is not identical to the original: long random games still drift apart, and some details are simplified or missing.
  The list is in
  [DIFFERENCES.md](https://github.com/SeventySixx/WildSide/blob/v0.8.4/docs/public/DIFFERENCES.md).
- On Linux it has only been tried under WSL: not yet on a real desktop, on a Steam Deck or with a controller.
- The RecompLauncher integration has not yet been tried in the launcher itself.

## Saves and settings

On Windows in `%APPDATA%\SeventySixx\WildSide`, on Linux in `~/.local/share/SeventySixx/WildSide`. Started by
RecompLauncher, they stay in the folder it gives the game.

## Licence

Copyright (C) 2026 SeventySixx. GPL-3.0-or-later, without warranty. Other people's software keeps its own licence
(`licenses.md`).

WildSide is an unofficial fan-made preservation project, not affiliated with, endorsed or sponsored by Sega or any
other rights holder.
