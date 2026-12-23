# Nexus text for 2.0.0

## Main page description

Description

Aimed Webs sends webs and web zips where the camera is aimed in Marvel's Spider-Man Remastered. A marker shows the point the camera is aimed at, on walls, roofs and ledges up to 150 m away; webs in the air attach there, web zips are a burst of speed toward it, and the zip-to-point press zips Spider-Man there, landing on the surface at any angle. In a swing, Spider-Man can also climb the web hand over hand.

It is made to run beside saltyb's Definitive Swinging, which keeps the triggers, the web hold and the hand animations while Aimed Webs chooses where the webs go. It also works on its own.

Aimed Webs uses the game's own actions, whatever they are bound to: the jump, web zip, zip-to-point, web strike, run and dodge presses.


Installation instructions

1. Back up your saves.
2. In Overstrike's settings for the game, turn on "Enable .script support" and "Add '-scripts' to commandline.txt".
3. Add "AimedWebs.script" to Overstrike and enable it. When updating, remove the old version first.
4. Press "Install mods".
5. Set it up in the pause menu under MODS > AIMED WEBS.

To uninstall, untick the mod in Overstrike and press "Install mods" again.


Main features

Marker
- A marker at the point the camera is aimed at, up to 150 m away.
- Ledges, walls and perches the game finds itself are used when they sit near the centre of the screen; off-centre ones are passed over, so the marker follows the aim.

Webs
- In the air, every web attaches at the marker.
- With no marker showing, a web fires nothing, or takes the game's own point (WEB FALLBACK).
- A minimum height keeps webs off points that are too low.

Web climb (new in 2.0.0)
- Hold the jump press in a swing and Spider-Man climbs the web hand over hand, with an animation the game ships but never plays.
- The swing goes on while Spider-Man climbs, and the body stays in line with the web.
- In a swing the jump press only climbs; there is no jump off the web. Turn WEB CLIMB off to get the game's jump back.

Web zips (new in 2.0.0)
- The web zip in the air is a burst of speed toward the marker, up and down as well as ahead, with Spider-Man's body along the line. To reach the marker, zip to it.
- The web strike press in the air, with nothing to strike, zips with both hands. A web strike always comes first.
- With no marker showing, a web zip does nothing, or is the game's own (ZIP FALLBACK).

Zips to a point
- The game's zip-to-point press zips Spider-Man to the marker, near or far, and Spider-Man sticks to the surface at any angle.
- New in 2.0.0: the farther the point, the faster the zip.
- New in 2.0.0: hold the run, and a zip to a wall goes straight into a wall run, and a zip to a roof or the ground into a sprint, with part of the zip's speed.
- New in 2.0.0: dodge during a zip to let go of it.
- Wall zips can be switched off; the marker then shows only where a web can go.

Settings (MODS > AIMED WEBS)
- AIMING: the marker, webs and zips on or off.
- REACH: 40, 60, 100 or 150 m.
- WEB FALLBACK: NO FALLBACK or GAME, for a web with no marker showing.
- MINIMUM HEIGHT: ANY, or 1, 3 or 6 m above Spider-Man.
- WEB CLIMB: climbing the web with the jump press in a swing, on or off.
- WEB ZIPS: web zips toward the marker on or off.
- ZIP FALLBACK: NO FALLBACK or GAME, for a web zip with no marker showing.
- WALL ZIPS: zips to a point at the marker on or off.
- ZIP SPEED: DISTANCE or GAME, for zips to a point.


Requirements

- Marvel's Spider-Man Remastered on PC, version 4.0630.0.0.
- Overstrike (made with version 1.8.1) with .script support on.
- Recommended: Definitive Swinging by saltyb.


Compatibility

- Definitive Swinging: made to run beside it, and tested together.
- Wall Slingshot and other script mods that cast rays the same way: 2.0.0 fixes a clash that left the marker on nearby walls only. If that still happens, load Aimed Webs below them in Overstrike.
- A script mod that hooks the same game functions may leave a feature switched off; the log (scripts\AimedWebs.log in the game folder) says which.


Shout outs

- saltyb, for Definitive Swinging, and for Web Swing Controls (GPL-3.0), whose swing point and mover layouts Aimed Webs uses.
- Ilya Mezerowsky, for SpidyVR (GPL-3.0), whose ray casting method Aimed Webs uses, and whose menu method the MODS menu follows.
- Tkachov, for Overstrike and its .script support.
- Tsuda Kageyu, for MinHook.

Source code (GPL-3.0): https://github.com/Masacaai/MSMR-Modding/tree/main/AimedWebs

## Changelog (Nexus "Change log", version 2.0.0)

- Hold the jump press in a swing to climb the web. It replaces the jump off the web; WEB CLIMB off brings that back.
- Web zips in the air are a burst of speed toward the marker, up and down too, with Spider-Man's body along the line.
- Two-handed zips on the web strike press when there is nothing to strike.
- Zips to a point are faster the farther they go (ZIP SPEED).
- Hold the run to go straight from a zip into a wall run or a sprint, with part of the zip's speed.
- Dodge to let go of a zip to a point.
- Zips to roofs and the ground end in a roll again instead of a crawl.
- Fixed the marker landing on nearby walls only when another script mod that casts rays was installed.
- New settings: WEB CLIMB, WEB ZIPS, ZIP FALLBACK, ZIP SPEED. FALLBACK is now WEB FALLBACK.
- Not tested yet: the web climb and the new zips without Definitive Swinging, on keyboard and mouse, with the GAME choices for zips, or with WEB CLIMB off.

## File description (Files tab)

Aimed Webs 2.0.0 for game version 4.0630.0.0. Remove the old version in Overstrike first.
