## Aimed Webs 2.0.0

Spider-Man can climb the web, web zips now go where you aim too, and zips to a point run on instead of stopping.

> Back up your saves before you try any mod.

### New: climb the web

- Hold the jump press in a swing and Spider-Man climbs the web hand over hand while the swing goes on. The animation is one the game ships but never plays.
- The body turns so that the web is always straight above Spider-Man, whichever way the web leans.
- **The jump press no longer jumps off the web:** in a swing it only climbs. Turn WEB CLIMB off to get the game's jump back.

### New: web zips toward the marker

- The web zip in the air is a burst of speed toward the marker, up and down as well as ahead, with Spider-Man's body along the line. It adds to the speed Spider-Man already has.
- It does not carry Spider-Man all the way: one web zip climbs 15 m at most. To reach the marker, zip to it (below).
- **Two hands:** the web strike press in the air, with nothing to strike, zips with both hands, one web to each side of the marker. A web strike always comes first.
- With no marker showing, a web zip does nothing, or is the game's own (ZIP FALLBACK).

### New: zips to a point

- The farther the point, the faster the zip: about 61 m/s at 100 m, 75 m/s at most (ZIP SPEED).
- **Run on from a zip:** hold the run, and a zip to a wall goes straight into a wall run, and a zip to a roof or the ground into a sprint. Part of the zip's speed carries over.
- Without the run held, a zip to a roof or the ground ends in the game's roll.
- **Dodge to let go:** dodging during a zip ends it, and Spider-Man falls with some of the speed.

### Changed

- New settings under **MODS > AIMED WEBS**: WEB CLIMB, WEB ZIPS, ZIP FALLBACK and ZIP SPEED. FALLBACK is now called WEB FALLBACK. Your saved settings carry over.
- Aimed Webs now reads three presses, jump, dodge and web strike, through the game's own actions, so they follow the game's bindings.

### Fixed

- Zips to a roof or the ground past the game's own range ended in a crawl.
- The marker could be limited to nearby walls when another script mod that casts rays, such as Wall Slingshot, was installed.

### Known issues

- Zips go to surfaces the game itself would not zip to; a surface Spider-Man cannot hold may end in a fall.
- Climbing while the web swings up past level, the web leaves the hands a little. A climb that starts with the web low ahead is done face down until the web is overhead.
- A run after a zip to the ground may now and then start slower than it should.
- A script mod that hooks the same game functions may leave a feature switched off. In particular, MatthX28's Slingshot mod must be loaded before Aimed Webs.
- Not tested yet: the web climb and the new zips without Definitive Swinging, on keyboard and mouse, and with ZIP FALLBACK or ZIP SPEED at GAME, or WEB ZIPS or WEB CLIMB off.

### Updating

Remove 1.0.0 from Overstrike, add the new `AimedWebs.script`, enable it and press **Install mods**.

### Requirements

- Marvel's Spider-Man Remastered, **`Spider-Man.exe` version exactly 4.0630.0.0**.
- Overstrike 1.8.1 with **Enable .script support** and **Add '-scripts' to commandline.txt** on.

### Credits

- Swing point and mover layouts from saltyb's Web Swing Controls (GPL-3.0).
- Ray method from Ilya Mezerowsky's SpidyVR (GPL-3.0).
- MinHook by Tsuda Kageyu.

### Files

SHA-256 of AimedWebs.script: b93c0d2e0beae0e414c2b9d2720edae9b5eadc509deba58bcbb6c809c3f97df6
