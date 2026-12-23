# Aimed Webs

Webs and web zips that go where you aim, for Marvel's Spider-Man Remastered (PC, `Spider-Man.exe` 4.0630.0.0 only).

- **Marker:** a marker shows the point the camera is aimed at, on walls, roofs and ledges, up to 150 m away.
- **Webs to the marker:** in the air, a web attaches at the marker.
- **Climb the web:** hold the jump press in a swing and Spider-Man climbs the web hand over hand, with an animation the game ships but never plays.
- **Web zips toward the marker:** the web zip in the air is a burst of speed toward the marker, up and down as well as ahead, with Spider-Man's body along the line.
- **Two-handed zips:** the web strike press in the air, with nothing to strike, zips toward the marker with both hands.
- **Zip to the marker:** the game's zip-to-point press zips Spider-Man to the marker, landing on the surface there at any angle.
- **Speed that fits the distance:** zips to far points start with a stronger burst.
- **Run on from a zip:** hold the run and a zip to a wall goes straight into a wall run, and a zip to a roof or the ground into a sprint.
- **Dodge to let go:** dodging during a zip to a point ends it, and Spider-Man falls with some of the speed.

Everything is set in **MODS > AIMED WEBS** (pause menu). Aimed Webs works on its own; it is made to run beside saltyb's **Definitive Swinging**, which keeps
the triggers, the web hold and the hand animations while Aimed Webs chooses where the webs go.

## Install

1. Install Overstrike 1.8.1 and, in its settings for the game, turn on **Enable .script support** and **Add '-scripts' to commandline.txt**.
2. Add `AimedWebs.script` to Overstrike, enable it and press **Install mods**.

Back up your saves before you try any mod.

## Settings

| Row | Choices |
|---|---|
| **MARKER** | |
| AIMING | on (default) / off. Off: webs and zips are the game's own, and of the rows below only WEB CLIMB still does something |
| REACH | 40, 60, 100 (default) or 150 m: how far away the marker can land |
| **SWINGING** | |
| WEB FALLBACK | NO FALLBACK (default) / GAME: what a web in the air does when no marker is showing. NO FALLBACK fires nothing, so every web goes where you aim |
| MINIMUM HEIGHT | ANY (default), 1, 3 or 6 m above Spider-Man: how high a marker must be to take a web. A lower marker still takes a zip |
| WEB CLIMB | on (default) / off. On: holding the jump press in a swing climbs the web, and there is no jump off the web. Off: the jump press in a swing is the game's own |
| **ZIPPING** | |
| WEB ZIPS | on (default) / off. On: the web zip in the air is a burst of speed toward the marker. Off: web zips are the game's own |
| ZIP FALLBACK | NO FALLBACK (default) / GAME: what a web zip does when no marker is showing. NO FALLBACK does nothing; GAME zips straight ahead as usual |
| WALL ZIPS | on (default) / off. Off: the zip press does nothing at the marker (the game's own ledge zips still work), and the marker shows only in the air |
| ZIP SPEED | DISTANCE (default) / GAME, for zips to a point. DISTANCE: about 36 m/s to a point 30 m away, 61 m/s at 100 m, 75 m/s at most |

Choices are saved to `Documents\Marvel's Spider-Man Remastered\AimedWebs\AimedWebs.ini`. Log: `scripts\AimedWebs.log` in the game folder.

## The marker

The marker is the game's own zip-to-point marker. Each frame it goes to the first of these that applies:

1. a ledge, wall or perch point the game found itself, **if** it lies near the centre of the screen (within 12 degrees of where the camera looks) and within REACH;
2. otherwise, the point the camera is aimed at, found with a ray up to REACH away.

The game's own targets are found from Spider-Man's movement and the stick, not from the camera, so they can lie beside or behind Spider-Man; off-centre ones are
passed over. Within 40 m the game's wall test also finds walls; REACH 40 uses that test alone.

With WALL ZIPS off, the marker shows only when something can go to it: Spider-Man in the air and, with WEB ZIPS off as well, the point at least MINIMUM
HEIGHT above Spider-Man.

## Webs

In the air, each web attaches at the marker. The game (or Definitive Swinging) still picks the hand and plays the swing; only the point changes. With no
marker showing, WEB FALLBACK decides: no web, or the game's own point.

## Climbing the web

Hold the jump press (Cross / A by default) in a swing and Spider-Man climbs the web hand over hand, 6 m/s, up to 3 m from its end. The swing goes on meanwhile, on a
shorter and shorter web. Spider-Man's body turns so that the web is straight above it, which is what the animation is made for. Letting go of the press ends the climb;
the swing itself still ends as it always does.

The jump press does nothing else in a swing: there is no jump off the web, since there is nothing in the air to push off from. WEB CLIMB off brings the game's jump back.

## Web zips

The web zip in the air is a burst of speed toward the marker: about 12 m/s on top of Spider-Man's speed (up to 60 m/s; a faster Spider-Man keeps the speed),
along the line to it, up or down. It does not carry Spider-Man there: one zip climbs half the way up, 15 m at most. Getting to the marker is what the
zip to a point is for. The camera and the animations stay the game's. Zips closer than 4 m are the game's own.

**Two hands:** the web strike press (Triangle / Y by default) in the air, with nothing to strike, zips toward the marker with both hands, one web to each side of
it. A web strike always comes first: with an enemy, a vehicle or a chase target the game would strike, or one there half a second ago, the press stays the
game's. The jump press always zips with one hand.

## Zips to a point

The zip uses the game's own zip-to-point press, whatever it is bound to (Definitive Swinging moves it), on the ground and in the air. Spider-Man lands on
the surface facing it, so zips to walls at an angle and to far points stick.

A zip to a roof or the ground ends in the game's roll. With the run held (R2 / RT by default), a zip to a wall ends in a wall run at once, and a zip to a
roof or the ground in a sprint if the stick is pushed; otherwise it rolls.
Part of the zip's speed (60%, at most 30 m/s) goes on into the run and fades to the run's own speed; a zip along a wall also turns the wall run its way.

Dodging lets go of any zip to a point, the game's own ledge zips included. A press during the wind-up lets go as the flight starts.

## Known limits

- Zips go to surfaces the game itself would not zip to. A zip to a surface Spider-Man cannot hold (glass, a sign) may end in a fall.
- The game's own ledge zips still use the game's own ledges, wherever they are.
- With the fallbacks at NO FALLBACK, a web or web zip with no marker showing does nothing, by design.
- When the web swings up past level, the body stops just short of level and the web leaves the hands a little.
- A climb that starts with the web low ahead of Spider-Man is done face down until the web is overhead.
- A web zip to a point almost straight above climbs, but barely moves across.
- The mod is built around Peter Parker. Story sections played as other characters are untested.
- Not tested in 2.0.0: the web climb and the new zips without Definitive Swinging, on keyboard and mouse, and with ZIP FALLBACK or ZIP SPEED at GAME or WEB ZIPS off.

## Compatibility

- **Definitive Swinging** (saltyb): made to run beside it; checked together.
- **Wall Slingshot** and other script mods that cast the same physics rays could leave Aimed Webs with no camera point, so the marker only landed on
  nearby walls. 2.0.0 fixes the two causes found (its own hook under another script's, and two scripts hooking at the same moment). If the marker still only
  lands on nearby walls, load Aimed Webs below the other mod in Overstrike.
- Another script mod that hooks the swing point or the zip may leave a feature switched off; the log says which.

## How it works

| File | What |
|---|---|
| `src/marker.*` | Choosing the marker point, showing it, and the zip to it |
| `src/swing.*` | Webs in the air to the marker point |
| `src/climb.*` | Climbing the web: the press, the pull, the animation and the body along the web |
| `src/webzip.*` | Web zips toward the marker: target, webs, heading and launch |
| `src/tilt.*` | The body along a web zip's line, and the transform hooks the climb shares |
| `src/pointzip.*` | Zip-to-point speed, the dodge that lets go, and running on after landing |
| `src/settings.*`, `src/menu.*` | MODS > AIMED WEBS |

Rays come from the repository's shared `common/game/rays`. The game knowledge behind it is in [docs/internals](../docs/internals/README.md), mostly
[web moves and afterimages](../docs/internals/web-moves-and-afterimages.md).

For testing, lines written to `Documents\Marvel's Spider-Man Remastered\AimedWebs\command.txt` run commands (`find`, `mark <text>`, `state`); results go to the log.

## Build

`build.cmd` builds and packs `AimedWebs.script` and copies it to Overstrike's Mods Library.

## Credits

- The swing point hunter's layout and the mover's airborne flag are from **saltyb's Web Swing Controls** v0.4.4 (GPL-3.0). Thanks to saltyb, whose
  Definitive Swinging this mod was made to sit beside.
- The ray casting method is from **Ilya Mezerowsky's SpidyVR** (https://github.com/IlyaMez/SpidyVR, GPL-3.0). The menu tab uses the repository's shared
  `common/modmenu`, which follows the same author's method.
- MinHook by Tsuda Kageyu.
