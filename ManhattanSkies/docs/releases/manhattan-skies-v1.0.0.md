## Manhattan Skies 1.0.0

Time of day, sky, sun, fog and atmosphere-mod control for Marvel's Spider-Man Remastered, set entirely from the game's own Settings screen (pause menu > SETTINGS > **MANHATTAN SKIES**).

> Back up your saves before you try any mod.

### Time and sky

- **TIME OF DAY**: the game's seven lighting modes, including **Early Morning** (the opening mission's dawn) and the overcast looks the game's own option never offers. Changes happen without a loading screen, are remembered across launches, and story missions use them too.
- **SKY STYLE / SKY VARIANT**: any of the game's **124** skies on top of the time of day, for example a Sunset sky over Day lighting, or a cutscene sky in the open world.

### Atmosphere mods

- **Atmospheres folder**: atmosphere mods (`.smpcmod`, and `.modular` files whose options replace the Day, Early Morning, Sunset, Night or Overcast atmosphere) placed in `Documents\Marvel's Spider-Man Remastered\ManhattanSkies\Atmospheres\` are read when the game starts. Nothing in the game's files is replaced, so mods that replace the same atmosphere no longer conflict.
- **ATMOSPHERE**: for each time of day, the game's own atmosphere or any mod found for it (up to 31 per time of day). The sky and the world lighting switch together.
- Atmosphere mods are shown as their authors made them. Rows set by the player (sun, fog, image) still apply on top.

### Dynamic cycle

- **DYNAMIC CYCLE**: a full day on repeat (2 to 60 minutes per day): Early Morning, Day, Sunset, Night. The sun travels across the sky, one day in four is overcast, and each phase can bring a random sky and a random sun strength, fog density, fog distance and haze. Every phase runs its full length, the cycle pauses with the game, and it continues from where it stopped on the next launch.
- **CYCLE ATMOSPHERES**: the cycle also picks among the installed atmosphere mods for each phase. An ATMOSPHERE chosen by the player still wins over the random pick.

### Sun, fog and image

- **SUN**: direction, height, color, color amount (a full replacement down to a faint tint) and brightness, including OFF for no direct sunlight.
- **FOG**: density, distance, color and color amount; **HAZE** for the white distance veil.
- **AMBIENT LIGHT / AMBIENT COLOR** (experimental): a fill light that lifts shadows independently of the sun.
- **EXPOSURE**, **COLOR FILTER** and **CLOUDS**.

### Presets

- **PRESET** applies one of the ini files in `Documents\Marvel's Spider-Man Remastered\ManhattanSkies\Presets\`. **26** ship with the mod (Warm Night, Golden Hour, Blue Hour, Noir, Neon Dusk, Fog Bank, Misty Dawn, Ember Sunset and more), built from the game's own skies. Copy a file to make or share a preset. **CUSTOM** keeps the player's own unsaved settings.
- **Y** on the tab resets every sky row; **X** resets one row.

### Requirements

- Marvel's Spider-Man Remastered, **`Spider-Man.exe` version exactly 4.0630.0.0**. On any other build the mod refuses to touch the game.
- Overstrike 1.8.1 with **Enable .script support** and **Add '-scripts' to commandline.txt** on.
- For the Atmospheres folder only: **at least one mod that replaces game files** (a `.smpcmod`, for example) installed through Overstrike. Without one, the ATMOSPHERE row reads NEEDS AN OVERSTRIKE MOD and everything else works.

### Files

SHA-256 of ManhattanSkies.script: __SHA256__
