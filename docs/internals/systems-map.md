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
  `exe+17b4e10` (per nav type) or `exe+17bd140`. `[RE]`
- **Reading the result** (2026-11-29) `[RE]`: both submit functions return a pointer to a 0x78-byte query record from the pool `q[exe+778b4b8]` (free list `exe+778b4c0`),
  or null when the pool is full. A job (`ClosestPtOnMeshJob`, `exe+17b6890` -> `exe+17adc10`) fills it on a worker thread. Record: `+0x08` u16 **state** (1 created, 3 searched
  and nothing found, **4 found**), `+0x0a` u16 queue slot (-1 when not queued), `+0x20`/`+0x24` include/exclude flags, `+0x28` query position, `+0x34` radius, `+0x38`
  height, `+0x3c..+0x4f` the polygon reference, `+0x50` the point in the navmesh's local space, **`+0x60` the point in world space (float4)**, `+0x70/+0x72/+0x74` the
  polygon's u16 flags. So: submit, poll `w[rec+8]` once per frame until it is 3 or 4, read `rec+0x60`, then give the record back with `exe+17b8d00(rec)`. The script node
  keeps its record at `node+0x60` and parks itself in state 4 (`exe+1676b90(node, 4)`) while it waits. What the owner-handle argument must be for a caller that is not a
  script node is `[?]`.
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

**Named on 2026-11-29 from the zone scripts** (`WwiseGameSyncAction` data carries group, state and event names with their ids; all 1,471 state ids re-hash with
FNV-1 of the lower-case name): **`recon/wwise_script_names_4.0630.txt`** lists 1,467 states (with their groups), 4 switches and 1,267 events, each with the missions that
set it. Endless Arena's ids are the **Fisk hideout wave ladder** of the open-world music groups (`I20_MUS_OW_A1`, `_A2`, `_A3` share them):
`0x77f0d3b8` = `OM_FISKBASE_020_COMBAT_WAVE_1`, `0x14135cdd` = `OM_FISKBASE_030_COMBAT_WAVE_3`, `0xb3963542` = `OM_FISKBASE_040_COMBAT_WAVE_5`,
`0x3ccb45df` = `OM_FISKBASE_045_COMBAT_WAVE_5_COMPLETE`, `0x8a303e2a` = `OW_A1_010_TRAVERSAL_INTROS_SHORT`, `0x942c7f38` = `OW_A1_030_TRAVERSAL_LOW`,
`0x03c3edb8` = `OW_A1_040_TRAVERSAL_MEDIUM`, `0xbdf29433` = `O_TRAVERSAL`. The same groups hold the other hideout ladders (`OM_PRISONERBASE_020/030/040_COMBAT_WAVE_1/3/5`,
`OM_BASES_SABLE_*`, `OM_BASES_DEMONS_*`), `OW_A1_060_COMBAT`, `OW_A1_050_TRAVERSAL_HIGH`, the crime stingers (`OW_CRIMES_*`) and `A1_DEATH`. Dedicated groups exist
for the DLC bases (`I20_MUS_CTNS_HH_BASES` `..._010_WAVE_01` / `_020_WAVE_03` / `_030_WAVE_05` / `_040_COMPLETE`, `I20_MUS_CTNS_SS_BASES`), the Taskmaster challenges
(`I20_MUS_OM_TASKMASTER_COMBAT` / `_BOMB` / `_DRONE` / `_STEALTH` / `_TRAVERSAL` / `_BOSS_INTRO` / `_BOSS_FINALE`), every story fight (e.g. `I20_MUS_A2_120_PRISON`:
`A2_PRISON_040_YARD_FIGHT`, `_110_RAFT_CELLBLOCK_01`, `_150_RAFT_CELLBLOCK_02`, `_180_RAFT_ELECTRO_CHASE`, `DEATH`, `EMPTY`) and boss (`I20_MUS_VN_ELECTRO_FIGHT`,
`_VN_TOMBSTONE_FIGHT`, `_VN_RHINO_FIGHT`, `_A3_050_OTTOFIGHT`). Music starts with events such as `Play_MUS_set_o_traversal_ALL` (`1557686735`), stingers
`Play_MUS_combat_stinger` (`138438213`) and `Play_MUS_death_stinger` (`2484766463`), all in `sound/banks/i20_mus_quad.soundbank`.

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

## HUD pieces the mission scripts use: wave banner, boss health bar, countdown (2026-11-29)

Read from the script nodes' execute functions `[RE]`; the vanilla missions that use each node are in `recon/zone_script_nodes_4.0630.txt`. Not called from a mod yet.

- **Base wave banner** ("Wave 2/6", the hideout banner): `HUDBaseWaveMessageAction` (execute `exe+7e3db0`, input `Show`). The call it makes:
  `hud = exe+75e670(0)` (the player-0 HUD object), then **`exe+77bc30(q[hud+0x1a0], baseType, currentWave, maxWave)`** with `baseType` from the enum
  `0x369ccb8a` {0 kBaseFisk, 1 kBaseDemon, 2 kBaseSable, 3 kBasePrisoner, 4 kBaseHammerhead, 5 kBaseOlympus} (it picks the faction icon) and the two counts as ints.
  The function returns early unless a HUD flag byte (`[q[hud+0x1a0]+0x308] & 0x8f`) is set. `HUDBaseCompleteMessageAction` (same enum) is the "base cleared" banner.
  Vanilla uses: all `OM_BASE_*` hideouts (6, 4 or 5 waves), `TEST_CTNS_TM_PROTOTYPES`, the Taskmaster combat challenges.
- **Boss health bar**: `BossHealthAction` (execute `exe+7f2610`, inputs `Show` / `Clear`, value `Target`, data `ScanningDuration`, `JointName`, `YOffset`).
  Show: **`exe+76de20(q[hud+0x258], u32 target entity handle, float scanningDuration, u32 joint name hash, float yOffset)`**; clear: `exe+76dd60(q[hud+0x258])`.
  `BossPhaseScriptAction{Bot, PhaseIn, PhaseOut}` (`exe+32f320`) sets the phase segments of the same bar (component `BossHealth`).
- **Countdown timer**: `UICountDownAction` (execute `exe+7df360`; data `Tag`, `MessageText`, `StartTime`, `PreBigWarnCountdownTime`, `ShowFractions`; value `Viewer`,
  defaulting to the local player). It drives a network-synced `SyncedCountDownObject` on the synced HUD entity (`q[exe+7c2b5b0]`, see "Map and HUD markers" below).
  Every call takes `u32* viewer` (the player entity handle) first; the owner is the script's entity handle `[RE]`:
  - `Start`: **`exe+762830(u32* viewer, u32* owner, float seconds, u32 flags, void* nodeData, u8 0)`** (`SetNewTimeAndStart` is the same call with the new time);
  - `Show` (visible without running): `exe+762770(u32* viewer, u32* owner, float seconds, u32 flags, void* nodeData)`;
  - `Stop`: `exe+7628f0(u32* viewer)`; `Hide`: `exe+7626f0(u32* viewer)`; current time: `exe+75e6b0(u32* viewer, float* out)`.
  After a start or show the node also calls `exe+76ff70(q[hud+0x208], seconds)` (`hud = exe+75e670(0)`) and writes its render-target actor to `q[hud+0x208]+0x7b8`.
  `nodeData` is the node's own data block (tag and message text); a mod would need to build one with the `UICountDownActionPrius` fields `[I]`.
- **Combat challenge wave advance**: `ChallengeCombatAdvanceWaveAction{BotsRemaining, TimeElapsed}` (`exe+6062f0`) and `CombatChallengeAction{ChallengeName,
  CanRetryImmediately}` (inputs `Engage`, `Abandon`, `ShowReport`, `Complete`; `exe+c6b450`) are the Taskmaster combat challenges' wave and score logic
  (`TK_COMBAT_001..008`, `BC_/HH_/SS_COMBAT_01/02`).

## What the vanilla spawners do to a freshly spawned enemy (2026-11-29)

`[RE]`, not run. Every mission and hideout wave is a `SpawnerScriptAction` (execute `exe+20dbbc0`) pulling from a `SunsetSpawnerFactoryScriptAction` whose data is
`SunsetSpawnerFactoryPrius { BotData: BotSetupData }` (see [zones-and-mission-data](zones-and-mission-data.md) for how the prison uses them).
`BotSetupData` (0x18 bytes): `+0x8 SpawnEngagedWithHero`, `+0x9 ShootDuringIntro`, `+0xa IntroIsInterruptibleByDamage`, `+0xb IntroIsInterruptibleByAwareness`,
`+0xc IntroIsInterruptibleByModeControl`, `+0xd IntroAfterFinishingInvestigation` (bools), `+0x10 IntroSpeed` (enum `MovementStyle` {0 Walk, 1 Strafe, 2 Run}),
`+0x14 DisableIdleWander`.

When the factory's spawn lands, `SunsetSpawnerFactory` slot 14 (`exe+5025a0(factory, entity handle)`) finds the entity's `Bot` component (type `exe+6c6d2f0`) and calls
**`exe+2fed80(bot, &factory->BotData)`**: it copies the setup into `bot+0x160` (so `SpawnEngagedWithHero` lives at `bot+0x168`), then re-runs the bot's intro logic through
virtual slots `+0x88`, `+0x2a8`, `+0x290` and `+0x330`. Then `exe+502ff0(factory, bot)` hands out the factory's cover, perch and firepoint clues and initial targets
(`SunsetSpawnerFactoryInitialTargets`). A mod that spawns enemies itself and finds some standing idle should do the same: build a `BotSetupData` with
`SpawnEngagedWithHero = 1`, `IntroSpeed = Run`, `DisableIdleWander = 1` and call `exe+2fed80` on each new bot, before reaching for `EngageEvent` `[I]`.

## Making crowds meaner without more health: attack tokens and skirmish aggressors (2026-11-29)

`[RE]` unless marked; not run. Two levers decide how many enemies fight Spider-Man at the same time:

- **Skirmish aggressor count.** A fight's enemies belong to a skirmish, set up by the script node `SkirmishScriptAction` (execute `exe+49cc20` -> `exe+49d130`; values
  `SkirmishGroup`, `CombatArea`, `DefensiveAnchor`, `AggressorCount`, `IdleHomeAreas`, `MeleeEnemiesHide`; data `CanLoseTargets`, `CommsCheckMode`, `AllowIdleMotion`).
  The skirmish is a `JobManagerSkirmish` component (type `exe+6cb1fd0`, vtable `exe+385a1b0`); `exe+498210(groupId)` finds the one whose `d[+0x468]` is the actor group id.
  **`AggressorCount` is stored by `exe+499240(skirmish, n)` into `d[skirmish+0x75c]`, clamped to 128.** Vanilla values across all 823 skirmish nodes `[V]`: 0 (252 nodes),
  1-6 (most of the rest), 10, 20 (38 nodes), 25 once. Iterating `JobManagerSkirmish` components and raising `+0x75c` is the "more enemies attack at once" knob `[I]`.
- **Attack tokens per job pool.** `JobManagerAttack` components (type `exe+6caf790`, vtable `exe+3857908`) keep a copy of `JobManagerAttackPrius` at `+0x488`
  `[I, from the constructor exe+4745c0]`: `+0x490 AttackJobPool` {kNone, kSmallMelee, kLargeMelee, kStandardRanged, kLargeRanged}, **`+0x498 MaxAttackers`**,
  `+0x49c JobRepostTime`, `+0x4a0 AttackCycleHotTime`, `+0x4a4 AttackCycleHotMaxRepeat`, `+0x4a8 AttackCycleColdTime`, `+0x4ac AttackCycleColdChance`. Jobs live at
  `+0x50` (count `+0x450`). `MaxAttackers` per pool is how many melee or ranged enemies hold an attack token at once.
- Per bot, `BotData.AggressorDesire` (`+0x78`) and `ModeControlJobActionPrius.AggressorPenalty` weigh who gets to be an aggressor.

The vanilla "danger room" prototype (next to this in [zones-and-mission-data](zones-and-mission-data.md)) uses a skirmish with `AggressorCount` 1 and grows `MaxAlive`
instead.

## Teleporting the hero or an actor the way scripts do it: `PerformWarpEvent` (2026-11-29)

`[RE]`, not run. The script node `ActorWarpAction` (execute `exe+15a1f30`; values `Actors`, `Destination`, `Source`, `LookTarget`, `Facing`, `OffsetRotationX/Y/Z`;
data `ForceRelative`, `Reset`, `ResetType`, `ResetCamera`, `ForceLoadScreen`, `UniqueLoadScreenName`; 2,415 uses in vanilla zones) does not write transforms itself: per actor it
builds a **`PerformWarpEvent` (`0x38008fe3`, 0x240 bytes)** in `exe+15a6600` (to another actor) or `exe+15a71a0` (to a matrix) and sends it to that actor through
`exe+16d6020`, the same sender as `EngageEvent`. Payload: `+0x138 Destination` (DDLTransform), `+0x218 CheckpointHash`, `+0x21c DimensionCheckpointHash`,
`+0x220 DestinationActor`, `+0x224 LookTargetActor` (entity handles), `+0x228 ResetType` {kStand}, `+0x22c ResetState`, `+0x22d ResetCamera`, `+0x22e RelativeCamera`,
`+0x22f RequireAuthority`, `+0x230 ResetWeapons`, **`+0x231 ForceLoadScren`** (sic), `+0x232 Cloaked`, `+0x233 UseDestinationActorMatrix`, `+0x234 ForceMoveZero`,
`+0x238 UniqueLoadScreenHash`. So a far teleport with streaming and a loading screen (the arena entry, a restart at a fixed spot) is this event sent to the hero with
`ForceLoadScren = 1` and `ResetCamera = 1`, instead of writing the transform `[I]`. `CoopWarpAction` (`exe+9abdb0`) is the multi-character version.

## Map and HUD markers: `AddPOIAction` and the synced HUD entity (2026-11-29)

`[RE]`, not run. Objective markers, radar dots and map icons on an actor come from `AddPOIAction` (execute `exe+7e6650` -> `exe+7ed310`; inputs `Show` / `Clear`; 1,663 vanilla
uses). Data `AddPOIActionPrius`: `+0xc ObjectiveType` (enum `0x0ab31e8b`, 63 values: kGeneric, kProgress, kRandomCrime, kHazard, kButtonTriangle..., kWarning, kWaypoint,
kBracket...), `+0x10 Flags`, `+0x14/18/1c X/V/ZOffset`, `+0x20 CautionRange`, `+0x24 CriticalRange`, `+0x28 ClearOnUnload`, `+0x29 AddZipToGround`, `+0x30 Tag`,
`+0x40 OnlyShowOnRadar`, `+0x41 HasMapIcon`, `+0x44 MiniMapIcon` (enum `0x94bfb980`, 61 values: kEnemy, kHero, kFriendly, kObjective, kCrime, kAreaOfInterest...),
`+0x48 ClearMapIconOnClear`, `+0x4c ColorType` {kChallenge, kQuest, kMission, kMissionDLC1, kMissionDLC2, kMemoryPoint, ...}, `+0x50 PositionAOIAtVolume`, `+0x58 MissionName`.

For each target actor the node calls, with the actor's entity handle (`(w[ent+0x10] & 0x7ff) << 20 | (d[ent+0xc] & 0xfffff)`):
- **show: `exe+762e70(&out, &handle, &poiData)`** where `poiData` is the node's copy of the Prius from `ObjectiveType` on (node `+0xe8`); if `ObjectiveType` is 1,
  `exe+7630b0(&out, &handle, float range)` sets the ring range; `AddZipToGround` adds a `ZipToGroundTarget` component (zip point to the ground under the marker).
- **clear: `exe+762f90(&out, &handle, objectiveType)`**.

All three go to a `SyncedPOIObject` component on **the synced HUD entity whose handle is at `exe+7c2b5b0`**: the same entity carries `SyncedCountDownObject` (the
countdown above), `SyncedHUDVisibilityObject` (HUD part masks, [camera-time-and-input](camera-time-and-input.md)) and the other network-synced HUD state. A mod can put
the game's own objective marker and map icon on an arena dock or a boss with `exe+762e70` and a filled-in `poiData` `[I]`.

## Pausing (partial, 2026-11-29)

`[RE]`, not run. The pause menu (`GUI::PauseShellUI` slot 4 `exe+7c5590`, slot 5 `exe+7c58a0` for resume), every popup (`GUI::PopupBaseUI` slots 12/13), the loading UI and
`ModeGameplay` push and pop a **pause reason** on `GameAudioStateSystem` (static `exe+5d6a8d0`): **`exe+2ea280(&system, u8 reason)`** pushes (a stack of up to 8 reasons
at `+0x20`, count `+0x18`; the pause menu uses 2, 3 or 4), pauses the game's audio clock (`exe+197f0d0(clock, 1)`) and sends **`GamePausedEvent`** (`0x4d2d08c7`
`{+0x138 UserIndex, +0x13c Time}`) through the conduit; **`exe+2eaff0(&system, reason)`** pops it and sends `GameUnpausedEvent` (`0x0954df13` `{UserIndex, Time,
ElapsedTime, RequestId}`), handled by `DevstatsTimeKeeper` and `ProgressionSystem`. Popups send `GamePopupPausedEvent` / `...WithMusicEvent` / `...PuzzlePausedEvent`.
The pause menu also sets the byte `[exe+772e07c]` to 1 (and back to 0 on resume); that byte is tested and changed in about 25 places: deformable-mesh query submission (`exe+16be0d0` skips while it is set), atmosphere sync
(`exe+162f1b0` / `exe+162ff10`), and other render-side updates. It reads as "the pause menu is up, freeze render-side state"; what stops AI, physics and scripts is still `[?]`. `SetEnableUserPause` (`exe+95cc0`) is the script-side switch for whether the player may open the pause menu.

## Corpses: the corpse manager and its limits (2026-11-29)

`[RE]`, not run. Dead bots become `Corpse` components (type `exe+7bf75c0`) tracked by **`CorpseManager`** (static `exe+62a1b80`, vtable `exe+4f4d5f8`, update slot 12 ->
`exe+1da4510`): `d[+0x418]` corpse count, **`d[+0x428]` desired count, `d[+0x42c]` maximum** (-1 = use the defaults `d[exe+7c8c058]` / `d[exe+7c8c05c]`, filled from data
at run time). Each update deletes corpses that ask to go (`Corpse` slot `+0x30`) and, above the desired count, the oldest ones, at most `d[exe+7c8bcbc]` per frame, each with
**`exe+1f65260(entity)`**, the engine's actor delete (the same one `ActorDeleteAction` uses). Script nodes on top of it:
- `CorpseManagerSetLimitsScriptAction` (`exe+205d1f0`, input `Set`, values `Desired`, `Max`): `exe+1da4730(&manager, desired, max)` writes `+0x428` / `+0x42c`; destroying the node
  resets both to -1 (`exe+1da4270`). Vanilla uses it once (`NEG_CHASE`).
- `CorpseCleanupScriptAction` (`exe+205ce40`, inputs `ForceDelete`, `RequestDelete`): walks every `Corpse` and `DroppedWeapon` component and deletes them (25 vanilla uses, mostly
  before big setpieces).

For Endless Arena body pile-up between waves: call `exe+1da4730(exe+62a1b80, desired, max)` with small numbers, or the cleanup node's walk, instead of deleting entities by
hand `[I]`. The death states are `BotStateDeathAnim(Game/Local/Remote)`, `BotStateRagdoll(Game)`, `BotStateStunned`, `BotStateKnockUp`, `BotStateRecoverHealth`,
`BotStateHoverRecover`; events `BotRagdollSettledEvent`, `BotCorpseSeenEvent`, `AnimRagdollEvent`, `AnimDisableRagdollEvent`.

## Unkillable actors, the hero's health backstop, and showing another actor's health (2026-11-29)

`[RE]`, not run.
- **Invulnerable actor** (the vanilla way, 345 script uses): `SetDamageInvulnerableAction` (`exe+1f1af30`) builds a `DamageModifierConditionalInvulnerablePrius`
  (`+0x28 ModifierName`, `+0x38 Conditions[]`, `+0x48 Lifetime`, **`+0x4c AllowReacts`** (still flinches and staggers), `+0x50 DamageFilter[]` (enum `DamageTypes` {kNone, kMelee,
  kBullet, kFire, kExplosion, kHeal, ...}), `+0x60 AllegianceFilter`) and **adds a `DamageModifierConditionalInvulnerable` component** (type `exe+7c1f310`) to each target with
  `exe+159cb80(entity, &type, &prius)` (the generic add-component call); input `Off` removes it (`exe+1676720(component, 0)`). An "undying hunter" is a normal enemy with this
  component and `AllowReacts = 1`, so hits still land visibly `[I]`. `SetDamageMultiplierAction` (`exe+1f1aa30`, values `Target`, `Multiplier`; data filters,
  `ModifyOutgoingDamage`, `ApplyToKnockdown`) scales damage taken or dealt the same way (components `DamageModifierMultiplyScript` / `DamageModMultOutgoingScript`).
- **Hero health backstop** (Spider-Man cannot drop below a floor): `HeroHealthOptionsAction` inputs `EnableBackstop` / `DisableBackstop` call **`exe+82d5a0(hero entity, bool)`**,
  which sets `b[HeroHealth+0x155]` (component type `exe+6da57c0`). `HeroScriptedDeathAction` (`exe+9b4d90`) switches the hero to a scripted death instead of the normal one.
- **Another actor's health in the player's health bar**: `UIOverridePlayerHealthBarAction` (`exe+7df020`): `exe+772a90(q[exe+75e670(0) + 0x1c0], u32 actor entity handle)` shows
  that actor's health in the player bar; handle 0 restores the hero. Floating bars over actors: `HealthBarAction` (`exe+7dedd0`, inputs `Add` / `Remove`, data `VertOffset`, `Tag`).
  `UIForceHealthAction{HealthValue}` (`exe+7e1f80`) pins the displayed hero health.
- Other health levers: `HealthDropLimiterAction` (`exe+82b000`, `SetLimit` / `ClearLimit`: caps health-pack drops), `HealthDropScaleAction` (`exe+82adb0`), `DeathPlaneAction`
  (`exe+9b55c0`, the fall-death height), `SetFailOnDeathAction` / `SetReloadOnDeathAction{Checkpoint, DoRespawnAnimation}` (mission death handling).

## Marking special enemies: outlines and material overrides (2026-11-29)

`[RE]`, not run. The game has **no floating damage numbers** (no such UI class or string). Two vanilla ways to make an enemy look different:
- **Spider-sense outline**: `ToggleTrackingSenseAction` (`exe+8e5a50`; inputs `Activate`, `Deactivate`, `EnableScriptedPing`, `DisableScriptedPing`; data `OverrideExistingValues`,
  `ShowOnDeath`, `Type`) adds or updates `TrackingSenseTarget` / `TrackingHighlightFX` components (types `exe+6dd1f90`, `exe+6dd17a0`) through `exe+8e6330`, `exe+8e19e0`,
  `exe+8e66e0`, `exe+8e7820`. `Type` (enum `0xe5792ade`) picks the colour and shape: 0 kEnemy, 1 kAlly, 2 kAllyNoOutline, 3 kAllyDark, 4 kSmallGameObjective, 5 kGameObjective,
  6 kLargeGameObjective, 7 kEnvInteract, 8 kWeapon, 9 kHelicopterEnemy, 10 kEnvInteractCanUse, 11 kGameObjectiveNoOutline, 12 kSignal, 13 kAmbientBounds, 14 kInvestigateStimulus,
  15 kAmmoDrop, 16 kPipe. An elite could carry kGameObjective (yellow) instead of kEnemy `[I]`; 1,369 vanilla uses.
- **Whole-body material override**: `OverrideAllMaterialsAction` (`exe+bea4d0`; inputs `Override`, `Reset`; data `MaterialOverride`, a `.material` path) walks the target's
  `SkinManager` parts (`exe+20c9f20(skin, index, 0)`, count `d[skin+0x4c]`) and `HeadManager` and calls `exe+1772530(part, 0, material, 0)` on each. The Danger Room uses it
  with `materials/jn_fizzco_logo_holo/hologram_city_01.material` (hologram enemies). Any loaded material works the same way `[I]`.

## Split-screen leftovers: the client count and the viewport table (2026-11-29)

`[RE]`, not run. The engine still lays the screen out for several local players. `ClientManager` (static `exe+63c8f40`) keeps the number of local clients at `d[+0x130]`
(`exe+1efc090` reads it). When it is above 1, the player HUD (`GUI::PlayerHUD` slot 4, `exe+760250`) asks `ScreenSystem` (static `exe+63dc370`) for each view's rectangle with
`exe+205ae40(&ScreenSystem, &rect, viewIndex)` and sends them to the HUD movie with `setViewports`. The rectangle is picked by a per-view layout index at
`d[ScreenSystem+0x2e8 + view*4]` from a fixed table at `exe+63dc2a0` (x, y, width, height as fractions of the screen):

| index | rectangle | layout |
|---|---|---|
| 0 | 0, 0, 1, 1 | full screen |
| 1 / 2 | 0, 0, 1, 0.5 / 0, 0.5, 1, 0.5 | top / bottom halves |
| 3 / 4 | 0, 0, 0.68, 0.5 / 0.32, 0.5, 0.68, 0.5 | staggered halves |
| 5 / 6 | 0, 0, 0.5, 1 / 0.5, 0, 0.5, 1 | left / right halves |
| 7 / 8 | 0, 0.159, 0.5, 0.682 / 0.5, 0.159, 0.5, 0.682 | side by side, letterboxed |
| 9 | 0, 0, 0.5, 0.5 | a quarter |

The script side knows splitscreen too (`OverlayFadeAction`'s note: "If splitscreen, will be everyone (screen is shared)"). Whether the renderer still draws a second camera
into the second rectangle is not checked `[?]`.

## The spawner's settings and what vanilla uses (2026-11-29)

`SpawnerScriptAction` data fields (`recon/script_nodes_4.0630.txt` gives offsets), with the values vanilla zones set across 4,036 spawners that override anything `[V]`:
`LocationSelectionMethod` (Shuffle 1,597, **Spread** 646, InOrder 76, **FarFromPlayers** 9, CloseToPlayers 4), `TemplateSelectionMethod` (Shuffle / InOrder), `FactorySelectionMethod`
(FinishEach), `NumSpawns` (1 mostly; 255 = unlimited in 12), `MaxSimultaneousSpawns` (1 mostly, up to 20), `MaxActivations` (-1 = forever, 460), `RespawnDelayMin/Max` (0.1-4 / 1-7 s),
`InitialSpawnDelayMin/Max`, `SpawnIntervalMin/Max` (0-0.5 s), **`InViewValidate`** (don't spawn in view; on in 105), **`CheckNoLOS`** (102 on), **`SnapToNav`** (86 on),
`RandomizeX/Y/Z` (jitter inside the spawn volume; on by default in overrides), `ForceSpawn`, `OnNumDeadTrigger` (1-3), `MinDistanceFromPlayers`, `VertSpawnOffset`, `DoWarpEffects`.
Values: `NumSpawns`, `MaxAlive`, `SpawnIntoGroup`, `Factories`, `LastSpawn`, `Location(s)`, `Template(s)`; outputs `OnSpawned`, `OnAllSpawned`, `OnAllDead`, `Paused`. For an arena,
the vanilla "spawn out of view, on the navmesh, spread around" preset is `LocationSelectionMethod Spread` + `InViewValidate` + `CheckNoLOS` + `SnapToNav` `[I]`.
