# Zones, mission data and where scripts live

Pass of 2026-11-29 over the game's own asset archive (read-only, through `tools/assets/extract.py` and ALERT), no game files changed, nothing run in game.
Tags: `[V]` read from the assets, `[RE]` read in the exe, `[I]` inferred. Only names and counts are recorded here, no asset contents.

## There are no `.nodegraph` assets in MSMR: scripts live inside zones

ALERT's survey of the archive lists **no** asset with the nodegraph magic (`0x9E4E9BA4` / `0x5C8EA4C0`) for MSMR; Miles Morales has 101 `[V, from ALERT's notes]`.
Every guessed path such as `missions/gp_a2_prison/gp_a2_prison.nodegraph` is absent from the toc. The script nodes are stored in **`.zone`** assets: the zone
`levels/i20_city/overlay/StoryMission/GP_A2_PRISON/GP_A2_PRISON_Main.zone` (2.7 KB, 13 sections) holds the node classes `CheckMissionObjectiveAction`,
`OnMissionObjectiveEventAction`, `HexStreamingSourceAction`, `TriggerOnRegionLoad` and the mission and cinematic names `GP_A2_PRISON`, `GP_A2_PRISON_DOCKS_CIN`,
`GP_A2_PRISON_EXIT_CIN` beside its actor names (`POI_Arrival`, `POI_Raft_Find_Li_2`, `POI_Raft_Find_Electro_1/2`, ...) `[V]`. The built-graph layouts in
[systems-map](systems-map.md) ("The built `.nodegraph` format") apply to what the zone embeds `[I]`. Section `0x06ABCAB2` of a zone is the actor placements
(per actor a 4x4 transform, a 64-bit id and flags); `0xDC625B3D` is the actor-name list (ALERT names it). Which section holds the node list, and its exact
encoding, is `[?]`: a zone-graph dumper is the next step and should start from ALERT's `nodegraph/guessed.py` (tags `0xE5065650` header, `0xD8110E80` nodes,
`0x7884E530` connections, `0xA9894CDB` id mappings) to see whether zones reuse those tags. **Solved the same day, see the next section.**

## Reading a zone's script graph: `tools/assets/zonegraph.py`

`python tools/assets/zonegraph.py <extracted .zone> [--json out.json]` prints every node with its class, its data fields, its value inputs and its output links.
Layout `[V]`, checked on the prison zones (the sum of all nodes' link counts equals the link table's size exactly: 2,966 in `GP_A2_PRISON_INTERIOR`):

| Section | Content |
|---|---|
| `0x5E54ACCF` | nodes, 40 bytes: u64 node id, u64 id, u32 `(u16 input count, u16 first output link)`, u32 `(u16 output link count, u16 first value link)`, u32 `(u16 value link count, u16 ?)`, u32 class hash (CRC-32 of the class name), u32 data offset, u32 data size |
| `0xBEAB52E7` | links, 12 bytes: u32 pin hash on this node, u32 index of the other side (output links: a node; value links: a value entry), u32 pin hash on the other side |
| `0xD86A7934` | value entries, 32 bytes: u16 kind (2 float, 3 vector, 4 string, 5 actor, 1 not decoded), u16, u16 index (kind 4: string pool; kind 5: actor table), u16, u64 id, 16-byte payload (the float or vector; for an actor, its id) |
| `0x2300D240` | node data: each node's `<Class>Prius` fields that differ from the defaults, as one serialized-JSON object (ALERT's format) at the node's data offset |
| `0xEF8637D5` / `0x80D29828` | string pool (offsets into the DAT1 string area) and the strings' CRC-32s |
| `0x70682CB8` | actors, 32 bytes: u32 name index (`0xDC625B3D`), u32 asset index (`0x78684035`: n × u64 asset id, then n × path offset), u32 transform offset (`0x06ABCAB2`), u32 parent (-1 none), u32, u32, u64 actor id |

The generic input pin is `In` (`0x6a84a393`). Example, the whole of `GP_A2_PRISON_Main.zone`: an `OnMissionObjectiveEventAction` (`TriggerOnRegionLoad`) for
objective `GP_A2_PRISON_DOCKS_CIN` fires a `CheckMissionObjectiveAction` on `GP_A2_PRISON_EXIT_CIN`, whose `Active` / `Inactive` / `Complete` outputs drive a
`HexStreamingSourceAction` on the actor `Hex_STream_ref` (what the game streams around).

**How the prison mission makes its fights** (`GP_A2_PRISON_INTERIOR.zone`, 1,340 nodes) `[V]`: the most common classes are `DelayAction` 193, `SignalRelayAction` 163,
`PassThruAction` 131, `ConduitEventAction` 92, `OnMissionObjectiveEventAction` 59, `PlayDialogAction` 59, `OnEnterVolumeAction` 55, `ElectroChaseZipScriptAction` 46,
`ActorControlAction` 43, `SunsetSpawnerFactoryScriptAction` 31, `SpawnerScriptAction` 31, `OnNumAliveAction` 11, `EngageAction` 4. A wave is a
`SunsetSpawnerFactoryScriptAction` (value `Templates` = the enemy actor placed in the zone, `Locations` / `SecondaryLocations` = spawn points; data
`Factory.BotData {IntroSpeed Run/Walk, SpawnEngagedWithHero, StayEngaged, DisableIdleWander, IntroIsInterruptibleByDamage/Awareness, ShootDuringIntro}`) feeding a
`SpawnerScriptAction` (values `NumSpawns`, `MaxAlive`, `SpawnIntoGroup`, `Factories`; data `MaxSimultaneousSpawns 20`, `RespawnDelayMin 3`, `RespawnDelayMax 5`,
`CheckNoLOS false`, `OnNumDeadTrigger`; outputs `OnSpawned`, `OnAllSpawned`, `OnAllDead`), started by a mission objective and chained with `AndAction` /
`OnNumAliveAction {Comparison Equal, NumAlive}`. The templates are `enm_prison_super_meleethug` (23 factories), `enm_prison_super_shield_thug_nogrenade`,
`enm_prison_super_baton_thug` and, for the Electro fight, `jhill_electro_hover_test`. That is the vanilla recipe an Endless Arena prison wave would copy.

Mission metadata is a reflected config, `GameMissionConfig` / `StoryMissionData` (`MissionName`, `FailOnDeath`, `AllowAbandon`, `AbandonToMission`,
`AbandonCheckpoint`, `MissionUIType` {kGoldenPath, kChallenge, kBaseDemon, kBaseFisk, kBasePrisoner, kBaseSable, ...}, `Allow*WhileAvailable`,
`SnapshotSaveOnComplete`...), ordered by `MasterMissionOrderConfig` -> `MissionOrderData {MissionName, LockedByMission[], UnlockType {kMakeAvailable,
kMakeActive, kReloadActive}, DebugStartLoadout, EndOfCampaign}` (`fx.py ddl` prints the full layouts) `[RE]`.

## The level and its 12,337 zones

`levels/i20_city/i20_city.level` (17.9 MB) is the only level that ships. `configs/GameMacroConfig/GameMacroConfig.config` (mode "Campaign") also lists
`I20_Install_City`, `interior_test`, `Traversal_Prototypes`, `test/test_mechanics`, `test/test_character_review`, **`combat_setup`**, `test/test_i20_ped_reactions`,
`test/test_difficulty` and `test/wgood/test_wgood`, and none of those levels is in the toc; nor is `levels/sunset_city/sunset_city.level`, the other level path in
the exe `[V]`. The macro's one load point is mission `GP_A1_SWING_TUTORIAL`, checkpoint `CHK_V34_PETE_APT` (a new game).

The level names every zone by path (`grep -ao '[A-Za-z0-9_/.-]*\.zone'` over the extracted level lists them). By folder `[V]`: `openArea/Open_World` 9,170 (the
tiles, `Tile_<col><row>_...`), `overlay/StoryMission` 761, `overlay/CustomOverlay` 702, `overlay/ChallengeOverlay` 160, `overlay/Other` 93, `overlay/CrimeOverlay` 51,
`overlay/MultiplayerMission` 8, and per-interior `instance/<Name>` folders (Demons_Warehouse 32, Fisk_Tower 28, HammerHead_Speakeasy 27,
vn_scorpion_02_hallucinations 23, Project_Olympus_Bases 22, Homeless_Shelter 22, **Prison_Interior 21**, Ghost_Penthouse 20, ...).

**The prison (the Raft, which the maintainer calls Rykers)** `[V]`:
- Interior instance: `levels/i20_city/instance/Prison_Interior/` with `Prison_Interior/Raft_Int_Gameplay.zone`, `Raft_Ext_Gameplay.zone`, `Raft_Int_Tower.zone`,
  `Raft_Shared_Airlock.zone`, art, light, FX and audio zones, `Prison_Raft_HeliCrash/GP_A2_PRISON_HeliCrash_Gameplay.zone`, `GP_A2_SHADOW_OVERLAY.zone` and its own
  `ContainerNavData.zone` (the interior's navmesh).
- Mission overlays: `overlay/StoryMission/GP_A2_PRISON/` (13 zones: `_Main`, `_INTERIOR`, `_Interior_2`, `_EXT_GAMEPLAY`, `_RAFT_EXTERIOR`, `_INTRO_CIN`, `_Power`,
  `_Music`, `_atmosphere`, FX and audio). This confirms `GP_A2_PRISON` is the prison-break mission.
- The interior overlay places **`character/enemy/enm_meleethug/enm_prison_meleethug.actor`** and **`enm_prison_super_meleethug.actor`** (with
  `configs/thugbotmelee/prisonbotmelee.config`, `configs/statuseffectsconfig/enm_prison_super_melee_statusconfig.config`,
  `enm_prison_super_shield_statusconfig.config`, `configs/baseodmodelvariantconfig/enm_thug_raft_melee_modelvariant.config`,
  `configs/emergentvoconfigbot/bot_emergent_vo_escapedprisoner_melee.config`), plus the Electro fight configs (`configs/enemy/test/enm_electro_attack_config_phase02/03`).
  These are the prisoner enemies an Endless Arena prison wave would spawn.
- The open-world tiles around the island are impostor zones only (`i20r_impostors_rykers_*`), so the playable prison exists only while those instance zones are loaded.

**Co-op leftovers**: `overlay/MultiplayerMission/COOP_BC_01_GALLERY/` (exterior, interior combat, lights, global) and `COOP_BC_06_CONSTRUCTION/`, an instance
`instance/Coop_BC_Gallery/` with its own navmesh, and `overlay/StoryMission/CTNS_BC_01_INTRO/COOP_BC_01_GALLERT_INT_INVESTIGATE.zone`: Black Cat ("BC") co-op
missions that were cut, with their zones still shipped `[V]`. What their scripts contain `[V, zonecensus]`: `COOP_BC_01_GALLERY_INT_COMBAT`
(2,319 nodes) is an art-gallery defence: enemy "thieves" try to steal pieces (debug texts "Active Thieves {Number}", "Theft Failed", "Interupted"), with
`CoopWarpAction` nodes that warp the characters to fixed spots when they are off camera (`VOL_Check_For_Characters_On_Camera1/2`,
`VOL_Emergency_Cinematic_Warp_1/2`); its exterior and investigate zones use Black Cat's print-scanning tutorial (`TUT_CTNS_BC_FINDPRINTS`). `COOP_BC_06_CONSTRUCTION_Gameplay`
(1,395 nodes) is the zone the shipped DLC finale `CTNS_HH_FINALE` runs on (its objectives `CTNS_HH_04_FINALE_PIT_1`, "Keep thugs off of the cement controls"), with
`enm_hammerhead_boss_rough` and `BossPhaseScriptAction`: a co-op map that became single-player content. `CoopWarpAction` (data `WarpDelay`, `ResetWeapons`, `SpawnOrder`,
`LocationList {WarpType kObjectPerchNoDropIn, TargetLocation, LookTarget}`) is also used by 33 challenge overlays and 12 story zones. Other development folders still shipped: `overlay/StoryMission/TEST_CTNS_TM_PROTOTYPES` (12 zones),
`Core_Tech_Demo`, `TEMP_MARKETING_POSES`, `TEST_PHOTO_VIGNETTES`, `levels/I20_City/debug/Reference_Mission/`.

## The "Danger Room": a shipped prototype of an endless survival mode

`levels/I20_City/overlay/StoryMission/Danger_Room_01/Danger_Room_01_gp.zone` and `Danger_Room_02/Danger_Room_02_gp.zone` (67 nodes each) are a developer test of exactly
what Endless Arena does `[V, read with zonegraph.py]`. What `Danger_Room_02` does:

- On `ScriptStartedAction` it shows three on-screen counters with `PrototypeMessageAction` (the developer text node, see [systems-map](systems-map.md) "On-screen text"):
  "Enemies Defeated: {Number}" (x 100, y 425, size 32), "Danger Rating: {Number}" (y 375), "SCORE: {Number}" (y 475, size 48), all with `Duration -1` (stay up).
- A `TimerAction` of **15 s ("GrowTime")** raises the danger rating (`CounterAction`), and `MultiplyAction {Integer}` sets `MaxAlive = rating x 0.5`; another
  `AddAction` adds 2.5 s to the timer each round.
- A `SpawnerScriptAction` with `MaxActivations -1` (never stops), `NumSpawns 1`, `MaxAlive 3` (grown by the timer), no delays, fed by a `SunsetSpawnerFactoryScriptAction`
  with templates `enm_pistolthug`, `enm_riflethug`, `enm_meleethug` (Danger Room 01: `enm_meleethug` only), `BotData {SpawnEngagedWithHero true,
  IntroIsInterruptibleByDamage false, IntroIsInterruptibleByAwareness false}`, spawn volume `TempSapwnVol2`.
- Each spawn starts a `SkirmishScriptAction` (`AggressorCount 1`, a `combat_area_volume`, a defensive anchor) and gets `OverrideAllMaterialsAction` with
  `materials/jn_fizzco_logo_holo/hologram_city_01.material`: **the enemies are drawn as holograms**, like a danger-room simulation.
- `OnDeadAction {SignalMax -1}` counts kills into the score; `GetNumAliveAction` on the group, polled every frame (`OnFrameEventAction`), compares against `MaxAlive`.
- A second spawner keeps moving the spawn volume: it spawns a `lighttoggleable` prop at shuffled locations (`InViewValidate`), and `ActorWarpAction`s move the enemy
  spawn volume and a cube 2 m above it (the `DebugDrawArrow` / `DebugDrawVolume` nodes draw where).

The level also names three regions for it, `overlay/CustomOverlay/The_Danger_Room`, `The_Danger_Room_01` and `The_Danger_Room_02` (`.region` data is compiled into the level, not separate assets; the level names 1,887 regions in all). Whether a `GameMissionConfig` for it exists, so that the mission system could start it by name, is `[?]`: the level's mission-name strings include none with "DANGER". The save's mission list (251 missions, see [save-format](save-format.md)) has no Danger Room entry either, and the level's overlay-trigger data names none:
in vanilla **nothing ever loads it**. The way to bring it in is the overlay loader the scripts use (next section) with
`levels/i20_city/overlay/CustomOverlay/The_Danger_Room_02/The_Danger_Room_02.region` `[I]`. If it does, the overlay can be started
like any mission; if not, the zone is still a ready reference for wave pacing, and its hologram material is a free "simulation" look for arena enemies.
`TEMP_COMBAT_CAPTURES` (18 nodes) is a similar developer setup: four factories (`enm_thug_kingpin_melee`, `enm_slayer`, `enm_thug_kingpin_pistol`,
`enm_rocket_kingpin`, all `SpawnEngagedWithHero`) for capturing combat footage.

## Enemy roster, from every spawner in the game

All 3,035 `SunsetSpawnerFactoryScriptAction` and 2,223 `RandomSpawner2Action` nodes name 171 different template actors `[V]`. By faction, with a mission that uses each
(the full list with asset paths, counts and missions: `recon/spawn_templates_4.0630.txt`):
- **Fisk / Kingpin**: `enm_thug_kingpin_melee` (115 factories), `_pistol`, `_ranged`, `_baton`, `_shield`, `_sniper`, `enm_rocket_kingpin`, SWAT variants
  `enm_swat_kingpin_melee/_ranged_nogrenade/_shield(_nogrenade)/_baton/_rifle` (GP_A1_FISK, OM_BASE_FISK_*, OM_NYPD_FIN_01).
- **Inner Demons**: `enm_melee/rifle/pistol/baton/shield/sniper/rocket/slayer_innerdemon`, `enm_swordsman`, `enm_electricthug`, `enm_shadow_melee`, `enm_shadow_swordsman`.
- **Prisoners** (the Raft breakout and the prisoner bases): `enm_prison_meleethug` (93), `enm_prison_baton_thug`, `enm_prison_shield_thug`, `enm_prison_pistolthug`,
  `enm_thug_prison_rifle`, `enm_thug_prison_rpg`, `enm_thug_prison_heavy`, `enm_sniper_prison`; "super" variants `enm_prison_super_meleethug/_baton_thug/_pistolthug/
  _shield_thug(_nogrenade)`, `enm_thug_super_prison_rifle/_rpg`, `enm_thug_prison_super_heavy`, `enm_sniper_super_prison`, `enm_prison_whip`.
- **Sable**: `enm_baton/pistol/rifle/sniper/shield/rocket/jetpack_sableagent`.
- **Hammerhead / Maggia (DLC)**: `enm_thug_hammerhead_*`, `enm_thug_hammerhead02_*` (melee, ranged, pistol, baton, shieldrush, heavy, heavy_minigun), `_hammerhead03_*`,
  `enm_whip_hammerhead02/03`, `enm_rocket/sniper/jetpack_hammerhead*`, `enm_*_maggia`.
- **Taskmaster challenges**: `enm_taskmaster_rifle/meleethug/pistol/shield/rocket/baton/heavy/sniper`.
- **Tombstone**: `enm_thug_tombstone_melee/pistol/rifle`, `enm_thug_tombstone_dosed_melee`.
- **Bosses and characters spawned by the same spawner nodes as thugs** (paths under `character/enemy/` unless shown): `enm_meleethug/enm_kingpin_boss.actor`
  (GP_A1_FISK_Atrium_Top), `enm_meleethug/docock.actor` (GP_A3_OTTOFIGHT), `enm_meleethug/rhino.actor` and `enm_meleethug/scorpion.actor` (VN_RHINO_FIGHT),
  `enm_meleethug/enm_tombstone.actor` and `enm_tombstone_chain.actor` (VN_TOMBSTONE_FIGHT), `villains/shocker_chase.actor` (V10_SHOCKER_CHASE1),
  `villains/jhill_electro_hover_test.actor` (GP_A2_PRISON, VN_ELECTRO_FIGHT), `characters/npc/npc_vulture/npc_vulture.actor` (VN_ELECTRO_FIGHT),
  `enm_riflethug/enm_hammerhead_boss_rough.actor` (COOP_BC_06_CONSTRUCTION, the cut co-op mission), `enm_riflethug/enm_silver_sable_ctns.actor`,
  `characters/enemy/enm_silver_sable_craft/enm_silver_sable_craft.actor` (Silver Lining), `enm_meleethug/npc_taskmaster.actor` (every Taskmaster challenge),
  `enm_riflethug/enm_mrnegative_swordsman.actor`, `enm_riflethug/enm_mrnegative_truckchase_combat.actor`, `enm_meleethug/npc_imposter_spiderman(_fight).actor`,
  `character/civilian/npc_screwball.actor`, `enm_riflethug/ally_silver_sable.actor`, `character/civilian/npc_milesmorales.actor`. Being spawned by an ordinary
  spawner in vanilla is evidence each can be spawned outside its arena; whether its boss logic runs without the fight's other script nodes is `[?]`.

## Every chase in the game, from the zone scripts

`[V, zonecensus]` (story and DLC missions, crimes `RC_*`, challenges). Node counts per mission; the chase config named in the node data where there is one:

| Mission | Chase nodes | Config |
|---|---|---|
| `CTNS_BC_02_CHASE_02` (Black Cat chase, DLC 1) | `ChaseAssist` 128, `ChasePointLaunchTo` 19, `ChaseGrappleTo` 11, `ChaseTether` 6, `ChaseStart` 4 | `configs/blackcat/enm_blackcat_chaseconfig.config` |
| `CTNS_SS_SB_WRAPUP` (Screwball chase, DLC 3) | `ChaseAssist` 111, `ChasePointLaunchTo` 25, `ChaseGrappleTo` 17, `ChaseTether` 2, `ChaseStart` 1 | same Black Cat chase config |
| `GP_A2_PRISON` (Electro on the Raft) | `ElectroChaseZip` 46, `ElectroChaseWait` 17, `ChaseStart` 4, `TraversalChaseTarget` 2 | `configs/other/electrochaseconfig.config` |
| `GP_A3_NYPD_UES_APPROACH` | `ElectroChaseZip` 5, `ChaseStart` 1 | Electro chase config |
| `V10_SHOCKER_CHASE1` | `ChaseAssist` 10, `ChaseTetherIdealDistance` 5, `...TimedReduce` 5, `...HeroHeight` 4, `ChaseStart` 4 | `configs/other/ShockerChaseConfig.config` |
| `NEG_CHASE` | `ChaserVehicle` 11, `ChaseTether` 4, `ChaseStart` 4, `ChaseAssist` 4 | |
| `GP_A1_CONSTRUCTION`, `GP_A1_SHIPYARD`, `CTNS_SS_DISASTER` | `ChaseTether`, `ChaseFollowCurve`, `ChaseStart`, `TraversalChaseTarget` | |
| `CTNS_SS_CHASE` (Silver Sable car chase) | `ChaserVehicle` 33, `FleeVehicle` 8 | |
| `OM_DEMONS_STORY_TAIL` (tail the demon) | `TraversalChaseTarget` 6 (`npc_demontail_heistman`, a taxi, a subway car), `FleeVehicle`, `ChaserVehicle` | |
| Crimes `RC_CTNS_VehicleBomb`, `RC_DMN_VehicleBomb`, `RC_PRS_Joyride`, `RC_CTNS_WitnessEscort`, `RC_CTNS_APCPatrol`, `RC_*ChaseInProgress`, `RC_CTNS_FactionVehicleChase`, `RC_PRS_VsSableAPC`, `RC_PRS_Riot` | `ChaserVehicle` + `FleeVehicle` | |
| Taskmaster drone races `TK_DRONE_000..006`, `TK_DRONE_INTRO`; DLC `BC_DRONE_01`, `HH_DRONE_01/02` | one `ChallengeDroneChase(CTNS)Action` each, data `DroneChasePrius {Destination, Drone, DronePath, MarkersGroup}`, values `ScoreTier1/2/3` (8000/16000/24000), `ParTime` 120 | |
| Pigeons and collectibles `Collectible_PigeonChase`, `Collectible_CTNS_01`, `OM_FISK_BASE_INTRO_02` | `ChaseGameControlScriptAction` | |
| Tests `TEST_CAR_TAKEDOWN_QUICK`, `TEST_CTNS_CAR_CHALLENGE`, `TEST_CTNS_BOMB_CHALLENGE`, `HH_CAR_01` | `FleeVehicle` with `veh_crimes_car/truck/motorcycle/apc_with_turret`, `veh_suv_shooter` | |

The on-foot chase recipe (Black Cat, Screwball, Shocker, Electro) is `ChaseStartScriptAction{Bot, ChaseConfig, AllowCombatCamera}` on the fleeing character, steered
along authored points by `ChasePointLaunchTo` / `ChaseGrappleTo` / `ChaseFollowCurve` / `ChaseJumpTo` / `ChaseVaultOver` / `ChaseSlideTo`, with the distance kept by
`ChaseTether*` nodes and the hero helped by `ChaseAssistAction`. The vehicle recipe is `FleeVehicleScriptAction` on the target car and `ChaserVehicleScriptAction`
(`Vehicle`, `TargetVehicle`) on police cars.

## Voice lines: who speaks, by tag prefix

`PlayDialogAction` (execute `exe+bdbcd0`; inputs `Play` / `Stop`; values `Target` (the speaker actor), `Tag`; data `Tag`, `Priority`, `InterruptSamePriorityLines`, `Queue`,
`MaxQueueTime`, `StopOnHeroDeath`, `StopForCinematics`, `CantBeInterrupted`, `InhibitEmergentVO`...; needs a `PlayDialogComponent` on the speaker) plays one VO line by
its **tag**, `<SPEAKER>_<context>_<number>`; 10,708 nodes in the zones `[V]`. Speaker codes, by number of scripted lines: `SPID` Spider-Man 3,797, `MARY` MJ 572,
`PETE` Peter (unmasked) 257, `TASK` Taskmaster 202, `YURI` 176, `SABL` Silver Sable 106, `JEFF` 103, `MILE` Miles 99, `MART` Martin Li 92, `OTTO` 86, `BCAT` Black Cat 49,
`SCRW` Screwball 59, `HAMM` Hammerhead 39, `FISK` 40, `RHIN` Rhino 27, `SCOR` Scorpion 18, `TOMB` Tombstone 16, `HARY` Harry 18, `AUNT` May 18, `DMAC` / `THER` / `FRED` (DLC
quest givers), and generic enemy voices (`FMT1..3` Fisk melee thugs, `HHT1..9` Hammerhead thugs, `SAG1..5` Sable agents, `PRT1` / `PMT2` prisoners, `MPO1..3` / `MPD1..4` /
`FPD1..2` police, `MID1..3` / `RID1..2` demons). Contexts: `M_A1_*` main story, `CNTS_*` / `CTNS1..3_*` the three DLCs, `MQ_*` / `Q_*` side quests, `GEN_*` generic barks,
`DV_*` villain fight lines. Line texts are not recorded here. An ally mod that wants Black Cat or Silver Sable to speak can pick from the `BCAT_*` / `SABL_*` tags
(`zonecensus.py` output lists them) and play them through the same node class or its `Dialog` / `PlayDialogComponent` path `[I]`.


## Loading an overlay region by hand: `OverlayAction`

`[RE]`, not run. Overlays (mission dressing, crimes, the Danger Room) are `.region` entries compiled into the level. The level's serialized section `0x339C970E` holds, per
mission, the objective list (`GameMissionObjective {ObjectiveName, Checkpoint, LightingMode, AllowCrimes, AllowVignettes, AllowCollectibles, HeroCharacter, HideObjective,
LocTag...}`, 1,342 of them) and per overlay the trigger that loads it (`DuringMissionObjectivesTriggerPrius {MissionName, StartObjectiveName, EndObjectiveName}` 168,
`MissionStateTriggerPrius` 163, `MissionCampaignOverlayTriggerPrius` 104, `FactionBaseOverlayTriggerPrius` 64, `MissionCompleteTriggerPrius` 78, `And/Or/NotOverlayOperatorPrius`,
`RegionLoadedTriggerPrius`, `GlobalSaveTableTriggerPrius`, ...) `[V]`. Scripts can also load one directly with the node `OverlayAction` (execute `exe+1f68940`; inputs `Load` /
`Unload`; data `Overlay` (the `.region` path), `AutoUnload`, `UseAsListener`; 10 vanilla uses, e.g. `GP_A2_GCT` swapping `gp_a2_gct_pristine` / `gp_a2_gct_damaged`, and the open-world
tile `Tile_Q18` loading **`overlay/CustomOverlay/E3_2018_RaftIntro/E3_2018_RaftIntro.region`**, the 2018 E3 demo's Raft intro):

```
world = q[exe+7c37560]                       // exe+1f707e0 returns it; d[world+0xe3cb0] is the world loading state
idx   = exe+1f6fbd0(world, &regionRef)       // -> world+0xe2060 region manager; -1 if the level has no such region
rec   = exe+1f70a30(world, idx)              // region record; b[rec+0x36] & 4 = loaded
exe+1f73580(world, &regionRef)               // load (refused while the loading state is 0x17..0x19)
exe+1f735a0(world, &regionRef)               // unload
```

`regionRef` is the node's stored form of the `Overlay` file field (node `+0x60`); that it is the CRC-64 asset id of the lower-case path, as for every other asset, is `[I]`.

## What the open-world tiles script

`zonecensus.py` over the 10,027 open-world and level-root zones: 1,863 carry scripts, 62,352 nodes `[V]` (the class index `recon/zone_script_nodes_4.0630.txt` marks them
`open:<tile>`). Per tile there are layered zones: `Tile_<col><row>_ground.zone` (always), `_ground_overlay_act1_2.zone` (Acts 1-2) and `_ground_overlay_act3.zone` (Act 3),
plus day/night and faction-base variants (`_ground_overlay_prisoner_harlem_active_complete`, `_sable_upperwest_inactive`, ...).
- **Backpacks and collectibles**: each act overlay holds the same 910 pickups, each an `OnUsedAction` -> `NewspaperAction` + `UINewspaperPopupAction` + `UICounterAction`
  + `UnlockScriptedTrophyAction` chain, gated by `CheckMissionAction`; Act 3 adds about 10,000 `ActorControlAction`s (the act's world dressing switched on and off).
- **Ground zones**: 1,304 `CheckMissionAction`, 774 `OnEnterVolumeAction`, camera and fade nodes; 328 `ShowPauseAction {MapReveal {Icons [...]}}` (the map-reveal of research
  stations, landmarks, challenges); 305 `StartMissionAction` that all start **`TEST_MJ_PHOTO_BOUNTY`**, a leftover test mission, plus the weather-station side missions.
- Global zones: `I20_Global_GP.zone` (2,766 nodes of vector maths and `DebugDrawCapsuleAction`: a global gameplay helper), `i20_Global_Intel_Towers.zone`, `I20_Global_Map_Icons.zone`,
  `I20_Global_Trains.zone`, `I20_Map_Reveals.zone`, `I20_Global_Audio_Script.zone`; crime and vignette zones per district (`I20_Crimes_<District>_SableCheckp` / `_SableRooftop`,
  `I20_Vig_<District>_PoliceDemonArrest`).

## Trigger volumes and text entry

**Volumes** `[V]` (zonecensus over all zones): the trigger workhorse is `OnEnterVolumeAction` (6,606 nodes; `exe+2063650`; inputs `Activate` / `Deactivate`; values `Locations` (the
volume actors), `Targets` (who counts; empty = the hero), `Inside`, `Instigator`, `Volume`; outputs **`OnEnter`**, **`OnLeave`**, `OnEmpty`, `OnFull`; data `StartActive`, `SignalMax`,
`IncludeDead`, `SignalEmptyOnActivate`), then `ActorVolumeAction` (718; values `Actors`, `Locations`; outputs `IsTrue` / `IsFalse`: "is this actor inside"), `ClosestPointInVolumeAction`
(250), `RandomPointInVolumeAction` (108), `OnLookAtActorAction{MaxDistance}` (look triggers), `BotSetConstrainVolumeAction` (keep bots inside). The volume actors placed in zones are
`required/actors/staticvolume.actor` (2,957 uses), `triggervolume.actor` (1,855), `missionboundvolume.actor` (180, mission bounds), `spawn_volume.actor` (168),
`vol_missionstart.actor` (138, the mission-start rings), `simplepromptvolume.actor` (77, "press to interact" prompts), `prototypebuttoninputvolume.actor` (73),
`vol_herosetupvolume.actor`, `vol_camera_overshoulder.actor`, `vol_inworldpromptvolume.actor` (the 910 backpack prompts). A mod trigger is the same pairing: a volume actor
placed somewhere and a check of the hero's position against it, or the actor's own volume component `[I]`.

**Text entry** `[RE]`: the game has an `OSKeyboard` component (vtable `exe+3cf8518`, created by `GameModeControl` slot 24) and listens for Steam's
`GamepadTextInputDismissed` callback (`SteamInputHandler`), so on-screen text input goes through Steam's gamepad text box. The call that opens it was not traced; a mod can call
Steam's own `SteamAPI_ISteamUtils_ShowGamepadTextInput` export from `steam_api64.dll`, which the game already loads `[I]`.

## Black Cat and Silver Sable as actors

`[V]` from the zone scripts. **Black Cat** exists as one gameplay actor, `character/enemy/villains/enm_blackcat_chase.actor`, used by the DLC chases (`CTNS_BC_02_CHASE_02`,
`CTNS_BC_03_SMBCAT`, `CTNS_BC_04_FINALE`) with `ChaseStartScriptAction` + `configs/blackcat/enm_blackcat_chaseconfig.config`, `BlackCatThrowGrenadeScriptAction {ShotConfig
configs/enemy/enm_blackcat_flashbang_leg02.config / _no_throw.config, AimMode kAimRequestTarget, ThrowStyle kThrowRunning / kThrowTrain}` (18 uses) and
`BlackCatCommandPerchAttackScriptAction` (5): a fleeing, grenade-throwing, perch-attacking chase character, not a brawler; the cut co-op content left no playable Black Cat.
**Silver Sable**: `character/enemy/enm_riflethug/ally_silver_sable.actor` (an allied fighter in `CTNS_SS_INFILTRATION_LAB`), `enm_riflethug/enm_silver_sable_ctns.actor`
(`CTNS_SS_INTRO`), `character/civilian/npc_silver_sable_unarmed.actor` (`GP_A3_NORMANAPT`), `characters/npc/npc_silversable/npc_silversable_craft_pilot.actor` and the hover craft
boss `characters/enemy/enm_silver_sable_craft/enm_silver_sable_craft.actor`. Of the two, only `ally_silver_sable` is built to fight on Spider-Man's side.

## Interactive props: throwables, kickables, yankables, breakables

`[V]` from zone script values (prop actors named in script nodes; the far larger number placed without scripts is not counted). By name suffix: **kickable** (3,405 references:
boxes, paint cans, bottles, buckets, toolboxes, `meleekickable_powerbox`), **breakable** (2,983), **throwable** (1,047: `lw_gbl_prop_metal_barrel_01_throwable`,
`lw_construction_concretebag_single_01_throwable`, `lw_sable_portable_generator_01_throwable`, `gm_tombstone_motorcycle_throwable`, `lw_bank_pillar_static_largethrowable`,
`drone_pathfollower_throwable`), **yankable** (668: scaffolding, shipping containers, fire hydrants, `ctns_sedan_yankable`, Sable observation towers and cage doors), and
`explosivebarrelshot.actor`. The script levers on them: `KickableSetInteractableAction` (`exe+1f63a70`, inputs `Interactable` / `NotInteractable`, component `KickableComponent`; 290 uses),
`GetKickablesInVolumesAction` (`exe+1f63ce0`), `MeleeInteractableManagerAction` (`exe+6a6a30`; `EnableAll`, `DisableAll`, `EnableByLocator`, `DisableByLocator`, `OverrideMaterials`;
the web-yank environment attacks, 272 uses), `ForceTargetWebYankAndThrowAction` (`exe+9ad530`, `YankForcedTarget`: make Spider-Man yank one specific prop), `BreakableChunkCleanupAction
{CleanupChunkTypes, FadeOutChunks}` (`exe+1e05ad0`, clear debris in volumes), `BreakableSetManualDamageAction`, `DamageVolumeScriptAction {WarmUpTime, DamageOnTime, DamageOffTime}`
(`exe+1ed4dc0`, timed hazard volumes, e.g. the steam in `GP_A1_GALLERY`) and `DamageSphereAction` (one-off area damage). Spawning one of these prop actors with the normal actor
spawn gives an arena its environmental attacks `[I]`.

## Mission boundaries, replays, and racing leftovers

`[V]` zone scripts, `[RE]` node pins. **Boundaries** are scripted, not a system: a `missionboundvolume.actor` (180 uses) watched by `OnEnterVolumeAction` (`OnLeave` /
`OnEnter`), which shows `HUDMessageAction {LocTag HELP_GEN_LEAVING_MISSION, MessageText "Leaving the Mission, Turn Back!", Duration -1}` (or the tutorial-box variant) and, after a
`TimerAction`, fails or abandons the mission (`FailMissionAction`, `RandomCrimesStateChangeAction.Abandon`). A mod arena boundary can reuse the same loc tag for the warning.
**Replays**: `ReplayMissionAction{MissionName, ForceReload}` (`exe+2019ed0`) and `IsMissionReplayAction{MissionName, CheckTypeIfComplete}` (`exe+201a110`, outputs `IsFirstPlaythrough`),
`MissionReplayEndEvent`; the mission graph has `ReplayBranchNode` / `ReplayBranchEndNode`. **Racing**: the game has no ghost or rival-racer system; timed runs are the drone races
(`ChallengeDroneChaseAction`, score tiers and par time) and `TimerAction` / `UICountDownAction`. Other useful scripted helpers: `ActorBoundsAction{Actor, Radius}`, and
`UnleashBotAgainstBotScriptAction{Bot, InitialMisses, WeaponEquipIndex}` (`exe+3e0b80`, inputs `Unleash` / `Leash`: point an enemy's guns at another bot, for staged fights).

## Open-world tile grid and world coordinates

`[V]`, fitted from the median actor position of 40 randomly chosen `Tile_<letter><number>_ground.zone` files (actor transforms from section `0x06ABCAB2`, translation row). Every
sample fits: tiles are **128 m squares**, Y is up, and

```
tile letter L (A = 0, B = 1, ...), tile number N:
    x in [128 * (L - 11), 128 * (L - 11) + 128)      // column L = 11 ('L') starts at x = 0
    z in [128 * (N - 25), 128 * (N - 25) + 128)      // row 25 starts at z = 0
so tile = (chr('A' + floor(x / 128) + 11), floor(z / 128) + 25)
```

The world origin is the south-west corner of tile `L25` (between Hell's Kitchen and Midtown, near the middle of the island). Samples: `A8` (-1333, -2077), `H21` (-466, -424),
`L16` (79, -1062), `M45` (206, 2606), `V35` (1332, 1358). The 9,170 open-world zones are these tiles' layers. Positions are baked into the zones, so they are the same in every
build that ships the same zones; a patch that rebuilt the level could move props but not the grid `[I]`. District lookup from a position is `DistrictSystem` (see
[systems-map](systems-map.md) "Districts").

## Cut, test and demo content still named in the level

`[V]`, names only, from `levels/i20_city/i20_city.level` (2,177 checkpoint names `CHK_*` in all). Whether each still has a working setup behind it is `[?]`; a checkpoint name is what
the mission system's reload-checkpoint and `CheckpointWarpAction` take.
- **Co-op**: `CHK_COOP_CHASE_DEMO`, `CHK_COOP_CRIME_DEMO`, **`CHK_COOP_RACE_DEMO`**, **`CHK_COOP_RACE_HAR_01`** (a co-op race in Harlem), `CHK_COOP_PATROL_05` / `_K28` / `_P31` / `_R39`,
  `CHK_T37_COOP_PATROL`, and Black Cat co-op story checkpoints `CHK_COOP_BC_04_DRUGLAB_START`, `CHK_COOP_BC_06_CONSTRUCTION_SITE_START` / `_TOP` / `_TOP_2` / `_TRUCK`,
  `CHK_COOP_BC_08_CASINO_start` (missions 01, 04, 06 and 08 of a cut Black Cat co-op campaign; 01 and 06 have zones, see above); mission objectives still carry a `CoopHeroCharacter` field.
- **E3 and press demos**: `CHK_E3_2016_Shot002`, `CHK_E3_DEMO_COMBAT_START` / `_FINISHED`, `CHK_E3_DEMO_REVEAL_FINISHED`, `CHK_PRISON_E3_CINE_SHORE_SHOT`, `CHK_RAFT_EXIT_E3_ONLY_CIN`,
  `CHK_TEST_E3_TRAILER_CINE2`, `CHK_GAMEINFORMER_DEMO_START`, `CHK_BCATCHASE_DEMO_START`, `CHK_H33_BCAT_CHASE_DEMO`, `CHK_CTNS_COMBAT_CHALLENGE_DEMO`, `CHK_CTNS_KIDNAPPING_DEMO(_COMBAT)`,
  `CHK_CORE_TECH_DEMO` (+ `_BP`, `_FDC`, `_FT`, `_TS`, `_WS`), and the overlay `E3_2018_RaftIntro` loaded from tile `Q18` (the E3 2018 Raft opening, the same E3 build as the start
  screen in [start-screen](start-screen.md)).
- **Test areas**: `CHK_P35_CHARACTER_TEST_AREA`, `CHK_TRAVERSAL_WALL_TESTS`, `CHK_TEST_TRAFFIC_CORNER`, `CHK_TEST_ATMOCAM`, `CHK_ELECTRO_BOSS_TEST`, `CHK_SHOCKER_CHASE_TEST`,
  `CHK_SABLE_DRILL_TEST`, `CHK_SS_HOVERCRAFT_TEST_*`, `CHK_JH_HOVER_TESTING`, `CHK_PENTHOUSE_GARAGE_TEST`, `CHK_K37_impostor_test`, `CHK_I37_NEG_CrashTest`, `CHK_GP_A1_EVICTED_MP_TEST`,
  and one forced-crime checkpoint per crime type (`CHK_TEST_CRIMES_ASSAULT`, `_BREAKIN`, `_DRUGDEAL_GROUND`, `_DRUGDEAL_ROOFTOP`, **`_FORCE_CAR_CHASE`**, `_POLICE_SHOOTOUT`,
  `_PURSE_SNATCH(_SEQUENCE)`, `_STORE_ROBBERY_12M_DELI`, `_STORE_ROBBERY_GAMESHOP`, `_VAN_ESCAPE`).
- **Marketing**: `TEMP_MARKETING` with poses and props (`TEMP_MARKETING_POSES`, `_POSE_BACKPACK`, `_POSE_INFINITY(_WAR_CINEMA_AD)`, `_EMPIRE_STATE`, `_DEMONPHONE`, `_MILES_MORALES`,
  `_MISTER_NEGATIVE`, `_SHOCKER`, `_MARTIN_LI`), `TEMP_COMBAT_CAPTURES(_HEAVY/_MELEE/_PISTOL/_ROCKET)`, plus `Danger_Room_01/02` and `ENCOUNTERS_PROTOTYPE_TEST` above.

## Script cameras and cinematic hand-off

`[RE]` node pins, `[V]` usage counts. A scripted camera is a placed **camera actor** (component `Camera`, type `exe+7462340`) switched on with `ActivateCameraAction` (`exe+1e309d0`,
1,069 uses; values `Hero`, `Camera`, `CameraTarget`, `BlendTime`, `AudioTarget`; data `TransitionType`, `BlendTime`, `BlendEaseIn`, `BlendEaseOut`, `PruneType`, `HighPriority`,
`ActivateLocal`, `DuplicateCameraOnActivate`; it fills a transition block with `exe+1641ab0` and applies it with `exe+1645730`) and handed back with `DeactivateCameraAction`
(`exe+1e30f60`; `NextLookAt`, `ResetNext`); `SetCameraFOVAction`, `CameraShakeAction {CameraShakeConfig, InnerRadius, OuterRadius}` and `CameraPositionAction` adjust it. A finish-line
moment = `CinematicPlayerStateAction{Flags}` (`exe+9aaee0`, locks the hero into cinematic state; flags such as `kHeroInputLock`, `kHeroInvulnerable`, `kHUDHidden`, `kStylePaused`,
`kDisableFastTravel`, `kHeroNotTargatable` appear in the zone data) + `HeroPlayScriptedAnimAction{Target, RelativeActor, FaceAtActor, DriverName}` (`exe+9b22e0`, play a named
animation driver on the hero) + a camera actor activated with a blend; real cutscenes are `Cinematic2Action{Cinematic2}` on a `Cinematic2Component` actor. An orbit needs a camera
actor that moves; the game moves camera actors along curves with the generic mover nodes `[I]`.
