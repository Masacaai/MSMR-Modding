# Save file format, section by section

Static pass over `Spider-Man.exe` 4.0630.0.0 (2026-11-29) plus the maintainer's own save, opened read-only. **Nothing was written to any save and nothing was run in game.**
Tags: `[RE]` read in the code, `[V]` checked against the save file. The container is described in [systems-map](systems-map.md) "The save file"; this page covers what
is inside each section. `tools/assets/savedump.py <save> [section] [out.json]` decodes everything listed as decoded below.

## Sections and their loaders

A save system's vtable has **slot 7 = save** and **slot 8 = load** (shared base class; slots 5, 9-11 are the base's stubs) `[RE]`.
`GameLoadSystem` slot 53 (`exe+bda460`) drives the load. The writer and reader primitives are `exe+1bd3df0` (write u32), `exe+1bd4010` (write u8),
`exe+1bdb050` (read u32), `exe+1bdaf00` (read u16), `exe+1bdb310` / `exe+1bdace0` (read u8), `exe+1bdb1b0` (read u64), `exe+1bda580` (read n bytes), all little-endian.

| Section | Format | Decoded |
|---|---|---|
| `Checkpoint`, `CollectiblePrefabSystem`, `DevstatsSegmentSystem`, `Intel Towers`, `VignetteSystem`, `RandomCrimeSystem`, `ItemSpawner`, `LandmarkSystem`, `CombatChallengeSystem`, `TrophySystem`, `BenchmarkSystem`, `DevCommentarySystem`, `Help System` | serialized JSON (ALERT's `SerializedSection`) | yes |
| **`HeroSystem`** | inventories, the characters' actors, a respawn flag (below) | yes |
| `GlobalSaveTable` | u32 version 1, u32 n, n × `{u32 key hash, float}` | yes (keys are nodegraph names, not in the exe) |
| `ChallengeSystem` (`exe+5f1be0`) | u16 version 1, u16 0, u32 n, n × `{u32 challenge hash, u32 best score, u8 medal tier}` (the Taskmaster challenges: 31 in this save, tiers 1-3) | yes |
| `NewspaperSystem` (`exe+cb57b0`), `JJJVOSystem*` (`exe+6619d0`) | u16 version, u16, u32 n (at most 256), u32 hash[n], u8 state[n]; JJJVO version >= 2 continues with a second list (up to 32 bytes) | yes (first list) |
| `UnlockSystem` | save `exe+e37c40`: u8 version 4, u32, u8. The load (`exe+e37c80`) only reads version 1, so this section is ignored on load | yes |
| `ActorSaveSystem` (`exe+2054530`) | u32 count, then six packed arrays read by `exe+1bdb1f0` / `exe+1bdb320` (sizes from the system's `+0x18`/`+0x1c`), a u8 and one more array | no |
| `MissionSystem` (load `exe+bfc5d0`, slot 55 of `MissionSystemProjectSpecific`) | `"XFSM"` (`MSFX`; `92SM` / `03SM` are older accepted magics), u32 version (35; >= 0x1f required for the extra fields); then the base `MissionSystem` part (`exe+1fa9a20`): u8 8, u32 n (251 here), n x `{u32 CRC-32 of the mission name, u32 MissionStates {0 kInactive, 1 kAvailable, 2 kActive, 3 kCompleteCleaning, 4 kCompleteFinished, 5 kFailed}, u32 bits, u8 completed count, u8}`, sorted by name; about 8 KB more follows (objective data, not decoded). The list includes the test missions (`TEST_START_MENU`, `TEST_CITY_LOADER`, `TEST_CTNS_TM_PROTOTYPES`, `CRIME_CHINATOWN_TEST`...) | first part |
| `Progression`, `EmergentVOSystem` (`exe+1e540f0`), `TwitterSystem` (`exe+7fcfa0`), `UISettingsMenuSystem` (`exe+72e3d0`) | custom | no |

## `HeroSystem`

Load `exe+841290` (from `exe+840fb0`), save `exe+83dce0` (vtable slot 7) `[RE]`, checked against the save `[V]`:

1. Five chunks `{u32 CRC-32 of the inventory class name, u32 size, data}`: `GameGeneralInventory` (278 items here), `SunsetMissionInventory` (empty),
   `GameEquipInventory` (80), `SunsetVanityInventory` (3), `SunsetVanityEquippedInventory` (empty).
2. Each chunk's data is an **inventory**: `"INVT"`, u32 count, then per item `{u32 DDL type hash, u32 size, DDL blob}` (`ItemInventory` load `exe+1f56af0`, save
   `exe+1f56970`). Item types seen: `TechItemPrius` (110), `PerkItemPrius` (103), `LoadoutRewardItemPrius` (48), `SunsetItemPrius` (16), `WeaponItemPrius`,
   `VanityItemPrius`. Every item carries `ItemGuid`, `ItemConfigHash` (the asset id of the item's `.config`; ids checked against the toc), `ItemCount`, `ItemId`.
   After the items, the general inventory holds a short `{u64 asset id, u32 value}` list, then zero padding up to the chunk size.
3. u32 version (3), then the **`HeroCharacterManager`** block (`exe+9179e0`): u32 version (2), u32 n, n × `{u32 character hash, u64 actor asset id}`, then a bool
   (version >= 2). The characters include `Spider-Man`, `PeterParker`, `MaryJane`, `MilesMorales`, `YuriWatanabe`, `Drone` (CRC-32 of the name); **the
   `Spider-Man` entry is the actor of the equipped suit**. Nine of the fifteen hashes are not names found in the exe.
4. A `"CHCH"` chunk (`exe+838ce0`): u32 version 1, u32 size, u8: when set, the load sends `HeroReplenishOnRespawnEvent` (`0xf60c86ef`).

## The binary DDL encoding (inventory items and other reflected objects)

`tools/assets/ddlblob.py` decodes it. Read from `exe+1bf77d0` (object), `exe+1bf74e0` (fields), `exe+1bf79f0` (one value); writer `exe+1bf8fa0` / `exe+1bf8420` `[RE]`:

- An object is a **presence bitmask** (one bit per field in the type's field order, `ceil(fieldCount / 8)` bytes, read 64 bits at a time) followed by the present
  fields in order. Fields left at their default are not written.
- Scalars are **big-endian**: 1, 2, 4 or 8 bytes by kind (u64, double and asset ids as 8 bytes). Enums are the value's index in `ceil(bsr((count + 1) | 1) / 8)`
  bytes; flag sets `ceil(flagCount / 8)` bytes; strings a u16 length then the bytes.
- Embedded structs are a nested object; a pointer field writes a little-endian u32 type hash first. Arrays: fixed ones write the declared count of values, dynamic
  ones a count of 1 byte (2 bytes, 15 bits, when bit 7 of the first is set).
- A field can name a **codec** in the type descriptor's `+0xa8` table (looked up by `exe+1c7f0d0` in the registry at `exe+7b00550`); the codec then reads and writes
  the value itself. `ItemCount` uses codec `0xf7544201`, which stores the raw little-endian u32, so a count of 1 is `01 00 00 00` while the neighbouring fields are big-endian.

The type registry by hash is at `exe+7aa0e20` (`exe+1beec30(registry, hash)`).
