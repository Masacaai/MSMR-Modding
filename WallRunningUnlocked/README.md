# Wall-Running Unlocked

Wall running in every direction and a wall slide for Marvel's Spider-Man Remastered (PC, `Spider-Man.exe` 4.0630.0.0 only).

- **Free wall run:** wall runs go in any direction, downward included, steered relative to the camera, with the climbing run animation throughout.
- **Wall slide:** holding dodge on a wall, clinging or mid-run, slides Spider-Man down it; jump launches off.

Both are set in **Settings > WALL-RUNNING UNLOCKED**, and each has its own switch.

## Install

1. Install Overstrike 1.8.1 and, in its settings for the game, turn on **Enable .script support** and **Add '-scripts' to commandline.txt**.
2. Add `WallRunningUnlocked.script` to Overstrike, enable it and press **Install mods**.

Back up your saves before you try any mod.

## Settings

| Row | Choices |
|---|---|
| FREE WALL RUN | on (default) / off. Off is the game's own wall running, animations included |
| WALL SLIDE | on (default) / off |

Choices are saved to `Documents\Marvel's Spider-Man Remastered\WallRunningUnlocked\WallRunningUnlocked.ini`. Log: `scripts\WallRunningUnlocked.log` in
the game folder.

## Free wall run

The stick is read against the camera on the wall's plane, so forward means "forward on screen", downward included. As a run starts downward from a crawl,
the camera is held for about a second; the camera stick or the mouse takes it back at once. A landing from a swing plays the game's sideways intro before Spider-Man
turns into the run.

## Wall slide

Hold dodge while clinging to or running on a wall to slide down it. The movement stick or keys move Spider-Man across the wall, and jump launches away
from it, at any point of the slide or as it ends. Letting go while still holding the wall-run button carries on running. Ledges and corners end a slide as they end a
wall run.

A slide that starts out of a wall run takes the side the run was leaning to, so it can face the other way from a slide started from a crawl.

With the wall slide on, dodge no longer jumps off walls (jump still does). The slide works on controller and on keyboard and mouse, and follows the
game's own dodge binding.

## Known limits

- The body can clip into the wall during some turns, and pulling backward at the start of a run from a downward-facing crawl does not always turn cleanly.
- The camera may need turning by hand after a corner. [Fresh Perspectives](../FreshPerspectives/README.md) has a camera that treats the wall as the floor.
- As a downward run starts from a crawl, the camera is held for about a second. The camera stick or the mouse releases it early (the mouse since the
  Steam Input fix of 2026-11-28, which reads the game's own camera input; not yet checked in game).
- The mod is built around Peter Parker's animations. Story sections played as other characters are untested.

## Compatibility

Mods that replace the same wall-run animations are overridden while FREE WALL RUN or a wall slide is on. The mod is meant to run alongside Fresh
Perspectives. Another script mod that hooks the same game functions may leave one of the features switched off; the log says which.

## How it works

| File | What |
|---|---|
| `src/wallrun.*` | Steering, body orientation and the downward limit |
| `src/clips.*` | Swapping wall-run animations in memory; no game files are changed |
| `src/slide.*` | The wall slide: input, start and jump |
| `src/camerahold.*` | Holding the camera as a downward run starts |

The game knowledge behind it is in [docs/internals](../docs/internals/README.md).

## Build

`build.cmd` builds and packs `WallRunningUnlocked.script` and copies it to Overstrike's Mods Library.

## Credits

- The camera method used to hold the view (the follow camera's commit) is from **Ilya Mezerowsky's SpidyVR**
  (https://github.com/IlyaMez/SpidyVR, GPL-3.0). The Settings tab uses the repository's shared `common/modmenu`, which follows the same author's method.
- MinHook by Tsuda Kageyu.
