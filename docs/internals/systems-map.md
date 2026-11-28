# Systems map: hero state, missions, time scale, localization, navigation, nodegraphs, audio names

Second static pass over `Spider-Man.exe` 4.0630.0.0 (2026-11-28), building on the reflection tables of [reflection-tables](reflection-tables.md).
**Everything on this page was read from the exe on disk and nothing was run in game**: tags are `[RE]` (read in the code) or `[I]` (inferred).
Addresses are `exe+RVA`. Tool: `tools/sigtools/fx.py` (`fx.py d <rva>` disassembles with names; `fx.py ddl <Type>`, `fx.py enum`, `fx.py flags`).

## The hero's current state

The hero's state machine lives on the **`HeroTransitionManager`** component (type object `exe+6dd80e0`, class `Hero::HeroTransitionManager`, vtable `exe+38b4350`, 186 slots).
The game's own query node `HeroStateQueryAction` (execute `exe+9b3c90`; outputs `IsTraversing`, `IsBeam`, `IsOther`, value out `StateName`) reads it like this `[RE]`:

```
tm    = FindComponent(hero, exe+6dd80e0)                // HeroTransitionManager
sm    = q[tm + 0x50]                                    // the hero's state machine
state = exe+20dcc90(sm)                                 // current state: ResolveRef(sm+0x68) if q[sm+0x70] != 0, checked IsA StateProcessorBase
type  = state->vtable[+0x48](state)                     // the state's type object
name  = (const char*) q[type + 0x60]                    // e.g. "HeroStateSwingLocal"
isA   = exe+16766e0(type, &otherType)                   // "is the hero in (a subclass of) HeroStateSwing"
```

Every hero state is a component class (about 600 `HeroState*` type objects in `recon/component_types_4.0630.txt`), so a state test is an `IsA` against
a type object. The ones the query node uses: `HeroStateIdle exe+6df7ea0`, `HeroStateRun exe+6deffa0`, `HeroStateJump exe+6deda80`, `HeroStatePerchBase exe+6df3ed0`,
`HeroStateBeamBase exe+6de3050`, `HeroStateBeamIdle exe+6de3750`, `HeroStateWallCrawlBase exe+6dfeea0`, `HeroStateWallRunBase exe+6e01c20`, **`HeroStateSwing exe+6df2690`**
(27 code sites test it). `HeroTraversalTracker` (type `exe+6dacd70`) byte `+0x396` = "is traversing" (the node's `IsTraversing` output).

State machinery classes: `StateMap` (type `exe+7c5ac50`), `StateMapHero` (`exe+6ddce10`; its init builds `"%sLocal"` / `"%sRemote"` variants of each state by name),
`StateProcessorBase` (`exe+7c5ad80`), `StateDriverLocal` / `StateDriverRemote`, `SyncStateMachine` (vtable `exe+4f84148`).

**Velocity** is not a reflected runtime field (only tuning: `HeroMoverConfig.TerminalVelocity`, `HeroTraversalConfig.StandardFallTerminalVelocity(Max)`,
`HeroMomentumStage`, `HeroJumpMotionData`, `HeroWallRunEngageDataSet`, ... all in `recon/ddl_types_4.0630.txt`). Differentiate the hero transform per frame, or find the
mover's field live (`HeroMoverManager`, vtable `exe+38b2c98`: `+0xda8` and `+0xdac` are two float properties with setters at slots 29/31) `[?]`.

## The mission system

`q[exe+7c3ef70]` is the **`MissionSystem`** (class `MissionSystemProjectSpecific`, vtable `exe+38e9170`, 61 slots; base `MissionSystem` `exe+4f6df50`). A second, newer
"mission manager" is `q[exe+7c4bbb0]`; **byte `[exe+7c8c1a8]` selects which one** the script nodes use (state queries: `exe+201f640` / `exe+201f800`). Slots worth knowing `[RE]`:

| slot | RVA | what (from its strings and callers) |
|---|---|---|
| `+0x08` | `exe+bfb940` | update ("MissionSysResumeLinesSM") |
| `+0x98` | `exe+bfe6c0` | mission started ("Mission Started Auto") |
| `+0xc0` | `exe+bfe060` | **mission failed** ("Failed mission %s because %s") |
| **`+0x120`** | `exe+c027b0` | **start a mission**: `(sys, const char* missionName, bool setPrimary)`; what `StartMissionAction` calls on the legacy path |
| `+0x130` | `exe+c004d0` | request a checkpoint reload ("MissionRequestReloadCheckpointSync") |
| `+0x168` | `exe+c01ee0` | a leftover debug menu: "Abandon mission", "Enable or disable the mission director", "Mission Director" |
| `+0x190`, `+0x198` | `exe+bf87f0`, `exe+bf9980` | the synced mission messages: `MissionPrimaryMissionSync`, `MissionShowStartUISync`, `MissionHideStartUISync`, `MissionStartUIReadySync`, `MissionReloadOnDeathSync`, `AbandomMissionSync` |

The mission script nodes (pins and data from `recon/script_nodes_4.0630.txt`): `StartMissionAction{SetPrimary}` (value `Mission`, execute `exe+1faf9a0`), `CompleteMissionAction`
(inputs `UIOnlyComplete`, `CleanupDone`, `SilentComplete`; data `GotoCleanupState`; slots `+0xe0`/`+0xe8` of a mission object), `FailMissionAction{FailureAction, FailureReason}`
(slot `+0x130`), `DeactivateMissionAction`, `SetMissionActiveAction`, `MakeMissionAvailableAction`, `AdvanceMissionObjectiveAction{SaveProgress, SetPrimary}`,
`StartMissionObjectiveAction`, `CompleteMissionObjectiveAction`, `HUDObjectiveAction{ObjectiveTitle, ObjectiveText}` (inputs `Show`/`Hide`; values `Current`, `Max`, `Success`:
**the objective line with a counter**), `ShowMissionStartUIAction{Mode, PauseGame, UIOnly, ShowHUDDelay}`, `UIMissionCompleteAction{LocTag, XpValue}`, `ReplayMissionAction{ForceReload}`,
`IsMissionReplayAction`, **`MissionChaseAction`, `MissionFollowAction`, `MissionRaceAction`** (inputs `Activate`/`Deactivate`, `MakeCatchable` for the chase; value `Target`;
data `MissionPrius`): the game's own chase, tail and race mission types, `VillainMissionAction`, `AnyMissionActiveAction`.

## Time scale: the 23 channels

`TimeScaleSystem` static `exe+621b890` (vtable `exe+4e9df78`) `[RE]`:

| offset | meaning |
|---|---|
| `+0x18` | current combined scale |
| `+0x20 + ch*4` | target scale of channel `ch` |
| `+0xd8 + ch*4` | rate |
| `+0x134 + ch*4` | mode |
| `+0x24d + ch*0x18` | name/context string (copied, 0x18 bytes) |
| `+0x7b4 + ch` | channel enabled byte (a start on a disabled channel is ignored) |
| **`+0x7cc`** | **bitmask of active channels** (bit `ch`) |

`exe+19bbaa0(sys, ch, target, rate, name, mode)` starts a channel (`ch <= 22`), `exe+19bb390` updates the mask. Channels (enum `0xd4d128f9`): 0 kHeroMelee, **1 kQuickSelect** (the
gadget wheel), 2 kBoss, 3 kIncomingAttack, 4 kGame, 5 kScript, 6 kHeroFocus, 7 kHeroRangedTargetSelect, 8 kHeroObserveTargeting, 9 kHeroComboInput, 10 kDodge, 11 kSpiderAssault,
12 kHeroAimMode, 13 kVehicleTakedown, 14 kCombatChoreography, 15 kQTE, 16 kTutorialMessage, 17 kCombatKillingBlow, 18 kCine2, 19 kAirAssist, 20 kHeroTimeScale, 21 kHeroMeleeKill,
22 kGeneric. Duration units: kGameTime, kRealWorldTime, kAnimTime. So "is the gadget wheel's slow motion on" = `d[exe+621b890+0x7cc] & 2`, and a mod should use its own
channel (kScript 5 or kGeneric 22) so the game's channels are left alone. Data types: `TimeScaleBasePrius{Channel, Context, TimeScale, Duration, DurationUnits}`,
`TimeScaleRampedPrius` (+ blend in/out durations and exponents), `TimeScaleConfig`; events `TimeScaleChannelStartEvent{ChannelHash}` and `...Stop/BlendIn/BlendOut`.

## Localization: the string table and the tag remap

`exe+1749970(u32 tagHash, const char* fallback) -> const char*` (251 callers) `[RE]`:

```
tbl  = q[exe+6057f80]                       // the loaded localization table
tag  = exe+1748cd0(tbl, hash)               // the tag's own name, or null
if (byte [exe+7472c10] && d[exe+6057fe0]) hash = remap[hash]    // hash map at exe+6057fd0 (exe+1bcf3e0): one tag answered by another
text = exe+1748d90(tbl, hash)               // binary search in the sorted u32 hashes at q[tbl+0x40] (count d[tbl+0x30]);
                                            // index -> u16 at q[tbl+0x48] -> u32 offset at q[tbl+0x58] -> q[tbl+0x70] + offset
return text if non-empty, else the tag name, else the fallback ("INVALID")
```

The tag hash is the Insomniac CRC-32 of the tag (`fx.py h CHALLENGE_GEN_BTN_TRYAGAIN`). Two ways for a mod to show its own text: hook `exe+1749970` and answer its own
hashes (simplest, no table edits), or point an existing tag at another with the remap map. `[exe+7472c10]` is also read by the gadget-wheel code, so it is a platform/variant
flag, not a debug switch `[I]`.

## Navigation queries and the navmesh's traversal flags

- **Nearest navmesh point** (the node `ClosestPointOnNavDeferredAction`, execute `exe+1ff3ab0`; values `TestPosition`, `TestRadius` (default 4.0), `TestHeight`; data `NavType`
  {kMeshStandard, kMeshLarge}, `IncludeFlags`, `ExcludeFlags`; output `OnInterrupt`): it builds a query and submits it as an **asynchronous job**, `exe+17b7c30(name, owner handle,
  navmesh, &pos, radius, height, include, exclude)` (with a height) or `exe+17b7d40(...)` (without); the result arrives later. The navmesh object comes from `exe+17b3290` /
  `exe+17b4e10` (per nav type) or `exe+17bd140`. `[RE, the result read-back is not traced]`
- **The navmesh has traversal links**: the nav-ability flag set (`exe+69a4220`): k1/2/3/4MeterClimbOver, k1/2/3/4MeterClimbUp, k1/2/3/4MeterJumpDown, kFly, kHeroBotTraversal, kJump,
  kWallCrawl, kGrind, kUnderGrind, kWallJump, kWallRun, kVault, kHover, kSuperJump. A bot whose `NavCapabilities` include these can path over roofs and walls, so a chase target
  on a mod route needs the authored links, not hand-placed jump data `[I]`.
- Other nav nodes: `ModifyNavAction{MeshTemplate, PolyFlags}` (value `Volume`), `NavObstacleAction`, `NavMeshObstructionsAction{ZoneOptional}` (`OnZoneReady`),
  `NavToRoadMapCheckAction{VehicleMap, NavAbilities}` (`NoPath`), `ToggleCustomNavClueAction`. Classes: `NavPath`, `NavPositionTracker(Game)`, `SteeringBehaviorNavPath`.
- **The street GPS ribbon**: `DrawStreetPathAction{PathHeight, CutoffDistance, DrawDistance, RecalculationDistance, Enabled}` (inputs `Show`/`Clear`) drives a
  `DrawStreetPath` component (`DrawStreetPathPrius{Traveller, Target, PathHeight, ...}`): the game draws a path along the streets from a traveller to a target actor.

## The built `.nodegraph` format

The runtime graph is three reflected blocks `[RE]`: `NodeGraphBuiltHeaderDef{ApproximatePlugCount, GraphTypeHash}`, `NodeGraphBuiltNodesDef{Nodes: NodeBaseDefBuiltContainer[]
{BuiltNodeDataBufferNameHash, FieldNameHash}}` (each node's data is a named buffer: its `<Class>Prius` struct), `NodeGraphBuiltConnectionsDef{Connections: ConnectionTuidDef[]
{Type, Pins[], SourceNodeId, SourcePlugId, TargetNodeId, TargetPlugId}}` (64-bit tuids), plus `NodeGraphBuiltDebugDef{IdMappings[]{FlattenedId, OriginalAssetId, OriginalId,
OriginalEmbeddedGraphId}, OriginalAssets[]}` (subgraphs are flattened at build time, which is why viewers without subgraph support still see every node). Item types
(enum `0x577f103e`): kAssetReferenceNode, kBlobDef, kComment, kConnection, kConnectionPin, kConnectionTuid, kEmbeddedGraphNode, kInputNode, kInputPlug, kNode, kNodeGraph,
kNodeGraphCollection, kOutputNode, kOutputPlug, kReferencedGraphNode. A dumper: decode the three sections with `fx.py ddl`'s layouts, name each node's buffer hash with
`fx.py hn`, and its pins with `recon/script_nodes_4.0630.txt`. The script-node categories (`ActionType` enum, 69 values): kAccessibility, kActor, kAlly, kAmbient, kAwards, kBehavior,
kBoss, kBreakable, kCamera, kChallenge, kChase, kCheckpoint, kCinematic, ..., kMission, kMissionSystem, kMovement, kNav, kNightDefense, kNPCBot, kObjective, kPhoto, ..., kRandomCrime,
kSave, kScoring, kSpawning, kSquads, kTraffic, kUI, kVehicle, kWeapon, kWorld.

## Audio names

The exe **exports the Wwise SoundEngine API by name** (381 exports; 180 `AK::SoundEngine::*`, plus `MusicEngine`, `DynamicDialogue`, `DynamicSequence`, `StreamMgr`, `MemoryMgr`):
the signatures are in the mangled names. Ids are FNV-1 32 of the lower-cased name (`tools/assets/wwise_names.py`). Of Endless Arena's music states of `I20_MUS_OW_A1`, one
is now named: **`0xbdf29433` = `O_Traversal`** (the "default" state; found by hashing 700,000 candidates built from the event lookup's tokens). The others (`0x03c3edb8` idle,
`0x77f0d3b8` / `0x14135cdd` / `0xb3963542` the wave ladder, `0x3ccb45df` last hit, `0x8a303e2a` / `0x942c7f38` cooldown) are not built from lookup tokens with the prefixes tried
(`O_`, single letters, none): state names are not in `Events.wwiselookup`, which holds event names.

## Making enemies engage, and forcing a target

- **`EngageAction{Unlosable}`** (input `Triggered`; values `Engagers`, `Victim`; execute `exe+cf0c00`) `[RE]`: sends **`EngageEvent`** (`0x06d09cfa`, payload `+0x138 TargetGroup` (u32 handle
  of the victim), `+0x13c Unlosable` (bool)) to the engagers with `exe+16d6020` (the handle-targeted form of `SendEvent`). This is the designer's "these bots fight that target now",
  and `Unlosable` keeps them from losing it. For the boss that stands still off-camera: send `EngageEvent{TargetGroup = hero handle, Unlosable = 1}` to the boss `[I, not run]`.
  The reverse is `DisengageAction` (values `Disengagers`, `Victim`). `OnWorldEngagedAction` and `EngagedWithPlayerAction` listen.
- **`ManualTargetingAction{Aggro}`** (inputs `SetTargets`, `RemoveTargets`; values `Attackers`, `Victims`; outputs `OnSetTargets`, `OnRemoveTargets`; execute `exe+cf1210`): for each attacker
  with a **`ManualAwareness`** component (type `exe+7bf5120`), `exe+1d8cfc0(manualAwareness, victimHandle, aggro)` per victim. It works only on bots built with manual awareness, not
  on `OmniAwareness` bots (Silver Sable's ally config uses `OmniAwarenessPrius`), so for an ally use the targeting bias instead (`HeroRangedTargetBiasAction{Bias}` biases the
  hero; `ModifyBotAggroAction{AggroOperaion, AggroAmount}` changes a bot's aggro).
- Awareness classes: `AwarenessBase`, `OmniAwareness`, `ManualAwareness`, `NullAwareness`, `HeroAwareness`, `AwarenessDB` / `GameAwarenessDB`; nodes `OmniAwarenessAction` (`DisablePassive`),
  `SkirmishAwarenessAction` (`Enable/DisableConfirmUpdate`), `OnAwarenessChangedAction{SignalMax, InitListening, FireIdleOnAwarenessLevelChanged}`, `GetGlobalAwarenessAction`.
- Targetability: `SetTargetableAction` (`Enable`/`Disable`, value `Actor`), `SetTargetTypeScriptAction{TargetType}` (value `Targets`), `HeroTargetImmuneAction`.

## Districts, and forcing the pedestrian set

- **District of an actor** (`GetDistrictAction`, execute `exe+707cd0`, value `TargetActor`): `DistrictSystem` static **`exe+5d96950`**; `idx = exe+70a370(sys, entity)` (reads the entity's
  `DistrictTrackerComponent`, type `exe+6d23ef0`), `districtEntity = exe+709e60(sys, idx)` (the actor carrying `DistrictComponent{DistrictName, IncludeInRadioTowerCoverage}`),
  `exe+70a170(sys, idx)` resolves its localized name. District data per district (`DistrictData`): `LocTag`, `SoundData`, `Neighborhoods[]` (`NeighborhoodData{NeighborhoodName, LocTag,
  NeighborhoodType {kResidential, kCommercial, kIndustrial, kPark}, WwiseState, TileRegions[]}`), completion data, `ValidCampaigns`. `OnDistrictChangedAction` is the change listener.
- **The game's own pedestrian override** (`SetPedestrianOverrideLocaleAction{OverrideDistrict, District, OverrideTimeOfDay, TimeOfDay, OverrideAct, Act}`, execute `exe+da68f0`;
  inputs set/clear) writes four statics next to the `PedestrianLoadSystem` (`exe+5dbb670`) `[RE]`: **`d[exe+5dbb69c]` district, `d[exe+5dbb6a0]` time of day, `d[exe+5dbb6a4]` Act,
  `q[exe+5dbb6a8]` owner entity** (-1 = that field is not overridden; clear = all -1 and owner 0). So a mod can force the pedestrian key (wardrobes by district, day/night, Act 1/2/3)
  by writing those statics with any owner, instead of hooking the key getter. Untested whether the system re-keys at once or at its next update.

## On-screen text: the prototype message node

`PrototypeMessageAction` (execute `exe+206b650`, 971 bytes, **not compiled out**; inputs `Show`, `Clear`; values `Viewer`, `Duration`; outputs `Shown`, `Cleared`) with data
`MessageText`, `Duration`, `ClearAllMsgs`, `PosX`, `PosY`, `Position3D`, `Align` {kLeft, kCenter, kRight}, `Fontsize`, `ColorPick` {kGray, kBlack, kWhite, kRed, kOrange, kYellow, ...},
`FormatAsInt`, `HideOnRegionLoad`, `HideFromDemo` sends the message `PrototypeMessageActionHudMessageShow` (type `exe+7c52c78`, handler `exe+20733c0`, which draws through the HUD's
debug-text path). The node returns at once unless **byte `[exe+7a87eb0]`** is set (written only by `DebugScriptMessageSystem` functions `exe+1edb4f0` / `exe+1edb710` / `exe+1edbbf0`):
setting that byte and sending the message is a candidate route to free, positioned, coloured text on screen `[I, not run]`.

## The save file

Read from the maintainer's own save with the new **`tools/assets/savedump.py <slotN-s.save> [section] [out.json]`** (read-only) `[V: file read]`:

- `slotN-s.save` (plus `slotN-s-manual-K.save` and `.backup01..10`) in `Documents\Marvel's Spider-Man Remastered\<SteamID>\` is an **uncompressed DAT1**: `"1TAD"`, u32 8, u32 file
  size, u32 section count (28), then 12-byte entries `{tag, offset, size}`, then a string area of key names used by the serialized sections. **No checksum** was seen in the header.
- **One section per system; the tag is the CRC-32 of the system's name**: JJJVOSystem (+ `_DLC1..3`), DevstatsSegmentSystem, **Checkpoint**, **MissionSystem**, **RandomCrimeSystem**,
  VignetteSystem, CollectiblePrefabSystem, UnlockSystem, ActorSaveSystem, **HeroSystem**, **GlobalSaveTable**, EmergentVOSystem, Progression, `Intel Towers`, ItemSpawner,
  ChallengeSystem, NewspaperSystem, TwitterSystem, `Help System`, LandmarkSystem, CombatChallengeSystem, BenchmarkSystem, TrophySystem, DevCommentarySystem, UISettingsMenuSystem.
- About half are the config **serialized-JSON** encoding (marker `0x03150044`) and decode with ALERT's reader: `Checkpoint` = `{CurrentLightingMode: "kDay", CurrentCheckpointId,
  CurrentCheckpoint: <hash>, PlaythroughSegmentId, CurrentLightingModeValid, CurrentLevel}` (the lighting mode is saved here, as the code in the Endless Arena recon showed),
  `BenchmarkSystem`, `Intel Towers`, `DevCommentarySystem`, `Help System`, `LandmarkSystem`, `CombatChallengeSystem`, `TrophySystem`, `DevstatsSegmentSystem`.
- The others are **custom binary** per system: `MissionSystem` starts with the magic `"MSFX"` and a version; `HeroSystem` with u32 `0x78cb152e` and a version; `ActorSaveSystem`
  is a count then 16-byte records (actor ids); **`GlobalSaveTable` = u32 version 1, u32 count, then `count` pairs `{u32 key hash, float value}`** (225 keys in this save; the keys are the
  script variables set by `GlobalSaveTableSetKeyAction`, named in nodegraph data, not in the exe). `UnlockSystem` is 6 bytes.
- What this means for mods: progress, checkpoint and lighting live in sections the game rewrites on every save; a mod's own data belongs in its own file, written when the game
  saves (`CheckpointTriggeredEvent` `0xa3aac021`) and read on `CheckpointLoadedEvent` `0x414ad37a`.

## The gadget wheel's ActionScript

`ui/export/HUD/QuickSelect.gfx` (asset `BAFACEA48ACDC71C`) disassembled with `tools/sigtools/abcdump.py` `[RE: bytecode read]`. Class `QuickSelect extends UIElement`, methods
`Init`, `OnImagesAttached`, `SetQuickSelect`, `ShowQS`, `HideQS`, `HandleWheelInput`, `SetSpinnerRotation`, `GetSpinnerPositioning`, `SetAspectRatio`, `AdjustFullScreenArt`, `AudioManager`.
Eight child clips `piece_01..08` (class `GadgetWheelPiece`, methods `Init`, `HidePiece`, `Select`, `Unselect`) make `_gadgetArray`.

- **`SetQuickSelect(arr)`**: hides all eight pieces, then for every index `i` with a non-null `arr[i]` calls `piece[i].Init(arr[i])`. **The array is positional**: index = slot 0..7 (the
  C++ builder puts each entry at its item's wheel position), null holes are fine, and there is **no validation**.
- **`GadgetWheelPiece.Init(data)`** reads only `iconName` (`icon.Refresh(iconName)`), `currentAmmo` and `maxAmmo` (text `"cur / max"`); it plays the frame **`low_ammo` (the red look) when
  `currentAmmo == 0`**, else `default`. `Select` plays `selected` (or keeps `low_ammo`). `name` is shown in the centre (`gadget_name.htmlText`) when the slot is selected.
- **`ShowQS(n)`**: visible, sound `WHEEL_INTRO`, selects slot `n`, spinner rotation `45 * n` degrees, centre icon and name from that slot. **`HandleWheelInput(n)`**: slot `n` becomes
  selected (spinner `45 * n` unless keyboard/mouse is active), sound `WHEEL_SELECT`, centre icon and name refresh. Sounds go out through `ExternalInterface.call("playSound", name)`.
  The movie never reports a choice: the native side owns the index (`PlayerHudQuickSelect +0x450`) and acts on close.
- **Icons**: `IconSpawner.Refresh(name)` strips spaces and dashes, then looks up the class **`icon_<name>`** in the movie's own library (`hasDefinition`); keyboard/mouse and Steam Input
  variants come from markup (`ICON_TO_MARKUP`, `getDataFromMarkup`). The library holds exactly: `AirLauncher`, `Camera`, `DistractionLure`, `ElectricWeb`, `ImpactWeb`, `ShockerBlast`,
  `SpiderDrone`, `TripWire`, `WebBomb`, `WebLine`, `WebShooter` (each also `*_QUICKSELECT`), plus `icon_lock`. **An `iconName` outside this list draws no icon**: that, and an ammo of 0
  (red), is why made-up entries looked ignored. New ally icons need a symbol added to the movie (an Overstrike asset replacement of `QuickSelect.gfx`) or must reuse one of these names.
- The glow image is `\ui\textures\hud\quick_select_glow.texture`.

## Entities and type objects, exactly

`[RE]` from `FindComponent` (`exe+16799a0`, `exe+167ab40`) and `IsA` (`exe+16766e0`):

- **Entity**: `+0x58` component list object: `q[+0x68]` = array of 16-byte `{type*, component*}`, `w[+0x70]` = count (the linear search, `exe+167ab40(entity+0x58, type)`, which also
  accepts a *derived* type: for each entry it compares the wanted type with the entry's type and with that type's ancestors). `+0x80` = a **type-keyed hash map** `{entries* (+0x80),
  u16 capacity (+0x88)}` (open addressing, slot = `(type >> 4) & (capacity - 1)`, entries `{type*, component*}`): when `w[entity+0x88] != 0` the fast lookup `exe+16799a0(entity+0x80,
  type)` is used, and it matches the **exact** type only. Handle at `+0xc` (index) / `+0x10` (generation), transform pointer at `+0x00` (see [entities-and-spawning](entities-and-spawning.md)).
- **Type object** (one per component/script class, `recon/component_types_4.0630.txt`): `+0x60` name (`char*`), `+0x80` array of ancestor type pointers, `b[+0xe6]` ancestor
  count, `b[+0xe4]` flags (bit 6 changes how `exe+167ab40` scans). `IsA(type, base)` = `type == base` or `base` in `type->ancestors`.

## The crime director's vtable

`RandomCrimeSystem2` (static `exe+707a500`, vtable `exe+38edcf8`, 82 slots) **derives from `PrefabSpawnerSystem`** (many slots fall through to it): a crime is a prefab instantiated
from a region. Slots with code of their own `[RE]`: `+0x08` init (`exe+c2fe00`: "RandomCrimeSystem2 Config Temp Group", "sync guests", "big assets table"; registers its event handlers),
`+0xd8` config load (`exe+c30cf0`: `configs\system\system_RandomCrimeScoring.config`, `configs\system\system_RandomCrimeSystem.config`), **`+0xe0` the update (`exe+c31180`, 1,746 bytes:
reads the world, the lighting mode and the crime timer `exe+c38710`)**, `+0x110` (`exe+c31950`, timers and scoring), **`+0x120` crime start presentation** (`exe+c31ca0`: sends an event,
looks up localized text, the district (`exe+70a1e0`), the map icon "icon_default_crime_benchmark"), `+0x128` (`exe+c21ae0`, the overlay records: `exe+1f6fbd0` / `exe+1f70a30`),
`+0x148` (`exe+c32430`, a collision query and spawn placement), `+0x220` (`exe+c334d0`, 2,429 bytes: picking), `+0x278` / `+0x280` (prefab sync: "PrefabSysStartInstatiatePrefabAction",
"PrefabSysLoadActorsAction", "PrefabSysReleaseActorsAction", "PrefabSysActorsLoadedAction", "PrefabSysInstatiateAllActorsAction"). Next step for a `crimelog`: hook `+0xe0`
and `+0x120` and log the type picked.

## Cutscenes, loading screens, and where the global systems live

- **Cutscenes** (`Cinematic2System` static `exe+6044a60`, `Cinematic2Manager` vtable `exe+3cf47b0`) announce themselves with events (payloads from `recon/events_4.0630.txt`):
  `Cinematic2EnterEvent` `0x9d20f353` `{+0x138 StartMatrix, +0x218 Invulnerable}`, `Cinematic2ExitEvent` `0x77bae62c` `{+0x138 EndMatrix, +0x218 EarlyExit}`,
  `Cinematic2ActivationEvent` `0x980ff34a` `{Activated, FirstShot, HasHero, LoopedShot}`, `Cinematic2CompletedEvent` `0x7673081b`, `Cinematic2BlendOutEvent` `0x25bfba30`,
  `Cinematic2SkipDestinationEvent`, `Cinematic2CameraPosessionChangeEvent{Cinematic2ActorComponentHandle, AcquireCamera}`, bots: `BotCinematicEnterEvent` / `BotCinematicExitEvent`.
  The hero side is the state `HeroStateCinematicLocal` (test it with the current-state recipe above): "hero not controllable because of a cutscene" = the hero is in that state.
- **Loading screens**: `DynamicLoadScreenSystem` static **`exe+5d96af0`** (`+0x18` busy, `+0x28` load type 0 kInitialLoad / 1 kCheckpointWarp / 2 kLightingTransition, `+0x228` its config);
  events `DynamicLoadScreenSetupEvent{HeroDoppelganger}` `0x0cba34c3`, `...FadingOutEvent` `0x2034ff70`, `...FadingInEvent` `0x2f92ff82`, `...TearDownEvent` `0x6ab0ccb6`,
  `...EndEvent{LoadType}` `0x7649f079`. "Safe to act after a load" = after `DynamicLoadScreenEndEvent` with the world loading state `d[world+0xe3cb0]` outside 0x17..0x19 `[I]`.
- **Global systems**: `recon/static_systems_4.0630.txt` lists 176 global instances of `*System`, `*Manager`, `*Director`, `*Database`, `*Registry`, `*Pool`, `*Cache` classes (found from
  vtables stored in `.data` and from constructors writing a vtable into a global). Among them: `ActorAssetManager exe+60421e0`, `ConfigAssetManager exe+6050d30`, `TextureManager exe+621b1a0`,
  `NodeGraphAssetManager exe+60895f0`, `LocalizationAssetManager exe+6057e70`, `WwiseLookupAssetManager exe+60a4f80`, `ChunkManager exe+62a3ba0`, `ChallengeSystem exe+5d6e7a0`,
  `EmergentVOSystem exe+5d6ebf0`, `PlayDialogSystem exe+5d968b0`, `InputSystemGame exe+5da0bf0`, `PedestrianLoadSystem exe+5dbb670`, `CustomOverlaySystem exe+62a4e60`, `DistrictSystem
  exe+5d96950`, `HeroSystem exe+5d9dd00`. Systems created on the heap are reached through a pointer global instead (the mission system `q[exe+7c3ef70]`, the file system `q[exe+74a6a00]`).

## The hero system: spawning, spawn points and swapping the hero's actor

`HeroSystem` (global `exe+5d9dd00`, vtable `exe+38a9858`, 28 slots; 178 code sites read the global) `[RE]`:

| slot | RVA | what |
|---|---|---|
| `+0xb0` | `exe+83e460` | skin/suit refresh (`SkinManagerBase`) |
| `+0xb8` | `exe+83e090` | **`HeroSystem::ResolveSpawnLocation(Mat4&, ...)`** (named by its assert string): picks the spawn transform, knows `HeroCoopSpawnPoint` and `LedgePath`, raycasts with a collision profile |
| `+0xc0` | `exe+83f430` | **spawn the hero** (2,306 bytes): spawn points `HeroSingleSpawnPoint`, `HeroSingleSpawnPointArea`, `HeroTeamSpawnPoint`; builds `HeroLocal` or `HeroRemote` (type objects `exe+6da9d90` / `exe+6da9ec0`), `HeroCharacterManager`, `HeroLocalPrius` / `HeroCharacterPrius` data, character select (`exe+918880`), sends `HeroSpawnedEvent`; "Herospawn_ScreenHit" |
| `+0xd0` | `exe+83e560` | **`HeroSystem::UpdateActorAsset`** (3,176 bytes): re-points the **existing** hero entity at another actor asset and re-initialises it (`SkinManager`, `HeadManager`, `AnimControllerComponent`, `AttachmentList`, `Cinematic2ActorComponent`, `ConduitComponent`, `SoundSourceComponent`, `AnimMaterialComponent`, `HeroCharacter`, `GameInventoryManager`, `GameManagerMultiplayer`, `ActorReinitEvent`) |
| `+0xd8` | `exe+83f1d0` | random look (`RandomLook`) |

So the engine already swaps the hero's actor in place (suits, and the character records of Peter, MJ and Miles) and the spawn code has a local/remote split and team and co-op
spawn points: "play as another character" is `UpdateActorAsset` with a hero-class actor, not a new entity `[I]`. The cost to check is that the target actor must carry the hero
components (`HeroLocal`, `HeroCharacter`, the managers), which an enemy or ally actor does not.
