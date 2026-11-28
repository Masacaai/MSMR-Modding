# Bugs

Reports from players and what is known about each. One-off oddities are records here (AGENTS.md rule 4); what recurs is fixed.

## 1. Controller does nothing with Steam Input on (fixed 2026-11-28, confirmed in game by the maintainer)

- **Reported:** 2026-11, by players of Echoes of Time and Endless Arena: D-pad Right (and every other pad control of the mods) did nothing when Steam Input
  was on for the game. The keyboard worked.
- **Cause:** the mods read the pad with `XInputGetState` and over HID. The game uses Steam Input natively (`SteamInput006`), and with Steam Input on, Steam keeps
  the pad from both. See [docs/internals/camera-time-and-input.md](../../docs/internals/camera-time-and-input.md#steam-input-read-the-games-actions-never-only-xinput-or-hid-2026-11-28).
- **Fix:** D-pad Right is also read as the game's own action `kEquipGadgetRight` (D-pad Right's binding in `HeroBindingsConfig`) through `common/game/actions.*`,
  counted only while no key or mouse button is held. XInput and HID stay as they were. The log says `input: game actions connected` at start.
- **To check in game:** Steam > the game's Properties > Controller > enable Steam Input, then D-pad Right in free roam toggles Hyper-Sense.

## 2. No ECHOES OF TIME tab in Settings, Chinese text language (open, one report, cause unknown)

- **Reported:** 2026-11, one player using the game's Chinese localization never saw the tab in the Settings screen.
- **Ruled out (static reading, 2026-11-28):** the tab path does not depend on the language. The game's tab builder (`exe+807740`) resolves the tab's texts through
  `exe+1749970`, which the menu library answers for its own tags; every row passes the game's per-setting filter (`exe+80cdd0` says yes to every id above 122, and ours
  start at 0x400); the Settings tab list (`configs/UIConfig/UISystemMenu.config`, `OptionsMenuTabs`) has no per-language entries; and the Chinese UI font
  (`ui/export/fonts/Font_Chinese.gfx`, "DFHeiW5-A-V-SONY", 16,079 glyphs) has every Latin letter and digit, so an English tab name can be drawn.
- **Not known:** whether the player's Echoes of Time loaded at all (its log was not sent), whether other mods' tabs showed, and whether "Chinese localization" was
  the game's own language setting or a community translation mod that replaces UI files.
- **Logging added:** for the first three openings of Settings, `EchoesOfTime.log` now has `modmenu: ECHOES OF TIME tab handed to the screen (N rows)` or
  `... NOT made by the game's builder`. With that line, a log from an affected player says whether the tab is lost in the game's builder or after it.
- **To check in game:** set the game's text language to Simplified Chinese, open Settings, look for the tab after the game's own, and read the `modmenu:` lines.
