# Inventory, suit powers and mods

## Inventory, suit powers and mods

- Perks, suit mods, suit powers and gear are **inventory items keyed by their config asset id**. `GameInventoryManager`
  (vtable exe+38e3148) routes each item to a sub-inventory. Vfuncs: 16 (exe+1f5b720) `Add(mgr, &result, asset_id, count)`;
  19 (exe+1f5b9d0) `Remove`; 18 (exe+1f5b880) probably a count query; 45 (exe+bbf790) `CanAdd`. **[RE/verified for Add/Remove]**
- The suit loadout slots (power = slot 1, mods = slots 2..4) can be emptied and locked; `runloadout.cpp` saves, empties, restores. A
  hardware write watchpoint on the loadout block found the code that equips mods. **[verified]**
- **Item text** (names/descriptions come from the game; the mod never hard-codes them): item data record -> name hash `+0x24`,
  description hash `+0x34`, format argument `+0x38`, icon `char* +0x48`, preview video config `char* +0xA0`, preview image `char* +0xB8`,
  category `+0x1D0`. Localization lookup `exe+1749970(hash, 0)` returns a `char*`; formatting `exe+1bc1b10` (snprintf-like). Item
  manager at `exe+70957c0`. `inv text <id>` prints both.
- Suit powers and mods do nothing useful in an arena include: Quips, Sound Of Silence, Combat Analyzer, Proximity Sensor, Long Range
  Scanner, Silent Step, Bio Scanner (see the curation notes in LEDGER).


## How the vanilla gadget challenges swap Spider-Man's gadgets (2026-11-29)

`[V]` from the zone scripts (`tools/assets/zonecensus.py`), `[RE]` for the calls; not run. The Taskmaster and DLC gadget challenges (`BC_GADGET_01..03`, `HH_GADGET_01`,
`SS_GADGET_01`, the 73 prototypes in `TEST_CTNS_TM_PROTOTYPES`) do exactly what an arena needs for "bare" or borrowed gadgets:

1. `SaveWeaponItemsAction.Save` (execute `exe+bc98d0`; data `ItemConfig[]` = the list of gadget item configs, `RestoreOnDestroy`, `RestoreOnMissionEnd`) remembers the
   player's gadget items (all eight `configs/equipment/wpn_*_item.config`: `wpn_webblast`, `wpn_electricweb`, `wpn_webbomb`, `wpn_proximitymine`, `wpn_impactweb`,
   `wpn_spiderdrone`, `wpn_shockerblast`, `wpn_airlauncher`).
2. `RemoveFromInventoryAction` (`exe+bc8bc0`) removes each, then `AddToInventoryAction` (`exe+bc86f0`; data `ItemConfig`, `Count`; value `Target`, `ItemCount`) gives the
   challenge's gadget. The add sends the network message type `exe+6e0a3d0` with `{config asset id, count}` to the target through `MsgSend` (`exe+2142440`), and in
   single player lands in `GameInventoryManager` slot 16 (`Add`, above).
3. `SaveWeaponItemsAction.Restore` gives the saved items back (also automatic on mission end or node destruction when the flags are set).

`CheckInventoryAction{Items[]}` (`exe+bc7f40`) tests for items, `GetItemCountAction` counts. Other uses: the photo gadget for Spider-Man and MJ
(`gdgt_photogadget(_MJ/_autoaimmode)_item`), `gdgt_distractionlure_item`, and a suit loadout given as an item
(`configs/masteritemloadoutlist/itemloadout_spiderman_classic_lightdamaged.config`).

## How skills and perks take effect (2026-11-29)

`[RE]`, not run. Two kinds of perk items:
- **Skills** (most skill-tree entries) are a `PerkItemConfig` with only `Name` (and `MaxCount`): no behaviour of their own. Game code asks **`exe+cc51c0(exe+70957c0, crc32(Name))`**
  ("is this skill unlocked": a lookup in the item manager's name map at `+0xfd8`, then `exe+cc4f10`) at the exact place the skill matters; 95 call sites. Names the code checks:
  `AirTricks`, `BioScanner` (`TrackingSenseScan`), `BunkerBuster`, `ChainFinisher`, `ChargeJump` (`HeroTransitionManager` slots 52/60), `CollateralDamage` (`MeleeInteractableShot`),
  `ComboBooster`, `DeathBlossom` (`HeroTransitionManager` 40), `HazardZone` (`DamageModifierWebAttached`), `HealingFactor`, `LastStand`, `LifeSupport`, `LongStrike`, `PerfectDodge`,
  `PerfectHit`, `QuickGlide`, `QuickRecovery`, `Quip` (`HeroTransitionManager` 41), `SpinCycle` (`HeroStateWebYankAndThrow`), `StealthStrike`, `ThreatSensor`, `Unstoppable` (`HeroHealth`),
  `WeaponYankHeavy`, `WebCascade`, `WebGrab`, `WebbedStriker`, plus about ten hashes not matched to names; `SurpriseAttack` and `DodgeWindow` are tested through their own maps.
  So a skill only does something where its check sits: an arena that removes stealth, chases or a scanner makes `StealthStrike`, `BioScanner`, `ThreatSensor` dead weight.
- **Suit powers, mods and gadget upgrades** carry a perk component whose class is the behaviour (data `PerkBasePrius.PerkName` plus fields): `HealthOnKillPerk`, `HealthOnFinisherPerk`
  (Second Wind), `HealthOnAccurateDodgePerk`, `HealthNearPartnerPerk`, `IncomingDamageModPerk` / `OutgoingDamageModPerk` / `ReducedBulletDamagePerk`, `VelocityDamagePerk`,
  `VengeancePerk`, `VibraniumPerk`, `MaxAmmoPerk` / `MaxGadgetAmmoPerk` / `GadgetResupplyPerk` / `FillCurrentWeaponPerk` / `ConsumeAmmoModPerk`, `ReduceStatusDurationPerk`
  (and the electric / visual variants), `AdrenalinePerk`, `SpiderAssaultRatePerk`, `AssaultMeterSegmentsPerk`, `AssaultModeDrainPerk`, `StimPackAddsAssaultPerk`, `RechargeOnDamagePerk`,
  `LootDropRatePerk`, the suit powers (`StormBoltPerk`, `LowGravityPerk`, `SpiderBroPerk`, `InvisibleSuitPowerPerk`, `MeleeEquipablePerk` (Iron Arms), `BlurProjectorPerk`,
  `SpawnHoloDecoyPerk`, `DeathBlossomPerk`, `ElectricBlastPerk`, `PowerHousePerk`, `NoirSuitPerk`, `FinalSuitPerk`, `ChargedMeshPerk`, `QuipPerk`), `AdvancedScannerPerk`,
  `SimpleConfigModPerk` / `SimpleConfigModWeaponPerk` (config overrides). `tools/assets/perks/*.config.json` holds the shipped perk configs (119) with their components.

## Giving XP, skill points and currency (2026-11-29)

`[RE]`, not run. `ProgressionAwardAction` (`exe+cb9460`; input `Give`; values `Currency`, `XP`, `Skill`; data `Notify`, `Add`) calls the progression object at `exe+70957c0` (the same
item manager the skill check uses):
- add (`Add` = 1): **XP `exe+cbdc90(&prog, 0, int xp, u8 notify)`**, **skill points `exe+cbdb50(&prog, int points)`**, currency `exe+cbd8d0(&prog, int amount, u8 notify)`;
  with `Notify` and points > 0 it also shows the HUD notice `exe+77e760(q[exe+75e670(0)+0x1a0])`;
- set (`Add` = 0): currency `exe+cc8ba0(&prog, int)`, XP `exe+cc8c70(&prog, int)`, skill points `exe+cc8c30(&prog, int)`.
Other reward paths: `CrimeBonusRewardAction{Crime, BonusId}` (`exe+c402c0`) and `DistrictRewardUIAction` (`exe+c03fc0`; `StartTracking`, `AddBonusReward`, `ShowEndScreen`) for the
district crime meter, `ObjectiveRewardItem {ItemConfig}` entries on mission objectives in the level data, `UIMissionCompleteAction{LocTag, XpValue}` for the banner, and
`WeaponLevelUpEvent {ItemHandle, PrevLevel, NewLevel, CurrentXP}` from `GameWeaponItem` (gadget levels).
