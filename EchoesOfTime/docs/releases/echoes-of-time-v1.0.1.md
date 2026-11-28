## Echoes of Time 1.0.1

Two time-based abilities from *Spider-Man: Edge of Time* for Marvel's Spider-Man Remastered, set entirely from the game's own Settings screen. A row at the top of the tab, **ABILITY**, picks which one the button uses (each keeps its own settings).

> Back up your saves before you try any mod.

### Fixed in 1.0.1

- **Controllers with Steam Input on.** D-pad Right did nothing when Steam Input was enabled for the game, because Steam hides the controller from the way the mod read it. The mod now also reads the game's own D-pad Right input, which works on every controller the game supports, Steam Input and the Steam Deck included. Keyboard **T** is unchanged.

### Hyper-Sense

- **Slow motion** on **T** or **D-pad Right**: three strengths from 0.2x down to 0.001x, and Spider-Man's own speed can be set to 1x, 1.5x, 2x or 3x while the world crawls.
- **After-images**: copies of the Spider-Man model, each in the exact pose Spider-Man had when it was made, left behind while slow motion is on. They fade out and vanish the moment slow motion ends.
- A row for everything: mode, look (the original, hologram, scanlines, red glow, flat grey, highlight, nine colours and RAINBOW), how long the copies last, how their opacity fades, starting opacity, spacing, flicker.
- **Presets**: a PRESET row applies one of the ini files in `Documents\Marvel's Spider-Man Remastered\EchoesOfTime\Presets\`. Eleven ship with the mod (Flash, Reverse Flash, Hologram Trail, Matrix, Shadow Clones and more). Copy a file to make or share your own.
- **Experimental rows**: clone drift, clone size over life, speed blur and speed streaks.
- Slow motion switches off on death, respawn, mission restart, checkpoint or level load, and quit to the main menu.

### Accelerated Decoy

- **D-pad Right** (or **T**) leaves **one** flickering copy of Spider-Man at the player's current position, in the same pose and suit. Enemies target the decoy before Spider-Man.
- Rows: duration (3 to 60 seconds), look (default: hologram), opacity, flicker (it also flickers out when it ends), player flicker (Spider-Man's own model flickers while the decoy is up), entry slow-motion, messages.
- It uses the game's own Holo Decoy suit power actor as the thing enemies target, hidden, and shows the copy in its place: its voice lines are muted and its effects hidden.
- The decoy is removed on death, respawn, mission restart, checkpoint or level load, and quit to the main menu.
- Enemies go for whoever has the most aggro, so an enemy standing right next to Spider-Man can still prefer Spider-Man over a decoy far away. Snipers ignore decoys, and bosses with their own targeting are not covered.

### Known issues

- One player using the game's Chinese text language did not see the ECHOES OF TIME tab in Settings. The cause is not known yet. If this happens to you, please send `EchoesOfTime.log` from the game's `scripts` folder: its `modmenu:` lines now say whether the tab was built.

### Requirements

- Marvel's Spider-Man Remastered, **`Spider-Man.exe` version exactly 4.0630.0.0**. On any other build the mod refuses to touch the game.
- Overstrike 1.8.1 with **Enable .script support** and **Add '-scripts' to commandline.txt** on.

### Files

SHA-256 of EchoesOfTime.script: __SHA256__
