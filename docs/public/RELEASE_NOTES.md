# WildSide 0.7.0

Two players in the same level at once. WildSide is a native reimplementation in C++20 of a 16-bit Mega Drive platform
game, *Kid Chameleon*, for modern Windows and Linux. It is neither an emulator nor a static recompilation.

**The packages contain no game data.** You need a dump of your own cartridge (USA / Europe).

**Coming from 0.6.0:** you will be asked for your ROM once more, because the converted files have changed. Saves and
settings are kept.

## What is new

- **The diamond power** of the original, which was missing: with run held, press Start to spend 20 diamonds (50 for a
  stronger form) on an effect that depends on the helmet: gems that circle, hunt or rain down, a shield, slowed
  creatures, an extra hit point or a life.
- **The secret way out of level 4** of the original.
- Lightning bolts of a flying creature are drawn (they were yellow boxes); a flying machine's pilot jumps out as it is
  brought down, then walks about and can be stomped; the eyes of the boss heads roll while a diamond power runs; a few
  blocks beside slopes are drawn in front of the player; a drill breaks prize boxes and ice; a pound on a sliding block
  throws the player up.
- **Two at once**, chosen on the title screen: both players in the level, each with their own helmet and hit points,
  sharing lives (six to begin with), clock and score. Each has their own diamonds, and a box of one diamond may throw out up to five. One who falls (after the death is seen and four seconds pass) or is left behind comes back in a bubble. The bosses take more blows, and a setting in the F1 menu (co-op difficulty,
  hard at first) makes creatures a blow tougher and some of them faster. It needs at least one
  controller; with only one, the other player uses the keyboard. A screen before the game chooses who holds what.
- Games of two at once have their own save slots.
- A widescreen picture (16:9), on by default (the F1 Video menu turns it off): more of the level on either side, with enemies
  active over all of it. The demos play in it too. The introduction, the title screen, the choice of controls, the ending and the tally at a level's end fill the sides too; the other screens drawn for 4:3 stay in the middle.
- The analog stick now crouches, crawls, slides and looks up, as the D-pad does.
- The walking creatures (the green dragon among them) are drawn one pixel lower, as in the original: they no longer seem
  to stand just above the ground.
- In the levels where the background waves (water, hot air) its lines no longer smear at the left edge while the
  picture scrolls.
- The music and the sound effects are played apart: a sound no longer cuts the tune or another's sound.
- The player is drawn one pixel higher, as in the original: the soles no longer show under a rock column the player
  passes behind.
- Sounds of what comes out of the prize boxes, as in the original: the ten diamonds sound one by one; the 10000
  points are silent; an extra life sounds when it is touched; a helmet already worn is heard again; on a change the new
  helmet's sound comes once the old one is off, and losing a helmet has its own sound.
- Helmet sounds: the thrown axe is heard for as long as it flies, and as it hits a creature; the wall-clinging helmet is
  heard as it takes hold, and its kick off the wall is silent.
- Fixed: the eyed helmet's wave is fired with Start while run is held, as in the original (it was run and special).
- Dying: out of time, the alarm sounds again as in the original; a helmet worn by one who falls out of the level is heard
  to come off.
- Sounds: a note struck again on the same voice is heard again (it was silent after the first time), so that the
  rumble of the two-piece cannons keeps going and the music loses no repeated notes. The armoured hopper, the
  headless walker and the hopper sound when the original does.
- A creature's looping sound stops when it is killed or left behind (it went on until the player died).
- Black is no longer see-through in the helmets waiting to be picked up.
- The pair of creatures that comes apart at a blow does so as in the original: it goes up in a ball between the two, and
  only the hat falls (a third creature was drawn in its place, again each time one of the two died).
- Creatures put beside the original one by one: the headless thrower throws as often as it should, in its own colours;
  a bouncing ball lands on the edge of a pillar instead of turning back; chains of crumbling blocks run at the right
  pace; the turret's shot and the fireball's bounces are heard; the winged dragon bursts in its own colours; a boss's head that is hit flashes silver and white instead of vanishing
  and coming back.
- Sliding off the foot of a slope, you fall as in the original instead of catching on the corner of the next block.
- The weather of the original: in eight levels night falls as you play, with rain or snow, thunder and lightning in the
  mountains, and hail that hurts.
- Sounds that were missing are heard (the biting heads, the count after a level, the bosses among them), and three that
  went on until the level was left now stop. A boss's head turns for as long as in the original as it goes.

## Downloads

| System | File |
|---|---|
| Windows 10 / 11, 64-bit | `WildSide-v0.7.0-Windows-x64.zip` |
| Linux x86-64, glibc 2.35 or later | `WildSide-v0.7.0-Linux-x64.AppImage` |
| Linux, unpacked folder | `WildSide-v0.7.0-Linux-x64.tar.gz` |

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
  [DIFFERENCES.md](https://github.com/SeventySixx/WildSide/blob/v0.7.0/docs/public/DIFFERENCES.md).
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
