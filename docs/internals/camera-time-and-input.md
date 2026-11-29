# Time, camera and input

## Time, camera and input

- **Time scale**: the `TimeScaleSystem` static at `exe+621b890` (current scale at `+0x18`). Start a scale change with exe+19bbaa0
  `(sys, channel, target, rate, name, mode)` on channel 5, as `TimeScaleAction` does for scripted slow motion. `timescale::Set`,
  `Freeze` (not exactly 0, to avoid divisions), `Unfreeze`. Used for reward-pick freeze, the abandon prompt, and slow-mo at death. **[verified]**
- **Screen fade**: `ScreenFadeAction` exe+205bb20 -> `MsgSend` exe+2142440 with message types at `exe+7c50c80` (fade out) and
  `exe+7c50c78` (fade in), payload `{float seconds, u8 0}`. `hud::FadeOut/FadeIn`. **[verified]**
- **Camera**: its address was never found directly (`camscan` finds float3 positions by memory scan). Spawn logic uses the hero position plus a
  camera cone of about 78 degrees, taken from the hero heading, to keep spawns out of view. **[?]** for exact FOV.
- **Swing camera configs** (2026-11-27): the loaded `HeroSwingCameraConfig` objects use the DDL offsets (`recon/ddl_types_4.0630.txt`): follow distance `+0x2c` (negative),
  `FOVBase/BoostMin/BoostMax/SpeedMin/SpeedMax` `+0x40..+0x50`, roll max `+0x270`; vtable `exe+3acbc80`. Nine objects were in memory (copies of the outdoor, indoor and calmer
  sets); writing distance and FOV base to all of them changed the camera in free roam, no reload needed. **[verified]** Copies can be freed during play: check the vtable before
  every write. A follow-distance write in the middle of a swing, fall or web zip moves the camera by the next 32 Hz sample, with no easing (a mod must ease the value
  itself). **[verified]** Whether the other fields apply mid-swing, and which copy is live, are **[?]**.
- **Spider-Man's current move** shows in the hero entity's component list: `HeroState<Name>` / `HeroState<Name>Local` components are added and removed on each transition
  (`Swing`, `SwingJump`, `Fall`, `Jump`, `WebZip`, `WallRunMove`, `Idle`, `Run`, ...). Polling at 32 Hz sees them. **[verified]**
- **FOV in the view record**: `2*atan(float at view+0x404)` in degrees reads 74.8 standing still (config base 75) and about 130 at swing speed; in a 3-minute stock recording it
  stayed near that ceiling for most of every swing. The axis and exact meaning of the field are inferred. **[?]**
- **Camera reference frame** [RE, not run]: `exe+914720` (`HeroCameraManager`) calls `exe+1e1e630(mover, const float3* forward, const float3* up, int flags=3)` on the
  follow camera mover: world axes normally, the axes of a `CameraOrientationVolume` blended in while the hero is inside one (with `RequireMatchingCharacterOrientation`,
  only if the hero's up is within a dot of 0.5 of the volume's). The frame is at `mover+0x200` (right, up, forward, 3 x float3; getter `exe+1e1e520`). The setter makes
  forward perpendicular to up; flag 1 recomputes the view's yaw (`mover+0x2b4`) and flag 2 its pitch (`+0x2b8`) so the view stays put in the world, and with 0 the
  view turns with the frame. `this+0x28c` in the same function is a hero locator's position (name hash `0x6fa4c3e9`), not an up vector.
- **Input**: keyboard via `GetAsyncKeyState` (game focused only), Xbox pads via XInput, PlayStation pads over HID (`psinput.cpp`: face buttons `0x10` square,
  `0x20` cross, `0x40` circle, `0x80` triangle on one byte, D-pad hat in the low nibble), and **every pad, Steam Input included, through the game's own actions**
  (`common/game/actions.h`, next section). XInput and HID alone are not enough: see "Steam Input" below. `input::Glyph/Name` name the button for the last-used device.

## Steam Input: read the game's actions, never only XInput or HID (2026-11-28)

**The problem [user reports, 2026-11]:** with Steam Input on for the game, every controller control of Endless Arena, Echoes of Time and the other mods did
nothing (keyboard still worked). The game is a native Steam Input title: the exe carries `SteamInput006`, the `GamePadSteam` backend, `SteamInputHandler` and
`showSteamInputControllerConfig` [RE]. With Steam Input on, the game gets the pad from Steam's API, and Steam keeps the physical pad away from other readers, so
`XInputGetState` and our HID reader see nothing. The old comments saying "XInput covers anything Steam Input presents as one" were wrong for this game.

**The fix:** read controls as the game's named actions (`exe+169a690` / `exe+1697fa0`, section below). The action layer sits above every backend (XInput, the
DualSense layer, Steam Input, the Deck, keyboard and mouse with the player's bindings), so one read works everywhere. `common/game/actions.*` hooks the lookup once
per DLL (it chains with other scripts' hooks), learns the hero's controller from the game's own `kRoll` question, and while the game asks that controller
anything, reads a fixed set of actions with references of its own (about 60 readings a second, fresh for 250 ms). Mods keep their XInput/HID reads as well
and OR the sources before edge detection. The actions answer the keyboard and mouse too (left click is `kMelee`), so a mod that wants "a controller button"
checks `actions::KeyboardOrMouseHeld()` first. **`[verified]`**: the maintainer confirmed in game on 2026-11-28 that Steam Input pads work with it (the lookup-with-own-reference method was
already verified by Wall-Running Unlocked's dodge read, table below).

**Default pad bindings** (`[RE]`: `HeroBindingsConfig`'s static table, built at `exe+a4a00..a8700`; each entry stores the action's enum index, its name hash and a
16-byte binding whose first dword is the logical button, 1-4 D-pad up/down/left/right, 5-8 Cross/Circle/Square/Triangle):

| Button | Action(s) |
|---|---|
| Cross / A (5) | `kJump`, `kWebZip`, `kInventorySelect` |
| Circle / B (6) | `kRoll`, `kExit`, `kSpiderTracer`, `kDropExternal` |
| Square / X (7) | `kMelee`, `kWebStruggle`, `kWallCrawlCorner` |
| Triangle / Y (8) | `kInteract`, `kWebStrike`, `kWebYankBot`, `kWebTunnel`, `kWebZipVent`, `kPlaceIntelTower` |
| D-pad Up / Down / Left / Right | `kEquipGadgetUp`, **`kHeal`**, `kEquipGadgetLeft`, **`kEquipGadgetRight`** (Echoes of Time's D-pad Right) |
| R2 (12) | `kSwing`, `kSprint`, `kWallRun` |

`kAnyFaceButton` is bound to all four face buttons. Print the whole table with a capstone pass over `exe+a0000..b4000` that pairs each
`mov dword [rbp-0x38], <hash>` with the `movdqa xmm0, [rip+X]` before it (the logical button is the first dword at X); names from `recon/enums_4.0630.txt`.

## Input: the game's action layer, for every device (2026-11-15; `[RE]`, read from the exe, not run)

The devices (`nx::Input::GamepadSce`, `GamepadXInput`, `GamepadWindowsInput`, `GamePadSteam`, `NxKeyboardDevice`,
`NxMouseDevice`) feed **device maps** (`PadMap`, `KeyboardMap`, `MouseMap`, `TouchPadMap`; `KeyboardPriorityMask`, `MousePriorityMask`), which feed **named actions**. Game code
never reads a button: it reads an action by name hash from the player's **input controller**.

**Logical buttons.** One enum (type `0x7b87880c`, 121 values) covers every device: 0 kNoPadButton, 1-4 kUp/kDown/kLeft/kRight, 5-8 the face buttons, 9 kL1, 10 kR1, 11 kL2,
12 kR2, **13 kL3**, 14 kR3, 15 kStart, 16 kBack, 17-22 the stick axes and strengths, 23-44 `kPadOnly*`, 45-60 `kMkbOnly*` (57 = kMkbOnlyL3), 61-62 Steam gyro, 63-66
`kMkbLeftStick*`, 67-76 `kMkbCustom00..09`, 77-105 `kKeyboard*`, 106-120 mouse (deltas, wheel, buttons, double clicks). Keyboard and mouse bindings are expressed as these
logical buttons, so "the keyboard equivalent of L3" is whatever the player bound to logical `kL3`: reading the *action* gets it for free. Raw keys are a second enum
(type `0xa832eb64`, 147 values `kKeyNone`..`kKeyMouseRightDoubleClick`). Print either with `fx.py enum "^kNoPadButton$"` / `"^kKeyLeftControl$"`.

**Actions.** Each input context is a map named `<X>BindingsConfig` whose actions are an enum named `<X>Control` (`fx.py enum "Control$"` lists the sets). The main ones:

- `HeroControl` (58): kFire, kReload, kJump, kMelee, kMeleeAndJump, kRoll, kFallDive, kDodge, kSprint, kSwing, kWallCrawl, kWallCrawlCorner, kWallRun, kWebZip, kWebSnap,
  kWebTunnel, kWebZipVent, kWebZipToObject1/2, kWebShooterPellets, kCombatAltFunction, kWebYankBot, kWebYankSpecial, kWebStrike, kWebStruggle, kWallPerch, kBeamAttach,
  kSpiderTracer, kAimMode, kSpiderAssault, kActiveFinisher, kSpiderSuitAbility, kSlottedMelee, kExit, kLook, kInventory, kObjectivePing, **kWeaponWheel, kWeaponWheelAlt**,
  kWeaponPrevious, kWeaponNext, kUseGadget, kEquipGadgetLeft/Right/Up, kHeal, kHeroTouchpadX/Y(+Pinch2), kHostageTalkdown, kHostageAgitate, kPlaceIntelTower, kQTEFire,
  kAccessibilityShaderToggle, kTrickMode, kQTEWebShooterLeft/Right. Also `HeroControlShared` (9), `HeroExternalControl`, `HeroInventoryModeControl`, `HeroTravelMapControl`.
- `HeroQuickSelectControlPrimary`: kWeaponWheelX, kWeaponWheelY, kWeaponWheelMouseDeltaX, kWeaponWheelMouseDeltaY (the gadget wheel's stick, on any device); `...Alt`: kAltWeaponWheelX/Y.
- `CameraInputControl` / `CameraMoveInputControl` (kCameraInputX/Y, kCameraInputGyroX/Y, kCameraMoveX/Y, kCameraRaise/Lower, kCameraFast/Slow, kCameraZoomStick), `kMoveX`/`kMoveY`, `kInteract`.
- `SystemControl`: kSystemPause, kSystemPause2. `ScaleformControl` (43) and `ScaleformRTTControl` (32): menu navigation (kGUIUp/Down/Left/Right, kGUISelectButton, kGUIPopupExit...).
- `PhotomodeControls` (16), `PhotomodeCameraInputControl` (6). `GameControl` (29): kQuit, kHeroMouseToggle and the developers' **free cameras** `kFPSCam*` and `kMayaCam*`;
  `DebugCamera*Control`, `MarketingCameraInputControl` / `MarketingCamOptionInputControl` (a "marketing camera" with 14 options): leads for a mod free camera.
- **`PrototypeControl`** (20): kPrototypeX/Y/A/B, Up/Down/Left/Right, R1/R2/R3, L1/L2/**kPrototypeL3**, Start, Back, MoveX/Y, CameraX/Y, each with its own one-binding map
  (`PrototypeL3BindingsConfig` descriptor `exe+7c16220`, set up at `exe+1f3050`, ...): **generic per-button actions the game ships and does not use**, i.e. a ready action for a
  mod's "hold L3" that is device-agnostic.

`recon/input_actions_4.0630.txt` lists the 118 action hashes game code reads, with the functions that read them.

**Reading an action** (what the gadget wheel does at `exe+792392`):

```
ctrl = q[HeroLocal + 0x50]                      // the hero's input controller (HeroLocal type object exe+6da9d90). The HUD reaches the same kind of object as [owner+0x48]+8.
struct ActionRef { void* ctrl; void* cached = 0; u32 generation = 0; u32 nameHash; } ref = { ctrl, 0, 0, crc32("kWeaponWheelX") };   // hash at +0x14
a = exe+169a690(ctrl, &ref)                     // action state or null (hash map at ctrl+0x258, array [ctrl+0x250], generation ctrl+0x1f0)
value   = a ? exe+1697fa0(ref.ctrl, a) : 0      // float: sum of the bound sources' current values (sticks -1..1, buttons 0/1, triggers 0..1)
pressed = a && exe+1698d10(ref.ctrl, a, null)   // bool: went above the threshold this frame (threshold pointer, default float at exe+6050ec0)
```

A bound source is `{... +0x0c flags (bit 0 = suppressed), +0x10 current float, +0x14 previous float}`.

**Contexts.** `exe+1695a10(ctrl, &mapDescriptor)` adds a map (it builds "Keyboard Device Map", "Mouse Device Map", "Pad Device Map", "TouchPad Device Map" for it);
`exe+1696d20(ctrl, mapId) -> bool` = present; **`exe+169a720(ctrl, mapId, bool enable)`** switches a map on or off. The controller keeps its maps as 0x50-byte records at
`[ctrl+0x218]` (count `+0x214`, map id at `+0x8`). A descriptor's first dword is its id (CRC-32 of the config name). The game locks the hero's input by disabling the hero map:
`exe+83c350(HeroLocal, bool)` calls `exe+169a720(ctrl, d[exe+6da7370], enable)`. The gadget wheel adds and enables `HeroQuickSelectPrimaryBindingsConfig` (`exe+6da94c0`) or
`...Alt...` (`exe+6da95c0`) while open; that, plus the ability lock, is how it takes the stick away from the camera. Config names in the exe: `HeroBindingsConfig`,
`HeroBindingsConfigShared`, `GameBindingsConfig`, `SystemBindingsConfig`, `CameraInputBindingsConfig`, `ScaleformBindingsConfig`, `PhotomodeInputBindingsConfig`,
`HeroTravelMapBindingsConfig`, `HeroInventoryModeBindingsConfig`, `HeroLockWithExitBindingsConfig`, `LoadScreenBindingsConfig`, the 20 `Prototype*BindingsConfig`, ... (62 in all).

**Recipes [not run]:** (1) *Interact on every device, Steam Deck included*: read the action `kInteract` as above instead of raw buttons. (2) *A mod's hold-L3 that is a real
action*: `exe+1695a10(ctrl, exe+7c16220)` once, then poll `kPrototypeL3`; while your UI is open, disable the hero map with `exe+169a720(ctrl, d[exe+6da7370], 0)` (and
re-enable it on close) so the hero does not act on the same press. (3) *Wheel selection with the right stick on any device*: read `kWeaponWheelX/Y` (or `kCameraInputX/Y`).
(4) *Editor cursor*: `kMoveX/Y`, `kCameraInputX/Y`, `kGUIMouseMoveX`.

**Glyphs and device type.** Prompt icons are resolved by `IconMap*` data: `IconMapActionControl{Action}` (glyph of an action), `IconMapPadSpecific` with one child per device
family (**X360, XOne, DualShock, DualSense, SteamDeck, SwitchPro, Generic, Mkb, Steam**; flags `UseGamepadForMkb`, `UsePhysicalGamepadForSteamInput`), `IconMapSingle{IconId}`
(enum `IconId`, 203 glyphs), `IconMapXOSwap`, `IconMapStickSwap`, `IconMapMkbBinding{Button}`, `IconMapSteamBinding{Button, ActionSet {Active, InGame, Menus}}`. Where the active
family is stored was not located. `OSKeyboard` (vtable `exe+3cf8518`) and a Steam `GamepadTextInputDismissed` callback exist: the game can open an on-screen keyboard.

Not examined: the pad backends' axis storage and dead zones, per-user slots in `nx::NxInputImpl` (78 methods), where bindings are saved.

## Input actions, walls and the HUD (2026-11-28)

All for build 4.0630.0.0. `[verified]` = observed in game; `[RE]` = read from disassembly.

| What | Where | Status |
|---|---|---|
| Action state lookup: `exe+169a690(controller, ref*)`, the action's name hash (Insomniac CRC-32 of `kName`) at `ref+0x14`. Answering `kRoll` (`5f911068`) with null on walls stops the dodge dismount; answering `kWallRun` (`74465ea1`) with `kRoll`'s state starts a wall run with the dodge button. Held or not is `exe+1697fa0(controller, state)` (above 0.5 for a button), asked with a reference of the mod's own while the game queries the same controller; this follows keyboard, mouse and pad bindings | input | [verified] |
| Wall-run transform writers: `exe+191c340(transform, float[16])`, `exe+191c1d0(transform, float[9])`; position setter `exe+191c590(transform, float4)`. Basis rows right / up / forward, right = up x forward | transform | [verified] |
| Stick to wall direction: `exe+b7e920` (8th argument = optional up); the wall run picks its wanted heading in `exe+b6b670`; turnaround check in `exe+b6f690` (skipped while state+0x1a0 >= 0.65) | wall run | [verified] |
| Crawl-to-run start: state `HeroStateWallCrawlToWallRunLocal`; its "animation over" test is `exe+b5ac90(component)`, used by that state only | wall run | [verified] |
| Wall jump from a wall state: `HeroTransitionManager` (vtable `exe+38b4350`, kept at state+0x108) function 52 (`exe+974c90`), arguments `(mgr, 0x18, 0, 0, 0, 0.2f)` as the crawl idle passes them; it reads the jump button itself | state machine | [verified] from the run-back-to-crawl state; [RE] elsewhere |
| Loaded animation clip record, 0xc0 bytes: asset id at +0; +0x10..+0xbf describe the clip (data pointer at +0x12 and +0x48, size at +0x50, frame rate and length near +0x28, section pointers from +0x58). Copying that range from one record to another plays the other clip; all of it must move together | animation | [verified] |
| Moving wall run (state vtable `exe+38dbd00`): the run's mode byte at state+0x138 (1 = an opening animation chosen from the way in, 2 = the looping run), the requested animation state's name hash at state+0x144; `exe+b6dc30(state)` is the game's own switch to the loop. A run's lean side decides whether the pose is mirrored, and a change of side takes about 0.35 s | wall run | [verified] |
| Changing what the game reads: an action's sources come from the controller's first virtual function `(controller, state, out[16], 16, 1)`; a source has flags at +0x0c (bit 0 suppressed), current value +0x10, previous +0x14. Writing them while the game's own lookup is being answered makes it read a press, or a pushed move axis (`exe+1f2dd10` reads the stick this way; -1 on `kMoveY` was "down" for starting a wall run) | input | [verified] |
| Some states ask a **buffered** press instead, `exe+909320(buffer = manager+0x60, hash, ..., seconds)`; a press written into the sources at lookup time did not reach it from the wall perch (`exe+b4a7d0`, which answers jump or dodge by leaving the perch for the crawl) | input | [verified] |
| Wall jump `exe+974c90`: goes on only with the buffered jump press or **bit 0 of its third argument**, which makes the jump with no press (used from the perch) | state machine | [verified] |
| The ground's charged jump: tracker `exe+8629f0` sends `HeroJumpChargeStart` (`23a215dc`) and `HeroJumpChargeEnd` (`1ba4fc2e`) to the hero; no code handlers. Sending them from elsewhere was not confirmed to do anything | events | [RE] |
| The web pull-up (`HeroStateWallRunLeapLocal`): from a normal climb Spider-Man rises at 7 to 15 m/s for about 0.4 s while the web goes out, then at about 30 m/s | wall run | [verified] |
| Sharing hooks with other scripts: Web Throw 1.0 (LasVo) hooks the stick function `exe+b7e920`, the action lookup `exe+169a690` and the pressed test `exe+1698d10` at start-up, and installs nothing if any of the bytes it checks has changed. A script that hooks one of these later, accepting the jump already there, runs alongside it | compatibility | [verified] for the stick function |
| HUD parts: `exe+762bf0(u32 parts, u8 fade, int 2)` hides, `exe+762c80(u32 parts, u8 fade, u8 intro, int 2)` shows; hidden mask at the `SyncedHUDVisibilityObject` +0x48; part bits in the flag set at `exe+5e0c8e0` (`kHUDAll` 1 ... `kHUDLocation` 0x8000) | HUD | [verified] |

