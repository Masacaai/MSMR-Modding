# Platform layer, raw input and where settings are stored

Static pass over `Spider-Man.exe` 4.0630.0.0 (2026-11-29). **Read from the exe on disk and from the maintainer's own settings (read-only); nothing was run in game.**
Tags: `[RE]` read in the code, `[V]` read from a file or the registry on this machine, `[I]` inferred. Addresses are `exe+RVA`.
The action layer above all of this (named actions, binding maps, the recipe mods use) is in [camera-time-and-input](camera-time-and-input.md); this page is the layer under it.

## The `nx` platform table

`q[exe+7b11770]` is a 0xf0-byte table of the PC platform services, filled once by `exe+1ca1560` `[RE]`:

| offset | class | offset | class |
|---|---|---|---|
| `+0x00` | `NxAppImpl` | `+0x78` | `NxSteamImpl` (overlay, persona, remote storage, resume callbacks) |
| `+0x08` | `NxResourceLoaderImpl` | `+0x80` | (null) |
| `+0x10` | `NxAssertImpl` | `+0x90` | `NxMiniDumpImpl` |
| `+0x18` | `NxExceptionsImpl` | `+0x98` | `NxFailDialogImpl` |
| `+0x28` | `NxLogImpl` (vcall `+0x48` = printf-style log `(log, "Input", fmt, ...)`) | `+0xa0` | `NxGameWindowImpl` (focus flags at `+0xa0`, see ArkWeb notes) |
| `+0x30` | `NxSettingsImpl` (registry, below) | **`+0xa8`** | **`NxInputImpl`** (below) |
| `+0x38` | `NxLocalizationImpl` | `+0xb0` | `NxActionsImpl` |
| `+0x40` | `NxMonitorImpl` | `+0xb8` | `NxGameStateImpl` |
| `+0x48` | `NxDXGIImpl` | `+0xc0` | `NxLauncherImpl` |
| `+0x50` | `NxD3DImpl` | `+0xc8` | `NxBenchmarkImpl` |
| `+0x58` | `NxADLImpl` (AMD) | `+0xd0` | `NxConfigDialogImpl` |
| `+0x60` | `NxNvidiaImpl` | `+0xd8` | `NxUpscalerImpl` |
| `+0x68` | `NxSwapChainImpl` | `+0xe0` | `NxReflexImpl` |
| `+0x70` | `NxSystemInformationImpl` | `+0xe8` | `NxFfxImpl` |

Getter functions such as `exe+1ca1c10`, `exe+1ca1ce0`, `exe+1ca1d10` (log) and `exe+1ca1cc0` return entries of this table.

## `NxInputImpl`: devices, players and raw key states

`NxInputImpl` (vtable `exe+4f3c1b8`, 78 slots, 0x8a0 bytes, built by `exe+1cdd6e0`, initialised by slot 3 `exe+1ce0ff0` / `exe+1ce11c0`) `[RE]`.

**Raw key id space**, used by the state getter (slot 27, `exe+1cdfa70(input, keyId, player) -> state`) and by the registry bindings:

| ids | device | storage |
|---|---|---|
| `0x00..0xed` | keyboard, by **DirectInput scan code** (0x11 W, 0x1e A, 0x1f S, 0x20 D, 0x39 Space, 0x2a LShift) | u32 states at `input+0xf8 + id*4` |
| `0x12c..0x134` (300..308) | mouse buttons | `input+0x4c0 + (id-0x12c)*4` |
| `0x190..0x19d` (400..413) | pad buttons, XInput bit order: D-pad up/down/left/right, Start, Back, L3, R3, L1, R1, (2 unused), A, B, X, Y | the player's pad, `pad+0x10 + (id-0x190)*4` |
| `0x1f4..0x1fd` (500..509) | mouse axes | floats at `input+0x4e4` |
| `0x258..0x25f` (600..607) | pad analog: 0x258 L2, 0x259 R2, 0x25a/0x25b left stick X/Y, 0x25c/0x25d right stick X/Y | floats at `pad+0x48` |
| `0x3e8` (1000) | unbound | |

A button state is a small bit field: **4 = held, 2 = went down this frame, 1 = up**, 9 = released this frame (`exe+1d0d5e0`). Analog ids answer 4 when past a threshold.

**Players.** Twenty player records of 0x14 bytes at `input+0x690 + player*0x14`:

| field | meaning | getter / setter |
|---|---|---|
| `+0x0` | index of the player's pad in the pad table, -1 none | slot 19 `exe+1ce0930` / slot 20 `exe+1ce40d0` (logs "Assigned gamepad %d to player %d") |
| `+0x4` | **last-used device: 1 keyboard and mouse, 2 pad** | slot 21 `exe+1ce0950` |
| `+0x8` | allowed devices: 0 any, 1 keyboard and mouse only, 2 pad only | slot 17 `exe+1ce0970` / slot 18 `exe+1ce4140` |
| `+0xc` | byte: device changed (slot 24 `exe+1ce1e50`) | |
| `+0xd` | byte: pad changed (slot 25 `exe+1ce1e30`) | |

When player 0's last-used device changes, slot 18 and the update loop post a **`GamepadActive`** value (true or false) through another `nx` service (`exe+1ca1cc0`): that is the
switch the prompt glyphs follow. A mod that wants "is the player on a pad right now" reads `d[input+0x694]` (2 = pad) `[RE]`. Slots 62/63 (`exe+1ce08f0`) return the
player's pad object (`q[input+0x590 + index*8]`, or null).

**Pads.** `input+0x590` holds 20 pad pointers, filled in this order (`exe+1ce11c0`): 8 `GamepadWindowsInput` (only when the registry value `EnableWindowsGamingInput` is on), 4
`GamepadXInput`, 4 `GamepadSce` (when `EnableLibScePad`), 4 `GamePadSteam`. `input+0x630` counts connected pads. The byte `[exe+628da89]` turns XInput polling off when a
Windows.Gaming.Input Xbox pad is present (no double reading). Every pad derives from `nx::Input::NxGamepad` (base constructor `exe+1d0d520`):

| offset | field |
|---|---|
| `+0x08` | byte: changed this update |
| `+0x09` | byte: connected |
| `+0x0c` | u32 set from the system at start |
| `+0x10..+0x44` | 14 button states (ids 0x190..0x19d) |
| `+0x48`, `+0x4c` | L2, R2, 0..1 |
| `+0x50`, `+0x54` | left stick X, Y, -1..1 |
| `+0x58`, `+0x5c` | right stick X, Y |
| `+0x68..+0x6b` | dead zone on, per axis group (L2, R2, left stick, right stick); default 1 |
| `+0x6c..+0x6f` | rescale outside the dead zone, same order; default 1 |
| `+0x70` | trigger dead zone, raw units (XInput: 30) |
| `+0x74`, `+0x78` | left / right stick dead zone radius, raw units (XInput: 7849 and 8689, Microsoft's documented values) |
| `+0x7c..+0x88` | four rumble motor levels (floats); `+0x8c` dirty byte, pushed by the pad's vtable `+0x18` |
| `+0x90` | **pad type**, index into the name table at `exe+4f3bc60`: 0 XInput Device, 1 DualShock (SCE), 2 DualSense (SCE), 3 Steam Input, 4 Oculus Touch, 5 Vive, 6 Switch (WGI), 7 Xbox 360 (WGI), 8 Xbox One (WGI), 9 Xbox One S (WGI), 10 DualShock (WGI), 11 DualSense (WGI), 12 none |
| `+0x94` | backend: 0 XInput, 1 Windows.Gaming.Input, 2 SCE, 3 Steam |
| XInput only: `+0xa0` name "XInput", `+0xa8` last packet number, `+0xac` XInput user index | |

**Dead zones** (XInput update `exe+1d16780` -> axis helper `exe+1d16230`) `[RE]`: sticks use a **radial** dead zone: zero unless x²+y² > r², then
`v - v/|v|*r` scaled by `1/(32767 - r)` and clamped to -1..1. Triggers: `(raw - 30) / 97`, clamped to 0..1, so **a trigger reads 1.0 from about half travel** (raw 127 of 255);
without the dead zone the trigger is `raw/127` and is not clamped. A change smaller than 1e-5 does not count as input.

**Changing them from a mod** (vtable slots of `NxInputImpl`, all take the pad table index, not the player) `[RE]`:
- slot 64 `exe+1ce3f90(input, padIndex, axisGroup 0..3, u8 enable, u8 rescale)`: dead zone on/off and rescale per group. The radii have no setter: write `pad+0x70/+0x74/+0x78`.
- slot 65 `exe+1cdf7f0(input, padIndex, motor 0..3) -> float`, slot 66 `exe+1ce4040(input, padIndex, motor, float level)` (clamped at 0): rumble.
- slots 67, 68, 69 forward to the pad's own vtable `+0x20`, `+0x38` (three bytes and a flag: the light bar colour on PlayStation pads `[I]`), `+0x40`.

Steam Input pads read the same fields, but Steam applies its own dead zones first; `GamePadSteam` (`exe+1d10440`) keeps action-set handles at `+0xa8` `[I]`.

## Where settings live

| What | Where | Format |
|---|---|---|
| Graphics | `HKCU\Software\Insomniac Games\Marvel's Spider-Man Remastered\Graphics` | DWORD values: `TextureQuality`, `ShadowQuality`, `FOVCorrection` (1150 = the field-of-view slider), `UpscaleMethod`, `RTReflections`, `HDRPaperWhite`, window placement... `[V]` |
| **Keyboard and mouse bindings** | `...\Marvel's Spider-Man Remastered\Input` | `<Name>_1` and `<Name>_2` (primary, secondary) per logical button; value = raw key id from the table above (scan code, 300+ mouse, 1000 unbound). Also `EnableMouseSmoothing`, `EnableLibScePad`, `EnableWindowsGamingInput`, `dualsense_emulation_vibstrength` `[V]` |
| Language | `...\Marvel's Spider-Man Remastered` | `TextLanguage`, `englishVO`, `FirstRun` `[V]` |
| Player preferences | `Documents\Marvel's Spider-Man Remastered\<SteamID>\-userprefs.save` | a DAT1 with one serialized section: audio volumes, subtitles, `CameraInvertX/Y`, `LookSensitivity`, `MouseControlNormal`/`MouseControlAiming {SensitivityFactorX/Y, InvertX/Y}`, `RumbleEnabled`, `UIAdjustX/Y/W/H` (safe area), `NewGamePlusUnlocked`, `LastSlot`, `RecentTipHashes`... `tools/assets/savedump.py` decodes it `[V]` |
| Progress | `slot<N>-s.save`, `slot<N>-s-manual-<M>.save`, `.backupNN` (format strings at `exe+38f1b58`, `exe+4e5cd00`) | see [systems-map](systems-map.md) "The save file" |

The binding names are a table at `exe+3cf7d90` (16-byte rows `{u32 logical button, u32 default glyph id, char* name}`): `DPad_Up/Down/Left/Right`, `Button_A/B/X/Y`,
`Left_Bumper`, `Right_Bumper`, `Left_Trigger`, `Right_Trigger`, `LeftStick_Press`, `RightStick_Press`, `Button_Back`, `Button_Start`, `Mkb_LeftStick_Up/Down/Left/Right`,
`Mkb_Custom_00..09`. The default key for each keyboard logical button follows at `exe+3cf7f70` as `{u32 logical button, u32 raw key}` pairs. `exe+16c3ca0` builds the
per-frame pad-and-keyboard snapshot from these (it reads `NxInputImpl` slots `+0xb8` connected, `+0xd8` button state, `+0xe0` analog value, and, for a Steam pad, the Steam
action sets `Player_Camera_Joystick`, `Player_Movement`, `SteamInput_StickPadGyro_00`); `exe+16c47a0` is the matching load step. The menu side is the `SettingsKeyBinding` /
`kOptionType_KeyBinding` option with the `ResetKeyBinding`, `ResetKeyBindingSlot`, `ClearKeyBinding` messages (`exe+945f0`, `exe+97820`).

So a mod can **read the player's keyboard bindings without hooking anything** by reading the registry: e.g. `Button_X_1 = 301` means melee is the left mouse button
(this machine's values: Space = jump, LShift = R2 swing, mouse 301 = melee, 302 = L2 aim). Writing those values changes bindings for the next start `[I]`.
