# Flash overhaul recon: no-web lock and after-images (2026-11-19)

Game build **4.0630.0.0 only**; addresses are `exe+RVA`. Tags: **[V]** verified in game, **[RE]** read from the exe or the archive (static; nothing here
was run in game unless marked **[V]**), **[I]** inference, **[?]** unknown. Tools: `tools/sigtools/fx.py` (disassembly, DDL, enums), `tools/assets/extract.py`,
`tools/sigtools/actor2json.py`. Extracted assets were read from scratch folders and are **not** in the repository.

The Flash overhaul wants five things; three are solved by existing mods (lightning FX, super speed, bullet time). This file covers the two
that do not exist: **disabled webs** and **after-images** (hypersense).

| Item | Verdict |
|---|---|
| Disabled webs | **Cheap.** The game's own lock component does it. Recipe below, one new build and one in-game test to confirm. |
| After-images | **Possible, not cheap.** The engine has a Spider-Man "hologram" actor and every piece of a fading ghost (material override, alpha fade, suit cloning), but no pose copy and no trail of past frames. Staged plan below; the first probe needs no new code. |

## 1. Disabled webs

### 1.1 What to lock

`HeroAbilityLock` (full table, layers, methods: [docs/internals/hero-abilities-gadgets-and-combat-events.md](hero-abilities-gadgets-and-combat-events.md) section 1). For "no webs" lock these on **layer 0**
(boolean; layer 2 is the game's reference count, do not touch it):

| ability | index | blocks |
|---|---|---|
| kWebSwing | 24 | swinging |
| kWebZip | 21 | zip to point; the vent, object and perch zips too **[I]** (the traversal code at `exe+8e7540` asks it) |
| kWebSnap | 22 | web snap |
| kZipJump | 25 | zip-jump |
| kPointLaunch | 28 | point launch |
| kZipToSurface | 35 | zip to a wall or ceiling |
| kShoot | 15 | the web shooter and every gadget shot (it gates the weapon manager); also cancels a current aim |
| kGadgetWheel | 38 | the gadget wheel; lock it too if gadgets (web bomb, impact web...) should go |

Call: `lock->vtable[+0x50](lock, ability, 0, 0.0f)`; undo `vtable[+0x58](lock, ability, 0)`. A timed lock (`seconds > 0`) re-armed every second needs no cleanup
after a respawn or crash. Finding the component: `exe+16799a0(hero+0x80, exe+6daad90)` (or `exe+167ab40(hero+0x58, ...)`). One call that does it the way missions do:
`exe+9189e0 SetAllowedHeroMoves(hero, allowedMask[4])` (everything in the 27-entry toggleable list that is not in the mask gets locked on layer 0). **[RE]**

### 1.2 Web moves in combat are a separate lock

Abilities do not cover web strike, yanks, throws, web bomb and so on. Those go through `HeroCombatActionLocker` (type object `exe+6dcc950`), driven by the mission
node `RestrictHeroCombatAction` (execute `exe+9b1780`; data `RestrictionType {kPreventActions, kSetActions}`, `CombatActions` flags, `SpecificAttacks`). **[RE]**

The `CombatActions` flag set is at `exe+5e0f418` (it is the field type of `RestrictHeroCombatActionPrius.CombatActions`, type hash `0x02fed076`, also used by
`HeroCombatActionEvent.ActionFlag`). Web-related bits:

| flag | value | | flag | value |
|---|---|---|---|---|
| kTraversalStrike | 0x1 | | kElectricWeb | 0x200 |
| kWebStrike | 0x2 | | kWebBomb | 0x1000 |
| kWebPounce | 0x4 | | kWebLine | 0x2000 |
| kWebYankBot | 0x8 | | kWebThrowWeapon | 0x200000 |
| kWebYankBotAttachment | 0x10 | | kWebBlast | 0x400000 |
| kWebYankEnviro | 0x20 | | kSpiderDrone | 0x2000000 |
| kWebThrowObject | 0x40 | | kImpactWeb | 0x80 |

Mask for "all web combat" (everything in the table except kSpiderDrone) = `0x1|0x2|0x4|0x8|0x10|0x20|0x40|0x80|0x200|0x1000|0x2000|0x200000|0x400000 = 0x6032FF`.
Re-derive it from `fx.py flags kWebStrike` before using it, in case the set was misread. In the node's execute, `Enable` with `kPreventActions` calls locker vtable `+0x60(mask)`; `kSetActions` first
calls `+0x68(mask)` and then `+0x60(~mask)`. The exact semantic of `+0x60`/`+0x68` was read, not run **[RE]**. The per-move calls are `exe+8bce80`/`exe+8bcfc0`
(records of 0x14 bytes, 7 slots at `locker+0xf8`, count `locker+0x190`), used for `SpecificAttacks`; the flag path is enough here.

Simplest route if the locker's vfuncs prove awkward: since `kMelee` stays allowed, leaving web strike on is a design choice. A Flash with no webs probably wants
**web strike and yanks off too** (they are web-based) but melee, dodge and takedowns on.

### 1.3 Evidence and open questions

- **[V] 2026-11-07**: writing layer-0 counter bytes at `comp+0x1c8+ability` blocked the matching actions in game (the bisect in `EndlessArena/docs/REWARD_DESIGN.md`).
  Its index labels were off by the table above, but it shows the write path works from a mod. The component lives on the hero entity; a respawn that recreates the
  hero gives a clean component, so **re-apply after `HeroSpawnedEvent`** (`0x183d74d2`).
- **Precedent**: the game already removes webs in missions (Harry's research station, the user recalls). It does it with `ToggleHeroMovesAction` (execute `exe+9b8020`)
  or `SetAllowedHeroMoves`. Which mission data does it is **[?]**; not needed for the mod.
- **[?] Falling.** With swing and zip locked there is no web-catch. Whether the game still has a landing roll, fall damage or an auto-recovery, and how a long fall
  from a roof feels, needs a play test. `kAirTrick` (36), `kLongJump` (6), `kWallRun` (18), `kWallRunLeap` (19), `kWallCrawl` (23) stay unlocked and are the
  Flash's traversal (`kFallDive` is an input action, not an ability).
- **[?] Prompts.** The on-screen "zip" prompts (prompt-type enum `f541cd98` has `kWebZip`, `kWebStrike`...) may still appear on targets; whether the lock suppresses them
  is unknown. If they stay, they are cosmetic, since the lock refuses the action.
- **[?] Mission and scripted web use** (zip QTEs, forced swings) is not blocked by the ability lock if a script pushes the hero into a state directly. Free roam and the arena do not do this.
- **[?]** Layer 0 is the mission layer: if a mission's own `ToggleHeroMovesAction` runs it will overwrite our bytes. Use a timed lock refreshed each second, or layer 1.

### 1.4 First test (needs one build)

A dev command `lock <ability|all-web> [on|off]` in the command file that applies 1.1 on layer 0, then in free roam: try swing, zip to point, zip to a rooftop edge, web
shooter, web strike, yank, and a fall from a tall building; note what the prompts do. Nothing in the repository does this yet.

## 2. After-images (hypersense)

Goal: a train of increasingly faded copies of Spider-Man trailing him while he runs. Two ways to read it: **copies at past *positions* in an approximate pose**, or
**copies of past *frames* (exact poses)**. The first is within reach. The second needs access to the skinning data.

### 2.1 What the engine already has

**The Holo Decoy is a Spider-Man ghost actor [RE].** The suit power spawns `equipment/projectile/proj_HoloDecoy/proj_HoloDecoy.actor` (the thrown shot, a
`SpawnedShotConfig` with `ShotSpiderHoloDecoyPrius.HoloDecoyAsset`), which becomes `equipment/projectile/proj_HoloDecoy_Deployed/proj_HoloDecoy_Deployed.actor`
(lifetime 20 s, max 30). The deployed actor's components (read with `actor2json.py`):

| component | data | why it matters |
|---|---|---|
| **`HeroLoadoutCloner`** | `HeroCharacter: "Spider-Man"` | **the actor wears the player's current suit** (code at `exe+d31ad0` onward copies `SkinManager` parts, `exe+20c18f0`/`exe+20c9f20`) |
| **`StaticCompositeMaterial`** | `NewMaterial: material/visualeffect/characters/hero/hero_spideysense_attacker_grounddecal/hero_perk_holodecoy_post.material`, **`MaterialAlpha: 1`**, `IsPreMaterial: false` | the hologram look is a composite material with an **alpha** value: a ready fade lever |
| `AnimControllerComponent` | animset `characters/hero/hero_spiderman/spiderman_holodecoy.animset` | the pose: the decoy plays one named clip, `HoloDecoy_Pose` (hashed in `exe+d31820`, played through `exe+15bae90`; clip `holo_decoy_idle_spiderman.animclip`), i.e. **a fixed idle pose, not a copy of the hero's pose** |
| `HeadManager`, `TargetData` (`kHero`, `Bit9` = **kDecoy**, `kBlueTeam`), `GroupDialogCoordinatorStaged` (`SPID_GEN_HOLO_DECOY_*` lines), `ConduitComponent`, `PhysicsComponent` | | **side effects to strip for a cosmetic ghost**: it is a decoy target (enemies attack it), it talks, it blocks, and `SpiderHoloDecoy` (`DamageRadius 5`, knockdown, electric damage) explodes |

Other decoy data: model `jr_spiderman_holodecoypose.model`, material `hero_Prog_SuitPower_Holodecoy_ReverseDepth.material`, post material graph
`hero_perk_holodecoy_post.materialgraph`, material variables `holospiderFadeIn` / `holospideyFadeIn`. The visual effects `prog_suitpower_holodecoy_intro` and `..._flare` are the spawn FX.

**The last-known-position silhouette [RE].** `HeroLastKnownPositionManager` (vtable `exe+38b2b58`; creator `exe+93f520`) spawns an actor named
"HeroLastKnownPositionManager Silhouette Actor", adds an `AnimControllerComponent`, and applies a material override with `exe+1772530`. The material path in the exe
(`exe+38b2ae0`, hashed from the pointer at `exe+5d9f750`) is `material/characters/hero/hero_spideysense_ar_attacker_highlight/hero_spideysense_ar_weapon_highlight.material`.
`MemorySyncConfig` holds the data twins (`+0x28 SilhouetteActor`, `+0x40 SilhouetteMaterial`). This is a second, simpler "ghost Spider-Man" with its own material;
its actor path was not resolved.

**Material override on any model [RE].** `exe+1772530(ModelInst*, slotId, material*, flag)` writes an entry into the model instance's override list
(`ModelInst+0xa0`, 16-byte entries, count `u8 +0x9f`; 70 callers). The script node `OverrideAllMaterialsAction` (execute `exe+bea4d0`; pins `Override`/`Reset`, value
`TargetActors`, data `MaterialOverride@0x10`; uses `SkinManager` and `HeadManager`, so it reaches every part including the head) is the actor-level form.

**Fading [RE].** `FadeModelAlphaAction` (execute `exe+20511a0`; value pins `Target`, `Alpha`, `Time`; data `Dissolve`; uses `AlphaSync`), component `ActorFade`
(`FadeInTime`, `FadeOutTime`, `DestroyWhenFadedOut`, `kAlpha`/`kDissolve`), `FadeMaterial`, `FadeOverTime{SlotIndex, LifeTime, FadeTime}`, and per-material constants
(`AnimateShaderConstantAction`, `RenderOverrideConstantComponent{ConstantName, StartValue, EndValue, TransitionTime}`).

**A built-in "spawn an actor every N metres or seconds" status effect [RE].** `StatusEffectActorTrail` (component type object `exe+7c5bc00`; DDL
`StatusEffectActorTrailPrius`, size 0x98): `DecayTime`, `Shader` (file) with `ShaderTValRampUpTime/RampDownTime/RampDownEndTime`, **`Actor` (file)**, `TimeDelayInitialSpawn`,
`DistanceForInitialSpawn`, `TimeBetweenSpawns`, `DistanceBetweenSpawns`, `DropOnGround`. Its spawn handler `exe+20e87d0` spawns the `Actor` at the owner with
`SpawnRaw`-style calls (`exe+190cfa0`, `exe+159db20`, `exe+159e590`), and `SetupSpawnChecks` (`exe+20e8660`) shape-casts to the ground (profile 6 `kGround`) for
`DropOnGround`. Nothing in the exe tells which enemy uses it (the data does). It is a ready **trail scheduler with a shader fade ramp**. Whether it can be put on the
hero is **[?]**: components are added with `AddComponent exe+159cb80(entity, &typeObject, &prius)` (the silhouette code does this for `AnimControllerComponent`), and the
`Prius` layout is in `recon/ddl_types_4.0630.txt`, so building one by hand is possible in principle **[I]**.

**Related speed FX [RE]**: `HeroSpeedFXConfig` (`StageOneSpeed`, `StageTwoSpeed`, `MotionBlurBonusMaxSwing/NonSwing`, `MotionBlurRampSpeedMin/Max`,
`MotionBlurExposureScaleMax`), events `HeroSpeedFXContrailsOn/OffEvent{RightHand}` (senders `exe+863c70` / `exe+85e290`), `HeroScreenSpeedFXOn/OffEvent` (`exe+8639d0`),
`HeroAudioSpeedFXOn/OffEvent` (`exe+862430`, `exe+863ff0`). These are the streak/blur layer the game already drives from hero speed; raising the motion-blur numbers is a
free partial substitute for a ghost train.

**Skinning data (for exact pose copies) [RE].** A `ModelInst` holds: `+0x88` its model resource, **`+0xd8` an array of 64-byte joint matrices** (count
`u16 [[[ModelInst+0x88]+0x200]+2]`; allocated and bind-pose-initialised by `exe+1773210` ("ModelInst Joint Mats"; callers `exe+1778c80`, `exe+17791a0`, `exe+177c590`;
freed by `exe+1775200`), `+0xa0` the material override list, `+0xc0` AnimVert, `+0xd0` cloth. Rendering submits through `ModelSubmitJob::SubmitModelInst`
(`exe+17991a0`, 15 KB) and a `SkinningBuffer` that keeps **current and previous** frame skinning indices (`m_SkinningIndex`, `m_SkinningIndexPrev`) for motion vectors;
`ComputePrevFrameAnimJointQstFromHavokCloth` shows previous-frame joints exist for cloth. The renderer is D3D11 (`D3D11CreateDevice`, GFSDK SSAO D3D11) with an
embedded D3D12 backend (D3D12MA strings); which one is live was not checked. The hero is several `ModelInst`s (`SkinManager` parts: body, head, hands...), how many is **[?]**.

### 2.2 Designs, cheapest first

| | Design | Pose | Fade | Cost / risk |
|---|---|---|---|---|
| **S0** | Spawn the deployed-decoy actor (or the silhouette actor) at the hero, override its material, fade it, despawn. Proves the ghost look and its suit cloning. | fixed idle pose | `StaticCompositeMaterial.MaterialAlpha` or `FadeModelAlphaAction` | **No new code**: `spawn <path>` already exists in the command file. |
| **S1** | A ring buffer of the hero's position and heading, sampled every `k` ms; a pool of ghost actors placed at the oldest samples with alpha falling by age. | approximate: fixed pose, or a clip chosen by hero state | per-ghost alpha | Medium: the ghost must be cosmetic (strip `TargetData` decoy bit, dialog, damage), and the pool avoids spawn cost (20-38 ms per spawn, [docs/internals/](README.md)). Model capacity: ghosts share the hero's assets, so they should not hit the enemy-model limit, **[?]**. |
| **S1b** | Same, scheduled by a hand-built `StatusEffectActorTrail` on the hero. | same | the status effect's shader ramp | Unknown whether a hero can host it; saves writing the scheduler. |
| **S2** | **Exact pose**: ghosts whose joint-matrix arrays (`ModelInst+0xd8`) are overwritten each frame from a delayed copy of the hero's. Needs ghosts with the same skeleton and **no animation controller of their own**, so nothing overwrites our writes. | exact | per-ghost alpha | High: the ghost's skeleton must match (suit parts), and the write must land after the game's skinning update and before submit; where that is is **[?]**. |
| **S3** | Re-submit the hero's `ModelInst` through `SubmitModelInst` with stored skinning and a ghost material, or hook D3D draw calls. | exact | blend state | Very high; deep renderer work. Last resort. |
| **S4** | Not ghosts: raise `HeroSpeedFXConfig` motion blur and contrails while the speed mod runs. | n/a | n/a | Trivial; a streak, not a figure. Good complement to S1 or S2. |

Recommendation: S0, then S1 with the pose chosen from the hero's state, judged against how it looks at Flash speeds; at sprint speed the eye barely reads pose, so S1 may
be all that is needed. S2 only if S1 looks wrong.

### 2.3 Unknowns, in the order they block work

1. **Can the decoy actor be spawned bare and be made cosmetic?** Its `SpiderHoloDecoy`, `TargetData` and dialog components are in the actor data. Run `spawn` on it and `comps`, then see what enemies do.
2. **Does the hologram material/alpha work on a decoy that was not thrown?** The throw path sets up a few things (`HoloDecoy_Pose` is played from `exe+d31820`, state at `+0x93/+0x94`).
3. **Which pose can a ghost play?** The animset is `spiderman_holodecoy.animset`; whether `AnimControllerComponent` can be pointed at the hero's locomotion animset at runtime, or a modified actor is needed (an Overstrike `.stage` asset replacement), is unknown.
4. **Does a ghost-only actor with the hero's skeleton exist** without an animation controller (for S2)? The decoy's model is `jr_spiderman_holodecoypose.model`, a posed variant: **[?]** whether its skeleton matches the suit parts.
5. **The write point for S2**: the function that fills `ModelInst+0xd8` each frame (the writers of that field were not enumerated; start from the callers of `exe+1773210` and `exe+17991a0`).

### 2.4 First probes

- **P1 (no code, one command each; in game).** With EndlessArena's DLL installed, in free roam:
  `spawn equipment/projectile/proj_HoloDecoy_Deployed/proj_HoloDecoy_Deployed.actor 4`, then `comps <index>`. Watch: does it appear, wearing the current suit, translucent?
  Do enemies target it? Does it speak? When does it disappear? (The `spawn` command waits for dependencies first.)
- **P2 (code).** Dev command to set the decoy's material alpha or call `FadeModelAlphaAction`'s logic (`exe+20511a0`) on a spawned entity, and one that despawns it.
- **P3 (code).** A ring buffer of hero position/heading and a pool of N spawned ghosts placed on it: the S1 prototype.

### 2.5 Not done

- The silhouette actor's asset path (`MemorySyncConfig` data), the `StatusEffectActorTrail` users' data, and the animset's clip list.
- A scan for every asset referencing the decoy is partial (`grepall` over `asset_archive`, about 10 of 208 archives). The assets already read: `A89C14AA30828C24` (decoy visual
  data), `BC5737193A998762` (shot config), `A673E003A44576EF` (pose model/animclip), `9E1DD8EE72B8BA97` (reverse-depth material), `ADB8DE9086364A24` (decoy visual effects).
- Whether the existing Overstrike suit mods or the "Iron Arms" Holo-Decoy replacement (see the LEDGER) change the decoy on this install: the player's install can differ from stock.

## 3. What the MSM2 mod "Edge of Time Hypersense" teaches (2026-11-19)

A third-party Overstrike `.script` for Spider-Man 2 (v1.4.0 package, DLL banner "AfterimageHypersense 2.2.0", depends on ModSettings). **Read statically only** (`pefile`, strings);
it was not run, and it is MSM2-only, so it cannot be tested here. It does what we want, so its strings are a map of what the engine offers. Everything below is **[RE]** of that
DLL's text and says nothing certain about MSMR.

**MSMR 4.0630 has no `AfterimageComponent`.** The MSM2 mod does not draw ghosts itself: it adds the game's own **`AfterimageComponent`** to the hero (via `AddComponent`, then
`Actor::Enable` to run `OnActivate`) and configures it with five values: `MaterialPath`, `MaterialMappingName`, `ExpireDuration`, `Interval`, `NumAfterimages` (an
`AfterimageObjectList` holds the echoes). Searching the MSMR exe and the DDL dump finds no such class or field, so **S1/S2 in section 2.2 must be built by us**; there is no
engine trail to switch on. (The `StatusEffectActorTrail` of section 2.1 is still the nearest native scheduler.)

What its development history says about doing it ourselves:

- **The engine design is "one clone of each hero skin piece per echo".** Its probe log talks about "hero piece N: handle, `ModelInst`, model, joints, morphInfo", "echo clones", a **ring** of echoes, and a
  later "part-double" path (`CreateModelInst`, `DriveEcho`, `PopulateLook`, `ApplyLookState`, `CompositeAddMat`, `IncludeInDatabase`, `DestroyInst`, `GetPartModel`): create a visible `ModelInst`
  per skin part, drive its joint data from the hero, add a material, destroy it on expiry. This is our S2, confirmed as the approach the developers' own component takes. In MSMR the same
  pieces exist by name: `ModelInst`, `SkinManager`, `exe+1773210` (joint mats), `exe+1772530` (material override), `exe+1775200` (free).
- **The pitfall that cost it the most time: clones sharing the hero's vertex-animation ("morph") block.** The echo copy step overwrote a clone's block with a copy that still pointed at the hero;
  destroying the clones then corrupted memory ("this is the moment the old build corrupted memory"). Its fix: patch one branch (`74 23`/`EB 23`, found by signature, must match exactly once)
  so clones keep their own block, plus a crash guard and a "hero in flux (transition/streaming): suspend the trail" rule. In MSMR the equivalent is `ModelInst+0xc0` (AnimVert), `+0xd0` (cloth),
  and the 64-byte joint array at `+0xd8`: **a clone must own all three and never alias the hero's.**
- **Suit changes break it**: it hooks `SkinManager::ApplySwitchGroup` to suspend the trail while suit parts swap (MSMR: `SkinManager Activate` / `ApplySwitchGroup` strings at `exe+4f83290`..`+4f83318`),
  and re-applies when the hero object changes (character swap, respawn).
- **Frame hook**: it drives echoes from `SceneManager::PostUpdate` ("main-thread pump"), i.e. after the scene update, not from the gameplay tick. For our S2 that argues for hooking after skinning rather than at
  the start of the gameplay tick (`exe+1f745f0`); MSMR's counterpart is not located.
- **Material choices that read as a ghost** (MSM2 paths, listed as presets): the camo "invisible" lit/post materials (`mj_invisible_01`, `camo_wraith_invisible_post/lit`), hologram materials, the
  Negative-energy trail material, `blackcat_trail_distortion_infinite`, `hero_suitpower_fearitself_trail`, chromatic-aberration Wraith material. MSMR has its own: the Holo Decoy
  material, the spidey-sense highlight, and a Black Cat distortion trail (`ADB8DE9086364A24` lists `hero_melee_punch_distortion_trail`); the MSM2 paths themselves were not looked up in the MSMR archive.
- **"Hypersense" is three layers in that mod**: the afterimage trail; a **time-scale split** (`HeroTimeScaleManager`, "world X, hero Y", applied through `Actor::SetTimeScale`, the same lever
  other slow-motion mods use); and a **pushed animset** (`HeroAnimsetPusherSystem.AddAnimset/RemoveAnimset`, e.g. a boss-style moveset while active). The animset pusher answers open question 3 of
  section 2.3 for MSM2 (a ghost's or the hero's moveset can be swapped at runtime); `HeroAnimsetPusherSystem` was not found by name in the MSMR exe, so the MSMR route is **[?]**.
- **Trigger and plumbing**: double-tap Circle (via `HeroButtonCache`, with a quiet-start rule so finishers and dodges do not trip it) or F8; settings through ModSettings; a log and an ini written to
  `Downloads`; text paste from the clipboard for material/animset paths (the `OpenClipboard`/`GetClipboardData` imports are that feature, nothing else in the strings suggests more).
  It also installs a first-chance exception handler that skips faulting "poison" calls inside the game; do not copy that, it hides corruption.

Net effect on the plan: the approach (clone each skin part's `ModelInst`, own all buffers, drive from a ring buffer, fade by material, suspend on suit change and character change) is
validated by a shipped mod, and the main hazard (aliased animation/morph buffers) is known up front. It does not remove the need to find MSMR's write point and clone-creation call.

## 4. Built from this recon (2026-11-19)

Two mods came out of it: **`DisableWebs/`** (section 1; README there) and an **after-images prototype** (a first version of S1, kept local). Neither has been played yet. Facts they rely on, read later the same day **[RE]**:

- **Combat lock is a bitmask.** `HeroCombatActionLocker` vtable `+0x60` (`exe+1e89a50`) is `[this+0xe8] |= mask`, `+0x68` (`exe+1e89a60`) is `[this+0xe8] &= ~mask`
  (the class derives from `GeneralStateLockComponent`; its query at `+0x70` ORs the persistent mask with the timed ones). No other state to keep.
- **Model alpha is a byte.** `FadeModelAlphaAction` (`exe+20511a0`) writes `alpha*255` to **`byte [ModelInst+0xbe]`** (dissolve variant: `+0xbd`), then calls `exe+191bf60(ModelInst, -1)`
  (mark dirty). The entity's first field `[entity+0]` is its `ModelInst` (also the transform). `[ModelInst+0x5f] != 0` means invalid.
- **Material override from code.** The silhouette code (`exe+93f520`) hashes the path with `exe+1bb2680(out, path)`, looks the u64 up with `exe+1bcf4e0(exe+6058208, key)` (entry = u32 index) and gets
  `material = [exe+6058240] + index * [exe+6058248]`, then `exe+1772530(ModelInst, 0, material, 0)`. The material must be loaded (the spidey-sense highlight material is in the boot config).
- **Memory-pose actors**: `objects/test/JNB/Memory_Poses/jnb_spiderman_memory_pose_Stand.actor` (1.1 KB) and `..._perch.actor` (0.7 KB) are bare posed Spider-Man models (no animation controller,
  no decoy/dialog/damage components), referenced by `MemorySyncConfig` (`SilhouetteActor`). They are the ghost actor in the prototype instead of the Holo Decoy.
- Whether a model whose transform is rewritten re-renders where it was moved is not known (`exe+191bf90`/`exe+191c010` look like the transform setters), so the prototype spawns and despawns instead of moving.
- Checked later: the renderer's submit function (`exe+17991a0`) reads `byte [ModelInst+0xbe]` (`exe+1799657`) and skips the model when it is 0, so the alpha byte the prototype writes is consumed where it should be. Whether it blends or dithers is seen only in game.

### 4.1 After the first play test (2026-11-20)

- The user played "always" mode: the ghosts looked good but were a static A-pose, and with the hero standing still ghosts kept spawning at his position (the log shows 803 spawns / 795 despawns, 23 ms per spawn, material and alpha reported applied). Fixed by gating spawns on distance moved (`spacing`).
- **Why the pose is an A-pose, offline [RE]:** `jnb_spiderman_memory_pose_Stand.model` has **0 joints**: it is a baked static mesh, so there is nothing to pose. The hero's `hero_spiderman_body.model` has **212 joints**. An exact-pose ghost therefore needs a skinned ghost on the hero's skeleton (S2), not another pose model. The decoy actor (`HeroLoadoutCloner`) is the only ready-made skinned Spider-Man copy found, but it plays its own animation (see 2.1).
- Stop-gaps added: a forward **lean** (rewrites the model transform rows after the spawn), an **effect** material layered as a post-composite override (`enm_electrified_status_post_red`, hologram or shield presets, F10 cycles; which are loaded is logged), and opacity **flicker**. The override-type flag value 2 for post-composite is inferred from `MaterialOverrideMap.Type` and the decoy's `StaticCompositeMaterial.IsPreMaterial=false`; unconfirmed.
- The first ghost spawn now logs joint counts and joint-matrix pointers for both the ghost and the hero model, to settle the S2 questions.

### 4.2 Second play test (2026-11-20): the log answered the pose question

- **The ghost and the hero share one skeleton [verified in the log]:** the first ghost logs `model=...e4c0 joints=237 joint mats=...` for both the ghost and the hero (`[mi+0x88]` is the same pointer, 237 joints, each with its own joint-matrix array). The A-pose is simply the bind pose `exe+1773210` fills in at creation; nothing rewrites the ghost's matrices afterwards.
- So **pose tracking by copying** is the next test: at spawn, copy the hero's `[mi+0xd8]` array (237 x 64 bytes) onto the ghost's and copy the transform's three orientation rows (the position stays at the spawn point). Built into the prototype (`pose_copy`, on by default; the lean is only the fallback). Unknowns: whether the renderer re-reads the array after the write (we call SetModified), whether the matrices are model-space (expected) or world-space, and tearing, since the hero's array is read while the game may be updating it. The ghost is only the primary model of the memory-pose actor; the hero is also made of skin-part model instances (`OverrideAllMaterialsAction` loops them with `exe+20c9f20(SkinManager, index, 0)`), which the ghost does not have.
- **Effects:** `enm_electrified_status_post_red` is not loaded in free roam; the holo and shield materials are, but layered with override flag 2 they showed nothing. `OverrideAllMaterialsAction` always passes flag 0. The look is now chosen as the *base* material instead (F10 cycles highlight / holo / shield / electric / own); whether the "post" materials render as a base override is the open question. `StaticCompositeMaterial` (the decoy's hologram) only stores data (path at `+0x48`, alpha `+0x148`, pre flag `+0x14a`); the code that applies it was not found.

### 4.3 Why the looks never changed (2026-11-20)

- The override list is consumed by the submit code: for each submesh it calls `exe+1775ea0(ModelInst, materialIndex)`, which takes the first override entry whose id is 0 or equals the submesh's original material mapping id and uses that material **as the surface material** (`exe+1799f10`). The materials tried first (the spidey-sense highlight, the decoy's hologram post material, the defensive shield) are *composite/post* materials (`[material+0x60]` bit 12; the readback showed `composite=1`), not surface materials, so swapping them in changed nothing visible. `own` (no override) looked identical, which is how the user's F10 test showed it.
- New looks are surface materials that exist in the archive (checked with `toctool check`): `hologram_city_01`, `weather_station_frequency_L44_plane_scanlines_mat`, `light_red`, `test_grey_medium`, and the two distortion trail materials; whether each is loaded in a level is logged (`ghosts: look ... loaded / NOT loaded`). A material that is not loaded cannot be used.

## 5. Hyper-Sense crash record (2026-11-20 17:17, one occurrence, not fixed)

- Dump `Marvel's Spider-Man Remastered-v4.630.0.0 2026-11-20-17-17-11.mdmp`: access violation, game thread, `exe+319e019` (function `exe+319df00..319e33b`), write of `0x33bc0`. The function walks a linked list of render objects (next pointer at `[node+0x98]`) and pushes each into a growable array (`exe+31a81f0` resizes). The array base was null (`r15 = 0`) while the item count was `0x6779` = 26,489, so the write went to `0 + 0x6778*8`. Either the list is corrupt/cyclic (26k nodes when a few hundred exist) or the resize failed; which, is `[?]`.
- Context from `HyperSense.log`: the last look in use was **DISTORTION** (`blackcat_trail_distortion_infinite`), 25 s of clones, then slow motion was switched off and all clones despawned at once (10 despawns in 0.2 s); the crash came 1.2 s later. Spawn and despawn counts balanced (2910/2910), so no leak. HOLOGRAM, SCANLINES, RED GLOW and FLAT GREY ran the same way and ended cleanly.
- Suspect `[?]`: trail/distortion materials are drawn by a special pass whose list keeps entries for model instances that were despawned. Per the one-off rule nothing was changed; if DISTORTION (or FEAR, the other trail material) crashes again, remove them from the LOOK row or unregister the model before despawn.
- Side note: at SLOWEST (0.001x) the game clock barely advances, so the "game frozen / running again" log lines (31) flap and clones are briefly held; harmless but worth a smarter freeze test if SLOWEST is kept.

### 1.7 Transitions the ability locks do not cover (2026-11-20, static only, nothing played)

`Hero::HeroTransitionManager` (vtable `exe+38b4350`, 186 slots) has one "try to enter state X" function per transition, each returning bool. Listing the slots by the `HeroState*` type objects they reference gives the map
(slot: rva: state): 106 `980af0` TraversalStrikeFlight, 34 `971720` MeleeAir/Melee, 81 `97c470` Swing, 82 `97c9d0` SwingJump, 181 `98c9f0` AirTrick, 125 `984a10` WallRunLeap, **126 `984be0` WallRunCornerSling**,
128 `985610` and 137 `987420` WallRunJump, 129 `985a10` WallRunTopMount, 130 `985c90` WallRunToLedge, 132 `986150` WallRunTopCrest, 133 `986490` WallRunRangedEntry.
- **Corner tether = slot 126.** It builds a request for HeroStateWallRunCornerSling and passes it to the state machine (`[machine+0x50]`), returning the result. Signature `(this, vec3*, vec3*, vec3*, bool)`. DisableWebs 0.2.0 hooks it (MinHook, prologue-checked) and returns false while the web lock is on. Untested.
- **Swing kick and wall-run pull-up: not identified.** Candidates: swing kick among 34/106/81 (the air melee and traversal-strike entries; `kTraversalStrike` 0x1 is already in the combat mask), pull-up among 129/130/132. Locking the wrong one would break
  ordinary wall-running, so they wait for a log: hook the candidates, log which one returns true while the player does the move.
- **Log result (2026-11-20):** pressing JUMP while wall-running made slots 132 (WallRunTopCrest) and 128 (WallRunJump) return true in the same instant; swing/air melee showed up as slot 34. DisableWebs 0.3.0 refuses 132 with the lock on (a guess). The swing kick is kept (maintainer's call), so the logging hooks were removed (they seemed to have broken it).
- **2026-11-20 later:** refusing slot 132 left the pull-up working (hook confirmed active in the log), so DisableWebs 0.3.1 refuses slot 128 (WallRunJump) instead; the normal wall-run leap is slot 125.
- **Third log:** with slot 128 refused, slot 125 (WallRunLeap) fired right after and the pull-up still happened. DisableWebs 0.3.3 refuses both 128 and 125 (the plain wall jump goes too).
- **Confirmed in game (2026-11-20):** DisableWebs 0.3.3 refusing slots 128 and 125 removes the wall-run pull-up (it also removes the plain wall jump). The corner tether block (slot 126) was active in the log and the rooftop slingshot was reported working.
- **Downward wall-run limit (2026-11-27) [verified]:** `HeroTraversalConfig.WallRunConfig.SteeringData.TurnMaxDown` (stock 12; loaded `HeroWallRunConfig+0x58`; the indoor block's slot `+0xa0` read 30) is the steepest downward heading in `WallRunMove`, in degrees: recordings bottomed out at -12 stock and at -60 after writing 60, live, no reload. At 90 Spider-Man runs straight down (-90, 14 to 18 m/s, still `WallRunMove`, ending in `WallRunToWallCrawl`), but the sideways running animation keeps playing, so it looks like a slide; what picks the animation is **[?]**. [RE, not run] `HeroStateWallRunMoveLocal` (vtable `exe+38dbd00`; slot 11 `exe+b69350` enter, slot 12 `exe+b69f00` update) tries transitions through `HeroTransitionManager` at `[state+0x108]`; `exe+b6c430` reads animation events from `AnimControllerComponent` (`AllowWallRunSteeringEvent`, `AllowJumpTransitionEvent`, `AllowEarlyTransitionEvent`, `FinalizeMotionEvent`, `FinalizeRotationEvent`); no clip or direction parameter set by these methods was identified. `state+0x1a0` is the vertical share of the run direction (recorded +1.0 climbing, -0.98 descending, 0 level) **[verified]**; `exe+b6c170` clamps it to 0 and above when blending the horizontal and vertical speed setups [RE]. It is the Y of a direction vector at `state+0x19c`; the wall run's motion step `exe+b6c600(state, outVelocity, outRotation, outFlag, dt)` (called from `exe+b6e610`) builds the velocity from it and passes a direction to the animation request `exe+15bd1d0(anim, ., params)`, whose params start with that vector [RE]. **[verified 2026-11-27]** Steady running is `state+0x138` = 2, where the motion step makes no animation request. Showing a downward `state+0x1a0` as upward after each update makes Spider-Man travel up while the sideways animation keeps playing: movement reads that value, the running animation does not follow it. A recording of the animation controller and what it points at (two levels) showed no value that switches clips between climbing and descending runs. During a wall run the hero actor stays upright (up = world up); in `WallCrawl*` states it tilts with the wall.

## 6. Running on water in slow motion (static recon 2026-11-21, nothing run in game; SHELVED by the maintainer the same day, no probe was ever run)

**Goal:** while Hyper-Sense slow motion is on, Spider-Man runs or walks on water; slow motion off puts the normal behaviour back (fall in, tread water).

**What the game does today [RE]**
- Entering water is a state transition, not a physics effect: `HeroTransitionManager` slot 161 (`exe+98aac0`) tries `HeroStateSwim` when the hero's water info says he is deep enough, slot 162 (`exe+98abc0`) does it when riding a moving surface. Both end in `[stateMachine+0x50](HeroStateSwim, params)` like every other transition, so they can be refused the way DisableWebs refuses slots 125/126/128.
- Slot 161's test: a hero component reference at `hero+0x78c` resolves to an object; at `+0x2a4` of it there is a water block with floats at `+0x184` and `+0x188` and a flag byte at `+0x19c`. The test is `[+0x184] - [+0x188] > 1.4` (the constant at `exe+5d9f878`), unless `[+0x188] > 0`, or the flag is set and the caller asked for it. Also refused when a `NoSwimVolume` is hit (`exe+98f9a0`). What the two floats mean (water depth under the feet, surface height?) is **[?]** until read live.
- While swimming the hero uses `MoveProcessorWaterStandard` (vtable `exe+4f70e90`); it issues its own water raycasts (`SubmitRequest`, `exe+1fd7e90`).
- Water is something rays can hit: the collision profiles include `kWater` and `kGroundAndWater` (enum `cd43dfed`), `WaterCollideChecker` issues water tests, and many events carry `HitWater` / `IsUnderwater`. The hero's own ground checks use profiles such as `kHeroGround`, so the water surface is probably not ground for him. **[I]**
- The sea itself is a rendered FFT simulation (IGWater) with a read-back; whether the physics water surface is flat is **[?]**.

**Ways to do it, cheapest first [I]**
1. **Refuse the swim transition (slots 161, 162) while slow motion is on and give him something to stand on.** Refusing alone only makes him fall through the water, so it needs a floor.
2. **The floor:** a large, thin, invisible static collider kept at the water surface under him (EndlessArena already spawns actors; a flat prop with collision would do), moved with him each tick and removed when slow motion ends. He then runs on ordinary ground with ordinary animation and footsteps, and removing the collider puts him back into the normal fall-and-tread behaviour. Needs: a prop actor that is flat and solid, hiding it, and the surface height (from the water block above, or a downward water-profile raycast).
3. **Alternative, no collider:** each tick, if he is over water and slow motion is on, clamp his Y to the surface and zero his vertical velocity. Cheaper, but the game will think he is airborne (fall animation), so it probably looks wrong.
4. **Alternative, data:** make the hero's ground raycast use `kGroundAndWater`. Found as a profile enum only; where the hero's ground check picks its profile is not found yet.

**Next step (needs one in-game probe, no code risk):** a log-only build that prints the hero's water block (`+0x184`, `+0x188`, `+0x19c`) and position each second, and logs when slots 161/162 succeed, while the player stands on a pier, wades and swims. That fixes what the floats mean and what height to put the floor at. Then build option 1+2.

## 7. Accelerated Decoy (recon 2026-11-21, static only, nothing run in game)

Mod name: **Echoes of Time** (decided 2026-11-21; Split Second and others were considered; Hyper-Sense is now one of its two abilities, and nobody had installed the standalone 1.0.0). Both abilities come from *Spider-Man: Edge of Time*: **Hyper-Sense** is the Amazing Spider-Man's (slow motion + after-images, as before) and **Accelerated Decoy** is Spider-Man 2099's: one decoy of Spider-Man, placed at the player's position and pose, that enemies shoot at. The mod has a top row, ABILITY, that switches between them.

**The game already has this ability [RE]: the Holo Decoy suit power, and enemies are built to prefer it.**
- Standard enemy targeting (`configs/StandardEnemyTargetingConfig/StandardEnemyTargetingConfig.config`, a `TieredAggroTargetingGamePrius`, used by 213 of the 287 enemy actors read: thugs, grenadiers, riflemen, whip/electric thugs, prison thugs and the rest): **tier 1 is `TargetTypes: Bit9` = `kDecoy` (0x200)**, range 500 m, aggro at range 20/40/100, `ProximityAggroRate 200`; tier 2 is `kHero`; tier 3 is `kBot`/`kAlly`. So any target carrying the kDecoy bit is attacked before the hero. `StartAggro 15`, `SwitchAggro 5`: an enemy already shooting at Spider-Man switches once the decoy's aggro beats the current target's by 5. The Shocker's config is `Bit9 | kHero`.
- **Sniper config has no decoy tier** (`kHero | kBot+kAlly`): snipers keep shooting Spider-Man. Electro, Black Cat and Taskmaster configs have no tier list of their own (different structure, not read). Unknown for the other bosses.
- The decoy actor `equipment/projectile/proj_HoloDecoy_Deployed/proj_HoloDecoy_Deployed.actor` has `TargetData` with kDecoy and `kBlueTeam`, so no new data is needed for targeting. Its `SpiderHoloDecoy` component (update `exe+d31820`, vtable `exe+39083f0`) each frame: plays `HoloDecoy_Pose` once, takes the **owner's allegiance** (`exe+2114d70` of the ref at `+0x4c`, falling back to its own actor) and writes it into `TargetData` (`exe+2117e00`, plus `exe+2117f10` with `[+0x98]`), and ends via `exe+d315d0` (explosion: `DamageRadius`, knockdown, electric damage) when elapsed (`+0x88`) passes `MinLifetime` (`+0x7c`) and either `MaxLifetime` (`+0x80`), `MaxEngageTime` (`+0x84`) or a health test says so. Config fields (`SpiderHoloDecoyPrius`): MinLifetime, MaxLifetime, MaxEngageTime, Health, DamageRadius, DamageType, DamageAmount, StatusAmount, KnockbackAmount, KnockbackLevel, **MaxTargeters**. The instance offsets of Health and MaxTargeters are not read yet.

**Design [I]**
1. **Targetable part:** spawn the game's own deployed decoy actor at Spider-Man's position (the spawn path of EndlessArena/Hyper-Sense already does this). It is the thing enemies shoot at. Its own model can be made invisible with the alpha path the ghosts use, or left alone if its look is acceptable.
2. **Visible part:** the existing after-image ghost (exact pose copy, hologram look as the default) at the same spot, so the decoy shows Spider-Man's real pose rather than the fixed `HoloDecoy_Pose` clip (the decoy's own animation controller would overwrite a pose copy; the ghost has none).
3. **Lifetime:** our own timer (the new knob). When it runs out, or when combat is re-entered, despawn both actors ourselves, which also avoids the end-of-life explosion. Before that, raise `MaxLifetime`/`MaxEngageTime`/`Health` on the instance (offsets to read) so the component does not blow it up first when enemies shoot it.
4. **"Re-enters combat" trigger:** watch the event stream (`events::StartTracking` already hooks `SendEvent`, exe+16d5e80) for the hero's attacks: `HeroCombatActionEvent` (an attack was chosen, senders `exe+b873c0`, `exe+b87540`), `HeroComboUpdateEvent` (`exe+919330`, fires as the combo count changes) and `DamageDealtEvent` with `Damager` = the hero. Web and gadget damage are not combo hits, so `DamageDealtEvent` by the hero is the broadest. Which one fires on a plain landed hit is **[?]**: log it first.
5. **Fullscreen signal [?]:** ready-made pieces: the decoy's own spawn effects (`prog_suitpower_holodecoy_intro`, `..._flare`), the screen fade messages (`FadeOutMsg`/`FadeInMsg` through `MsgSend`, as EndlessArena uses; a very short out-and-in is a flash), the speed-streak screen FX (`HeroScreenSpeedFXOnEvent`), and the hologram post material `hero_perk_holodecoy_post.material`. Not tried; the fade pulse is the cheapest, the post material the nicest.
6. **No slow motion in this mode:** the mode switch just keeps `HeroTimeScaleManager` untouched and routes D-pad Right to "place decoy".

**Unknowns, in order (each is one in-game look)**
1. **P1 (no code, EndlessArena's `spawn` command):** `spawn equipment/projectile/proj_HoloDecoy_Deployed/proj_HoloDecoy_Deployed.actor` next to a group of ordinary thugs: do they switch to it, is it translucent, does it wear the suit, how long does it live, what ends it? This settles the whole idea; if it works, the rest is plumbing.
2. Instance offsets of `Health` and `MaxTargeters` (read `exe+d315d0` and the component's init `exe+d31360`/`exe+d311c0` offline).
3. Whether a decoy placed in combat is shot by enemies already mid-attack (switch rule above says yes after the aggro difference).
4. The right event to detect "Spider-Man hit someone" (log probe).
5. Snipers and bosses keep targeting Spider-Man (known for snipers). Say so in the knob's help text rather than fix it.

**Mod structure [I]:** a top row `MODE` (Hyper-Sense / Accelerated Decoy) ahead of PRESET; each mode keeps its own saved rows (separate ini sections, as the preset system already stores labels), and the rows below the mode row are the mode's own list (ModMenu already supports a rebuild via `take_rebuild`). Presets stay per mode. New decoy knobs: DURATION, LOOK (default HOLOGRAM), and the fullscreen effect choice.

### 7.x P1 result (in game, 2026-11-21)

Spawned `equipment/projectile/proj_HoloDecoy_Deployed/proj_HoloDecoy_Deployed.actor` (EndlessArena `spawn`, 6 to 10 m from the hero) with three engaged `enm_pistolthug`.
- **Targeting works.** With the hero out of sight, the thugs keep attacking the decoy. With the hero in view they shot both.
- The game's decoy looks translucent and hologram-like, lived a limited time and ended in a particle burst.
- **Design decisions (user):** our decoy is Spider-Man himself, not a hologram. Use the existing after-image `default` look with flicker on high, and flicker out when it ends instead of bursting. The deployed actor is only for targeting.

### 7.y Echoes of Time: Accelerated Decoy built and confirmed in game (2026-11-21)

Mod name: **Echoes of Time** (folder `EchoesOfTime/`, ABILITY row: Hyper-Sense / Accelerated Decoy, version 0.1.0, not published).
How it works: the game's `proj_HoloDecoy_Deployed` actor is spawned at Spider-Man's position and hidden (opacity 0, composite-overlay flag bit 3 of `+0x80` cleared on the model and skin parts, every game tick); an after-image ghost shows Spider-Man's pose and suit and flickers. Everything below was confirmed in game.
- **Targeting works** with no change to Spider-Man's own target data (an attempt to clear Spider-Man's kHero type at `TargetData+0x4c` made enemies ignore both the decoy and Spider-Man, and put Spider-Man back in stealth; removed). Enemies pick by aggro: the decoy tier's aggro-at-range is 20 at 500 m, 40 at 10 m and 100 at 7 m, the hero tier's is 20, 30 and 45 at the same ranges, and an enemy only switches target when the new one leads by `SwitchAggro` (5). So a decoy wins at equal distance, but Spider-Man within 7 m of an enemy (45) can still outscore a decoy 15 m away (about 38). This is a reading of the config values; in game, the test thug went for the decoy only after the player moved away from it.
- **Keep it alive:** `SpiderHoloDecoy` instance `+0x80` (MaxLifetime), `+0x84` (MaxEngageTime) and `+0x9c` (health) are set to 1e9 each tick; our own timer ends it.
- **Voicelines:** the 22 `SPID_GEN_HOLO_DECOY_001..022` Wwise events are dropped in a `PostEvent` hook (by FNV-1 id; the game objects are pooled pointers, so dropping by object does not work).
- **A-pose:** its first frames are an A-pose. Spawning it 1500 m up and moving it in (mi+0x30) hid the pose but enemies did not target it afterwards; zeroing the transform's orientation rows for 12 ticks (scale 0) at its real position hides it and keeps targeting. 
- **Destruction:** sending it 1500 m up before despawning removes the blue hologram blink (and its particles).
- **Player flicker:** writing Spider-Man's opacity byte (`ModelInst+0xbe`, and the same on each skin part) from our own thread or game tick showed nothing: a poke of 0x40 read back 0xFF within seconds, so the game rewrites it. Every opacity writer found by scanning the code (70 functions store a byte at `+0xbe`) is followed by `SetModified(mi, -1)` (`exe+191bf60`). `herofade.cpp` hooks that call and, while a decoy is up, writes its own random opacity into the byte for Spider-Man's model and skin parts just before the call goes through (a per-game-tick loop refreshes the part list and triggers the call). Confirmed in game 2026-11-22: the flicker shows, and it stops when the decoy ends, which tells the player the decoy is gone during a fight.
- **Death, restart, quit (2026-11-22):** with slow motion on, the toggle stayed on across a death, a mission restart or a quit to the menu, and the main loop kept writing the time scale into the next hero, so the load ran at the slowed rate. The main loop now clears the toggle (and the entry slow-motion) and removes the decoy on `PlayerDeathEvent` (`123b6f37`), `HeroStartScriptedDeathEvent` (`c61d6131`), `HeroBeginRespawnEvent` (`655e56da`), `HeroRequestRespawnEvent` (`0b3b8b30`), `CheckpointLoadedEvent` (`414ad37a`), `LevelLoadedEvent` (`fbe1b646`), and when `hero::Read` fails three polls (300 ms) in a row. Not yet confirmed in game.
- **Not working / dropped:** fullscreen flash (never showed; replaced with a ~0.35 s slow-motion beat), attack cancels the decoy (dropped: time-based only), "enemies ignore me".
- **Untested lever:** `BonusAggro` component (script node `ModifyBotAggroAction`) to raise the decoy's pull.

## 8. Swing points and zip targets (recon 2026-12-19)

### 8.1 Zip targets: perches outside aim mode, any surface inside it

- **Outside aim mode** the zip-to-point marker (`POIWebZip`, [hud-assets.md](hud-assets.md)) only lands on authored perch points (building edges, ledge paths), chosen by the
  `ZipToPerch*` system: `ZipToPerchSetupConfig` holds three aim profiles (`PriorityAimData`, `PrecisionAimData`, `AimModeAimData`), each a `ZipToPerchTargetingAimData`
  (`RangeInner/Outer/Break`, `HorzAngle*`, `AngleUp*`, `AngleDown*`, `TargetBreakTime`, `ReferenceFOV`, `FOVSideScaleFactor`, `FOVDownScaleFactor`); scoring is
  `ZipToPerchScoringPriority*`. **[RE]** (field lists from `recon/ddl_types_4.0630.txt`)
- **In aim mode** the player can pick a point on any wall, surface or ground plane, and the game offers `ZipToWall`, `ZipToSurface` and `ZipToGround` targets there.
  These targets appear only in aim mode. **[verified]** (maintainer, in game, 2026-12-19). Related names: `kZipToWall`, `kZipToSurface` (ability 35), `ZipToGroundTarget{Config,Prius}`,
  `HeroZipToWallTargetSelection`, `HeroWebZipTargetSelection`, `HeroStateZipToPointLaunch(Local)`. Where the aim-mode selection runs and what gates it to aim mode: unknown.

### 8.1b The aim-mode surface zip, read from the exe (2026-12-19) **[RE]**, nothing run

- **The target** lives in the `HeroTraversalTargeting` component (vtable `exe+38b4fb8`, type `exe+6dd8220`; get it like other hero components,
  `exe+16799a0(hero+0x80, &type)`). Getter `exe+99a970(tt, outCount*)`: count at `tt+0x12aac`, record at `tt+0x12864` (null when the count is 0). In the record:
  position `+0xb4`, normal `+0xcc` (its Y at `+0xd0` picks wall vs ground), flags `+0x115`, `+0x116`.
- **Who fills it**: the "WallTest" result pass `exe+99f550` (debug labels Aim, Path, Clear, Left, Right, Top, Bottom, "Ground", "Crawl"), called from the
  component's update-first `exe+9a2150` (which issues `IssueWallCollisionUpdateFirst`). It clears the count, then accepts the Aim ray hit if the path is
  clear and the side probes pass. The aim direction is a recent directional input (`exe+98f8f0`: under 1 s old, vector at `+0x9a8` of that component) or else the camera.
  In what was read, this runs every update and does not check aim mode.
  **[verified]** (live read at 10 Hz, 2026-12-19, rooftop facing a building): the target is filled **without aiming**, on walls (normal sideways) and on
  roofs (normal up), and holds for seconds while the camera pans. **Aiming changes nothing**: same targets, same gaps. Targets drop out at **about 38-40 m** (probably
  `HeroRangedTargetUserConfig.ZipToWall.MaxRange`, not read). The record's position keeps the last ray hit even when the count is 0, so the count is what to trust.
  `[HeroAimManager+0x68]` reads 1 while aiming and 0 otherwise **[verified]**. Components found by vtable on the hero's component list.
- **Taking the zip**: `HeroTransitionManager` slot 90, `exe+97e8a0`. It needs the target, then, unless bit 0 of its second argument is set,
  **aiming** and a press: `exe+8fce80(HeroAimManager)` returns 3 when `[HeroAimManager+0x68] != 0` (HeroAimManager type `exe+6dd5a40`), and the action lookup
  `exe+169a690` / `exe+1698d10` with `ref+0x14 = 0x12`, which is probably `HeroControl` index 18, `kWebZipToObject2` (a small index in place of a name hash, read but not proven).
  It requests `HeroStateZipToWall` (`exe+6dfc280`) through the state machine's vtable `+0x50`, falling back to `HeroStateZipToGround` (`exe+6dfba80`).
- `GatherZipToGroundTarget` (`exe+999470`) is not this. It picks among authored `ZipToGroundTarget` actors (from `AddPOIAction.AddZipToGround`), within a range.
- Point launch is `HeroTransitionManager` slot 88, `exe+97db80` (`HeroPerchTargeting`, `LedgePath`, `CustomPointLaunch`, then `HeroStateZipToPointLaunch`).
- **Two different markers** (maintainer, 2026-12-19): in aim mode the wall target shows on the **aim reticle** (`Reticle.gfx`, `GUI::PlayerHudWeapon`), not on the
  zip-to-point marker. Two other readers of the wall target (`exe+e508a0`, `exe+e51370`) belong to the photo-gadget camera overlay.

### 8.1c The zip-to-point marker and the zip it starts (2026-12-19) **[RE]**, nothing run

- **Prompt slots.** `HeroAimManager`'s update `exe+903540` (11.5 KB, called from `exe+902790`) fills 18 prompt requests, rows of 0x30 bytes from `+0xba84`:
  `+0x00` actor handle, `+0x04` -1, `+0x08` world position, `+0x14` priority, `+0x18` score, `+0x1c` POI subtype, `+0x20` prompt id, `+0x2c` flags (bit 0 = requested).
  At the end it calls `exe+900ec0(aim, slot)` for each requested slot with a non-zero position, which asks the HUD's POI element (`PlayerHUD+0x1a8`, from `exe+75e680`)
  for an interact POI. Slots 4, 5 and 14 with subtype 6 use a world-position POI (`exe+78e740`); others attach to the actor with an offset (`exe+78ba30`).
  The actor handle must resolve (`exe+15a0560`) or nothing is drawn. Unrequested slots are cleared through `exe+78ce10`. The active POIs are rows of 0x18 from `+0xbde4`.
- **Slot 4 is the zip-to-point marker** (subtype 6 = the movie's web-zip ring, `[I]`). Two sources write it, the higher priority winning:
  1. The **authored zip-to-ground target**, `exe+99b0b0(traversalTargeting, outHandle, outTransform, outPos) -> bool`, which reads `HeroTraversalTargeting+0x12b70` (handle),
     `+0x12b74` (transform, 0x40 bytes), `+0x12bb4` (position), all filled by `GatherZipToGroundTarget` (`exe+999470`) every update. Priority 4, prompt id 0x26. It only runs while
     a local flag is set (`[rsp+0x62]`, set from a context id compare at `exe+9037c2`, not the aim state).
  2. The **point-launch perch target**, `exe+99ab00` (after `exe+99aa40`, `exe+99b1a0`, `exe+99b1c0` and `HeroPerchTargeting` scoring): priority 4 or 6, prompt id 0x1e or 0x29.
  **The wall target is not a source**, which is why the marker never lands on a plain wall.
- **The zip that the marker starts.** `HeroTransitionManager` slot 94, `exe+97f1a0`: needs the `99b0b0` target, slot 4 shown (`exe+8ffba0(aim, 4)`), slot 4's handle equal to the
  target's (`exe+8ff540`), and the press `exe+98fd40`, which reads `kWebZipToObject1` (`ffaf3f23`). It then consumes the buffered presses (`0x12`, `kJump`) and requests
  `HeroStateZipToGround` (`exe+6dfba80`). So "marker plus a press, then zip to that point" exists end to end for zip-to-ground targets, keyed on one record.
- **Feeding the wall target into that record** (a hook after `GatherZipToGroundTarget` copies the wall target in when the game found no authored target), live 2026-12-19:
  the native zip-to-point marker **appears on plain walls and roofs** [verified], and it alternates with point-launch perch markers. Perch to perch and wall to wall move
  smoothly; perch to wall makes the marker jump and ghost [verified], which fits `exe+900ec0` removing and re-adding the POI when the slot's handle or subtype changes [I].
  In the next launch (0.0.3) the same pans were smooth [verified], with no code change to the marker, so the jump was a one-off. Slot 4 sampled at 10 Hz during those
  pans only ever held the injected request or nothing: the perch marker was never seen in slot 4, so point launch may draw its marker through another slot [?].
  With Spider-Man's own handle in the record, L2+R2 started `HeroStateZipToGround`, which **follows the record's actor**: Spider-Man circled himself [verified].
  So L2+R2 is the press that `exe+98fd40` reads (`kWebZipToObject1/2`) [verified], and the record's actor must not be the hero for a zip.
- **The working route** [verified 2026-12-19]: keep the injected record for the marker, and hook slot 94 so that, when the record is the injected one, it runs the game's
  press check `exe+98fd40` and on a press calls the zip-to-wall transition (slot 90, `exe+97e8a0`) with bit 0 set (skips its aim and press checks). Spider-Man zips cleanly to the
  marked wall point, outside aim mode. Slot 90 must not be a no-op: slot 94 sets `[manager+0x8e0] = [exe+7a7fbf8]`, which the aim update compares before it shows the
  zip-to-ground marker, so a replacement has to set it too.
- `Hero::AimContext*` (`exe+38b1c90..38b1da8`) are camera aim contexts (matching `HeroAimModeConfig.AimContext_*`), not targeting.

### 8.2 The swing point hunter (facts from Web Swing Controls v0.4.4, GPL-3.0, by saltyb)

Read from that mod's public source; the author reports them verified on 4.0630. Not run by this project. **[RE]**

- `SwingPointHunter`: vtable `exe+38ac210`, update `exe+86c4a0(hunter, dt)`, aggregate `exe+874f60(hunter)` (run it when `+0xf020` pending is set),
  submit `exe+871f60(hunter, inputOrigin, outPivot, outVisibleEndpoint) -> bool`. `SwingPointParameters` (broad/narrow search radius, ideal line lengths and angles) tune the search.
- Hunter fields: actor right row `+0xe880`, origin `+0xe8b0`, selected record `+0xe9bc` (0x60 bytes), selected valid `+0xea18` (byte), candidate bank `+0xea1c`
  (16 records of 0x60), count `+0xf01c`, pending `+0xf020`. Record: pivot `+0x24`, alternate hand point `+0x3c`, score `+0x58`, valid `+0x5c`, uses alternate hand point `+0x5d`, rejected `+0x5e`.
- Choosing a swing point: copy a candidate into the selected record and set selected valid before the original submit runs; the game swings to it. The hand is
  derived natively from the side of the actor-right row the pivot is on (`exe+ab2f38`..`exe+ab9640`); hand mirror flag byte `exe+6df2615`.
- Swing transition: `RequestTransition exe+20df4a0`, `ExecuteTransition exe+20dcf10`, transition type `0x01378fef`, payload 0x70 bytes with two points at `+0x24` and `+0x30`.
- **An injected candidate swings** [verified 2026-12-19]: replacing the bank in a `SwingPointSubmit` hook with one candidate (a real candidate's 0x60 bytes as the
  template, pivot and hand point moved to a wall point 9-12 m to the side, score 1000, count 1) gives a normal swing to that point, also with another mod's Submit hook
  underneath. The wall target's range (about 40 m) makes these short swings.
- **The unused per-button maps do not answer as added** [verified 2026-12-19]: `PrototypeL1/R1/L2/R2BindingsConfig` added to the hero's controller with `exe+1695a10`
  (and enabled with `exe+169a720`) left `kPrototypeL1/R1/L2/R2` at 0 while the buttons were held. The game's own setup (`exe+1e7ad10`) also calls `exe+1699cb0(ctrl,
  q[exe+7c15948], 10, 1, "PrototypeInput")` after adding; whether that is the missing step is not known [?].

## 9. How the hero is moved: swing and air motion, and the physics world's gravity (recon 2026-12-20) **[RE]**

Static reading of the exe; the hook points below were then used by a local physics mod (swing and air replaced by a simulation), which ran in
game on 2026-12-20 **[V: the hooks fire, the swing output is a displacement]**; everything else is **[RE]**.

- **State motion callbacks.** Each hero state type has a static descriptor: motion callback at +0, factory at +0xd0. The callback is a batch
  function over that state's instances. Swing `HeroStateSwingLocal` (factory `exe+abf4f0`): `exe+abac80` -> `exe+ac30e0(state, dt)`.
  `HeroStateSwingJumpLocal` `exe+afca50`, `HeroStateFallLocal` `exe+a70ff0`, `HeroStateAirFireLocal` `exe+a14bf0`: all call the jump-family
  step `exe+a8d5b0`, which calls vtable slots 36, 37 (`exe+a88ec0`, the shared air motion) and 41.
- **The swing step** `exe+ac30e0`: pivot (`exe+ab4a50` -> state +0x438), `exe+abcf40` (copies the hero transform to state +0x398..+0x3d4, so
  +0x3c8 is the position; points +0x378..+0x390 at the blended setup blocks in `HeroTraversalTracker`), then the integrator `exe+abdb30(state,
  out, dt)`: 4 substeps, velocity at state +0x4b8 (written at `abef07`), and **out = predicted position - state +0x3c8** (`abeff1`): a
  displacement for this frame. While state +0x50c < 1 (swing intro, rises at 2/s) out's x/z are blended with the animation's velocity * dt.
  Then animation parameters: `cb86ef8f` = out, `b37847ee` facing, `44d96bd9` = +0x4b8, `25f068d0` = +0x4d0 (unit velocity), submitted
  by `exe+20e0880`. Steps inside the integrator: `abb420`, `abc5d0`, `ac04f0` (the rope: removes the velocity along the line to the pivot,
  then rescales to the old speed, so a taut rope never takes speed), `abc8c0`, `abb8e0`, `abf580`, `abf850` (predicted position).
- **The swing's start speed**: enter `exe+ab97e0` -> `exe+ac00e0` takes the motion component's velocity (component `7c40bf0`, vtable +0x80)
  and reshapes it; the swing request can override it (request +0x5c, flag 2). The request's +0x54 is copied to state +0x450 (time before the
  release logic may end the swing). The game's first swing point sits 1-8 m off the chosen point; the second point is the chosen point.
- **What ends a swing** (update `exe+aba1f0`, through `HeroTransitionManager` at state +0x108): an obstacle check above 8 m/s, a run-out onto
  the ground above 5 m/s horizontal (`exe+b8fcf0` then vtable +0x488), the release logic after state +0x450 (`exe+ac1680`/`ac0ff0`, vtable
  +0x290), and generic transitions. Nothing ends a swing for being slow.
- **Air motion** (`exe+a88ec0`): vtable slot 52 builds the displacement (rbp-0x30), slot 53 derives the velocity from it; parameters
  `cb86ef8f` (displacement), `b37847ee` (velocity), `71e819a6`, `5bf7469f` (+0x1e0), `7a248ff0`. Slot 52 is `exe+a8b520(state, out, in,
  float, ptr, float, float, dt)` for the jump family; the fall state's `exe+a70510` calls it and then removes the part into a surface; the zip
  jump's own slot 52 `exe+b0d5c0` flies a launch velocity it stores at +0x30c..+0x314 toward a height at +0x304. The wall-run jump's step is
  `exe+b66920(state, out, dt)`. The hero's position from any state: `[[state+8]] + 0x30`.
- **The web zip** has no displacement step: its callback `exe+b0b350` -> `exe+b0c130` only casts obstacle rays 30 m ahead (`exe+1826600` on
  the physics system); the zip moves by animation [I].
- **Tuning that the speed and swing mods change** (HeroSwingConfig asset `B62E10A56DBB587C`, HeroTraversalConfig `856E675CC9820F58`):
  `MomentumConfig.MomentumStages[].TerminalVelocityHorzFloor` (24/28 m/s: a horizontal speed floor), `TruePivotFactorStart/Trough/Final`,
  `ReleaseParams*.Params{Fall,Low,Middle,High}.{JumpBoost, VertFloorBase, VertFloorJump, TimeToPeak*}`, `ReleaseGravityData`,
  `JumpRedirectZones[].ExitBias`, `JumpBankZones`, `MotionParams*.TurnParams`, `MotionParams*.SpeedParams.TerminalVelocity*`.
  Stock gravities: the standard swing setup's `GravityFallInit` -24 (indoor -40), `StandardFallGravity` 18, `StandardFallTerminalVelocityMax`
  42. `FallDamage` is all 0: no fall damage at any height.
- **The physics world's gravity** (Havok, for everything it simulates): the physics system `[exe+609a570]` holds the hknp world at +0x18,
  the default gravity vector at +0x68 and the current one at +0x74. `exe+1822740(system, &vec3)` sets it (stores +0x74, then Havok's
  setGravity `exe+2e56270(world, &vec4)`); `exe+18226e0(system)` restores +0x68. The script action `PhysicsSetGameGravityAction` (runtime
  vtable `exe+4f77358`, message handler `exe+2038020`: enable `cdd88655`, disable `512c18ff`) uses them. The stock value is **[?]** (logged
  by the local mod on its next run). Whether bots and the hero use it is **[?]** (both have their own gravity fields).

## 10. Weblines: what the line is, and where the swing's pivot comes from (recon 2026-12-20) **[RE]**, nothing run

The game has no web collision. A webline goes straight from the hand to its end point and passes through anything between them.
- **The drawn line is cosmetic.** `HeroRopeConfig` (DDL, size 0x178) holds only looks: `MaxRopePoints` (i16 +0x28), sine waves (+0x38, +0x58),
  `MacroShapeData`, `ExtensionData`, `PostTautWobble`, `ReleaseData`, `KnotData` and the end cone. It has no collision, bend or wrap field.
  `HeroRopeManagerPrius` adds materials and attach locators (`RopeAttachInfo`: start, grip, grip 2 and end locator names per hand).
- **Rope slots:** `HeroRopeManager` keeps 16 slots of 0x7c8 bytes from +0x50. The end point is at slot +0x67c (vec3). `exe+67d7c0(manager, handle, &pos)`
  writes it and clears +0x6a0 and +0x6a8. The swing calls it only at the attach (`exe+ab94d7`, `exe+ab963b`), so the end stays where the web hit.
- **Line shape:** `exe+679dc0(?, slot, float)` builds the line's shape each frame (called from `exe+679d4a`). It reads the config through r14, and the
  number of points is `min(MaxRopePoints, 128)`. Where the points are stored is **[?]**.
- **The swing's pivot** is `HeroStateSwing +0x150` (vec3), read by `exe+ab4a50`. Every frame, the local swing callback `exe+ac30e0` copies it into
  `HeroStateSwingLocal +0x438` (`exe+ac31d8`) before the motion step `exe+abdb30`, which works from +0x438. On one branch (gated on byte `exe+6df2878`,
  through `exe+b8fd00` / `exe+ab5dd0`) it writes a corrected pivot to +0x438 and +0x444 instead. The swing keeps no rope length (section 9),
  so moving the pivot changes the swing's radius at once.

### 10.1 Ray hits carry the surface normal (2026-12-20) **[RE]**, read by SpidyVR
The game's physics query `exe+2e67010(world, query, collector)` (common/game/rays, after SpidyVR's `native_rays.cpp`, GPL-3.0) fills hit records of 0x90 bytes:
the surface normal at +0x10 (vec3) and the share of the ray at +0x20. `rays::Normal` returns the nearest hit's normal. The zip-to-wall move
(slot 90, `exe+97e8a0`) lands Spider-Man facing the wall target's normal (record +0xcc). A normal that points toward the camera instead of along the
surface worked only when the wall was faced square on. At an angle, Spider-Man reached the wall and dropped (Aimed Webs, 2026-12-20) [verified symptom].

Several scripts hook this query (Aimed Webs, Wall Slingshot, through common/game/rays). An earlier reading was that two hooks going in at the same moment
cut one out; the 2026-12-21 probe run showed the real cause, the caller check (end of 11.1). Aimed Webs 0.9.8 beside Wall Slingshot got no ray answers for a whole session,
and loading it after the slingshots fixed that (2026-12-21) [verified]. Since then `rays` chains itself back in when its hook has never been called
while questions wait (rays.cpp, `Heal`) [not run].
The real normal fixed it (Aimed Webs 0.9.3, 2026-12-20) [verified].
- **The zip-to-wall gate** (`exe+97e93f..97e968`) [RE]: the wall target record (`tt+0x12864`, from `exe+99a970`) passes as a floor when its normal y (+0xd0)
  is above 0.85 (0.9 with argument bit 11). With byte +0x115 at 0 the floor limit is 0.71, and anything steeper is refused. Byte +0x116 non-zero makes a floor
  also pass `exe+b82630(pos)`. A normal y below -0.8 picks the ceiling animations. So +0x115 reads as "a wall may be zipped to". On the game's own wall targets
  (Aimed Webs 0.9.5 log, 2026-12-20) +0x115 was 1 on some walls (normal y 0) and 0 on others and on floors; +0x116 was mostly 1. Setting +0x115 = 1 on a
  steep record let the zip start where it had been refused [verified, 2 zips]. No distance check comes before the state request.

### 10.2 The unused web climb: `Web_Scramble` (2026-12-23) **[verified]** in game
The game ships a hand-over-hand web climb that nothing plays. It is wired into the swing's own animation choice, behind a switch that is always off.
- **Clip:** `characters/hero/hero_spiderman/animations/traversal/web_scramble_spiderman.animclip`, 0.63 s, no movement of its own. It plays the sound
  `Play_FOL_Player_Climb_Hand` twice, which is what identifies it. `web_scramble_swing_angle_spiderman.animclip` (0.33 s) goes with it.
- **Origin:** the clip, its angle clip and the animset are in the shipped `g00s000`; that archive and the original `toc` match the SHA-1s in Steam's manifest for depot 1817071, and the installed copies are byte-identical to the originals [verified 2026-12-23].
- **Driver:** `Web_Scramble` (hash 44332782) in `spiderman_traversal.animset`, with the inputs `Pitch_Offset`, `Swing_Angle2`, `Lean` and `WebScramble_Mirror`.
- **The swing's animation choice:** `exe+ab4cc0(HeroStateSwing)` fills hashes in the state on entry: +0x198 intro, +0x19c, **+0x1a0 the swinging loop**, +0x1a4 the
  kick; +0x194 is the one playing. The byte +0xf0 is the phase. At `exe+ab5851`, if the byte `exe+6df2617` is set, the loop becomes `Web_Scramble`. No
  instruction that addresses that byte directly writes it, so it looks like a developer switch.
- **Changing it in a swing:** each tick `exe+ab8d00` plays the phase's hash whenever it differs from +0x194, so calling it with +0x1a0 = `Web_Scramble` and the phase at 3 (both put back after the call) switches the loop mid-swing and back [verified]. `exe+ab7e08`
  already swaps `Web_Scramble` back to `Web_Swing_RH_A` (6eb97095) when the kick starts.
- No hero state, config field or movement for climbing a web was found, so the climb itself has to come from the mod (section 9: the swing keeps no rope length).
- **Mirroring:** `WebScramble_Mirror` (84e6d5a7) is a yes/no input, set with `exe+15c2b20(driver, hash, value)` like the game's other mirror inputs [RE].
- **The web stays on one hand** while both climb [verified: the hands grab beside the line], because nothing tells the rope manager about the second one:
  - `exe+679dc0(HeroRopeManager, web, dt)` draws one web from the hand it is on, web +0x704 (0 left, 1 right). `exe+67d760(manager, handle, hand)` changes it [RE].
  - Manager +0x7e10 + 12 x web is a second hand the line also runs through, -1 for none; `exe+9604f0(manager, handle)` sets it to the other hand and
    `exe+9606f0` clears it. The line goes tail, second hand, first hand, end; +0x7e14 is the grip's blend (0..1) and +0x7e18 its speed [RE].
  - Both hands' points are refreshed every frame before the drawing by `exe+676dd0`, in world space, 12 bytes a hand: manager +0x7d60 start, +0x7d78 grip,
    +0x7d90 grip 2, +0x7da8 the end locator [RE]. `exe+6786c0(web, out)` gives the web's end [RE].
  - Running the line through both hands in turn jitters, and the clip does not need it: it is made for a web straight above the body [verified, user 2026-12-23].
- **The swing keeps the body upright** at every web angle (7 to 137 degrees off straight up, measured in climbs) [verified]; only the pose leans. `exe+ab5e60(HeroStateSwing,
  dt, driver)` sets that lean each tick from the web's angle, state +0x1b8 in degrees (90 = web straight above): `Swing_Angle2` (5f118c92) and e47da57f =
  1 - angle/180, `Lean` (f8d44865, last value state +0x238), 46434591 = 1 - `Lean`, `Pitch_Offset` (14330330, last value state +0x250). 0.5 is the middle of each [RE].
  - Turning the body's up axis onto the web through the two transform writers (`exe+191c340`, `exe+191c1d0`), with those inputs at 0.5, puts the web in the hands
    with the camera unaffected [verified, user 2026-12-23]. The swing faces its direction of travel, which reverses when the web swings past level, so the
    facing has to be held there or the body rolls from back to the ground to back to the air [the roll verified; its cause inferred from the log;
    holding it stops the roll, verified in game]. In use in Aimed Webs 2.0.0 (`AimedWebs/src/climb.cpp`).
- **The swing's jump** is asked for in `exe+ac3a20` (HeroStateSwingLocal): `exe+909320(input, kJump, 0.2 s, ...)`, answer at local +0x5f1 [RE]. Hiding `kJump` from the action
  lookup `exe+169a690` for a press that starts in a swing stops it [verified].
- Named in the asset list but not in the game's data: `hang_inverted_spiderman`, `aggro_stealthkill_back_climb_*`, and the ladder and pipe climbs of `hrm_bdy_firsthero`.

## 11. Riding moving things: moving surfaces, vehicle attach, and the attach and helicopter hero states (recon 2026-12-21) **[RE]**, nothing run

Asked: could a webline hold a moving car or train and pull Spider-Man along behind it? The game has no webline tow. What it does have:

- **Moving surfaces** (component `MovingSurface`, type `exe+7c42490`; rider `MovingSurfaceRider` `exe+7c42680`; `MovingSurfaceCollection`). `MovingSurfacePrius`:
  `MotionStyle {kParentMode, kFollowMode}`, `ApplyStyle {kApplyFirstContact, kApplyAttachedOnly, kApplyIfOver, kApplyAlwaysJumps, kApplyMomentum}`,
  `CameraStyle {kCameraAdjustAll, ...Rotation, ...Position, ...None}`, `ReferenceJoint`, `UpdateRiderGravity`. Spider-Man standing on it is carried along;
  `StumbleSurfaceRidersEvent` and `PreventRagdollOnMovingSurface` go with it. `vehicle/veh_rb_subway_train_car/veh_rb_subway_train_car_curve_follow.actor`
  has `MovingSurface {ApplyStyle kApplyFirstContact}`, `RiderConstraintVolume`, `SimpleMover`, `MovingObjectHelperVelocityPredicted` and
  `AmbientCurveFollower`: a train car that follows a curve and carries a rider. The plain `veh_rb_subway_train_car.actor` has none of that.
- **Vehicle attach** (chase cars): `vehicle/veh_crimes_car/veh_crimes_car.actor` and `veh_taxi_manual_civridable.actor` carry `VehicleAttach`
  (`AttachLocations[]` with transition animations between rear, centre and front, `AutoAttach`, `AllowManualDetach`, an animated camera, takedown data),
  `Ridable` (seats, riders' attacks), `VehicleManualControl` (flee speeds) and a roof parkour path. This is Spider-Man clinging to a fleeing car in a chase.
  `vehicle/veh_os_sedan_01/veh_os_sedan_01.actor` has only `PhysicsComponent`. Ambient traffic is placed by `VehicleSystem`, not by zone spawners;
  which actor its cars use, and whether any of them can be attached to, is **[?]**.
- **`HeroStateAttachToActor`** (type `exe+6debf20`, local `exe+6dec020`): referenced by `VehicleDriverCarSteering` (`exe+e38de0`), which reads the input
  action lookup (`exe+169a690`) while the hero is in `HeroStateAttachToActorLocal` and steers a `VehicleSteerable` (`VehicleSteerablePrius`: friction,
  mass, `TurnPower`, `ThrustPower`). So it is the state for Spider-Man attached to a car that Spider-Man steers [I from the references]. Zones that attach the hero to
  vehicles: `VehicleAttachScriptAction` in `GP_A1_CONSTRUCTION`, `CTNS_SS_CHASE`, `HH_CAR_01`, `TEST_CTNS_CAR_CHALLENGE` and the vehicle crimes.
  Which actors carry `VehicleSteerable` is **[?]**.
- **`HeroStateHelicopter`** (type `exe+6ded380`): used by `HeroHelicopter` (`exe+850d70`) and the script node `HelicopterAction` (`exe+c14230`; inputs
  `EnableHelicopter`, `EnableAttach`, `SetCurvePath`). `HeroHelicopterConfig` is a gunner's config (burst fire, overheat, missile warnings, lock-on,
  zoom camera). No MSMR zone uses `HelicopterAction` (`recon/zone_script_nodes_4.0630.txt`), so it looks unused in this game [I]. It is not hanging
  from a helicopter.
- **Spline motion** (`SetSplineMotionModeAction`: `ForceStrafe`, `ForceRollDodge`, `Type {None, Train, TrainRestricted, Helicopter, DocOck}`) keeps the
  hero on a path during set pieces; used in `GP_A2_GCT` and `GP_A1_GALLERY` only.
- **A web between two actors already exists as an object:** `objects/fx/i20/webs/mis_construction_webconnector_helitogenerator.actor`
  (`GP_A1_CONSTRUCTION`), a webline drawn from the helicopter to the generator.

For a tow behind a webline: the swing's pivot can follow a moving point (section 10), but the swing keeps no rope length, so nothing pulls Spider-Man
along when the anchor moves away; a tow needs its own velocity each frame, and there is no towing or gliding animation. Riding a moving surface is native
(chase cars, the curve-following train); a tow is not.

### 11.1 A ray hit names the object it hit (recon 2026-12-21) **[RE]**, nothing run

How the game reads the 0x90-byte hit records of `exe+2e67010` (section 10.1), from its own caller `exe+1817190` (the code after the cast, `exe+18173d1..1817697`),
which copies each hit into a 0x40-byte result:

| Hit +off | What | Result +off |
|---|---|---|
| +0x10 | surface normal (vec3) | +0x0c |
| +0x20 | share of the ray; hit point = start + share * displacement | +0x00, point at +0x18 |
| +0x48 | Havok body id (low 24 bits; `0xffffff` = none, then the result gets no object) | |
| +0x54 | copied to +0x04, then overwritten by +0x78 | |
| +0x70 | **handle of the hit's owner** (index in the low 24 bits, generation in byte 3) | +0x08 |
| +0x78, +0x7c, +0x80 | ids (the result's +0x04, +0x3a, +0x3c) | |
| +0x84 | u64 (shape user data [I]) | +0x30 |

`exe+18282f0(&exe+78939d0, &body id, &owner handle)` finds the body in the physics system at `exe+78939d0` (hash at +0x28, slots of 0xa0 at `[+0x23468]`,
the slot's +0x30 must equal the owner handle), then resolves the owner with **`exe+191bd60(&handle)`**: table `[exe+7a436e8]` of 16-byte entries (pointer,
generation byte at +8), count `[exe+7a43704]`; it returns 0 for a stale handle or when the object's byte +0x5f is set. From the owner (+0x88 -> +0x218, a
joint list) it returns the index of the joint that was hit (result +0x38, `0xffff` = none), and the caller turns the hit point into that joint's local
space using the owner's joint matrices at `[+0xd8]` (0x40 each; result +0x24..+0x2c).

So a hit leads to the object it hit, and to the point on it in the object's own space, which is what a webline that rides on a moving car needs. Not known
[?]: what the owner is (the entity, or a component of it; it is not an actor-table slot, which is 0xc0 bytes), how to get from it to the entity's handle,
and whether traffic cars and trains answer the mask `common/game/rays` uses (0x410: targeting and hero-alt-move). A probe that logs the owner's vtable
(RTTI name) for webs fired at cars answers all three.

First probe run (Web Tow Probe 0.1.0, 2026-12-21) [verified, one session]: every camera-ray hit had an owner handle, buildings and roads included
(0 hits without one in 1,079), and every owner resolved through the `exe+191bd60` table. The owner is not a C++ object with RTTI at +0 (no class name
could be read). For 38 owners an actor-table entity held a pointer to it; those are the actors (cars, people). The entity's transform (`[entity]+0x30`)
is in world space and moved with the car (2.5 m in 0.3 s for one); the owner's joint matrices at `[+0xd8]` are in the object's own space and did not
move. So hit -> owner handle -> the entity that points at the owner -> its world position is a working path to the car a web lands on.

Two scripts hooking the cast: `common/game/rays` checked that it was called from the game's call site by its own return address. A hook on top of
it (another script's) makes that address the other hook's, so it answered nothing: Aimed Webs got 0 ray answers under Web Tow Probe (2026-12-21)
[verified]. That was also the 0.9.8 "cut out" under Wall Slingshot. Since 2026-12-21 it looks for the game's return address in the stack slots above
its own [not run].

## 12. The mid-air web zip (Cross in the air) (recon 2026-12-21) **[RE]**, nothing run

- State `HeroStateWebZip` (type `exe+6dfb380`, local `exe+6dfb490`), entered from `HeroTransitionManager` slots 83 (`exe+97ccc0`, reads the input action
  lookup `exe+169a690`) and 84 (`exe+97cf40`, uses `HeroMoverManager` and **`HeroWebZipManager`** (type `exe+6dd87e0`, vtable `exe+38b5e08`)).
- The local state's start (`exe+b0a080`, slot 12) builds the launch with `exe+b0b540` from its own fields: a vec3 at **+0x254**, +0x26c, a vec2 at +0x284,
  +0x12c, +0x28c, +0x2a4 and flag bytes +0x2c2..+0x2d0. Which of them is the direction is [?] (+0x254 is the likely one [I]).
- `WebZipSetupConfig` makes it a shaped launch, not a pull to a surface: `SpeedBoostForwardMin/Max`, `SpeedBoostLeft`, `SpeedInMin/Max`, `BoostSpeedCap`,
  `OutSpeedFloor`, `OutHeightMin/Max`, `TimeToPeakMin/Max`, `GravityFall`, re-zip timing and bonuses (`ReZipBonus`, `ReZipTwo`, `ReZipThree`).
  `WebZipMomentumData` (`ZeroAngleStart`, `BackAngleStart`, `BackMomentumCap`) shapes it by the angle to the current motion.
- `HeroWebZipManager` is also used by `HeroStateWebLineFire` (`exe+a3c1c0`, `exe+a3ddc0`), so it is the likely source of the web's end point for the
  line drawn during the zip [I]. Where that point comes from (a surface found ahead, or a point in the air) is [?].

**First probe run (Web Zip Probe 0.1.0, 2026-12-21, 18 zips) [verified]:** slot 12 (`exe+b0a080`) runs **every frame** of the zip (11-12 calls in
0.3 s), so it is the zip's update, and it rebuilds the launch through `exe+b0b540` from the fields each frame.
- **+0x254 is the zip's target point:** a world point 99.3-99.8 m from where the zip started, every time, along the horizontal direction below. It is
  not a surface (it was there with nothing within 150 m of the camera).
- **+0x26c (= +0x278) is the zip's horizontal direction** (unit, y = 0); +0x260 is its opposite. It is near the camera's direction when the stick
  points ahead (4-27 deg) and 90 deg off it when the camera was turned to the side, so it follows the movement or the stick, not the camera [I].
- **+0x284 is a velocity** (18-56 m/s, within 0-17 deg of the travel).
- `HeroWebZipManager` held no position near Spider-Man in its first 0x200 bytes. Where the drawn web ends is still [?].

**Second and third runs (0.2.0, 21 zips; 0.3.0, 38 zips; 2026-12-21) [verified]:** writing +0x254 (the aim point) and +0x26c/+0x278 (the flat direction to
it) before slot 12 each frame turns the zip toward that point; the height stays the game's own arc. **The zip's web is a `HeroRopeManager` slot**
(section 10): a slot becomes valid at the zip's 5th-8th frame with flags `09`, and the game ends it on a real surface 13-108 m away, often near
the game's own target. Its end point (+0x67c) can be written each frame of the zip (written on 6-7 frames per zip in the 0.3.0 run).

**Fourth and fifth runs (0.4.0, 230 zips; 0.5.0, 14 zips; 2026-12-21/22) [verified]:** moving Spider-Man along the straight line to the aim point
through the hero transform's position writer (`exe+191c590`) steers only the zip itself: about 0.23 s and 12-24 m. After it, Spider-Man flies
on with the game's own momentum (about 20 m more in the next 0.3 s, flat or rising), so the height does not follow the aim point (aimed 13 m
below: 0.2 m lower on average). A hardware write watch on the transform's position (+0x30, +0x38) during zips found no other writer: every write
went through `exe+191c590` (its stores at `+191c5a4/5aa/5b0/5b7`, one per component), called from `exe+1fbe752` (itself from `exe+1a03464`, the
one that moves) and from `exe+1d58b27` (writes the same value). Where the post-zip momentum is kept was not found [?].

**The launch builder `exe+b0b540` (static read, 2026-12-22) [RE]:** slot 12 calls it from `exe+b0a241` (return `exe+b0a246`) when flags
+0x2bf and +0x2be are clear, with `rdx` = the launch velocity out (vec3, then handed to `exe+864e60` with `&state+0x284`), `r8` = a float out
(vertical speed / time), arg 7 = the flight time out, and arg 6 = a block built from the state:

| Block | State | Use in the builder |
|---|---|---|
| +0x00 vec3 | +0x254 | the target point |
| +0x10 pointer | &+0x26c | the direction, copied whole (x, y, z); the launch velocity is direction × speed, so its **y becomes vertical speed** |
| +0x18 vec3 | +0x284 (x, y, z) | Spider-Man's velocity at the start: x and z set the speed; a negative y (falling) is carried into the launch |
| +0x20 float | +0x28c | (read with +0x284's x as a 2D pair) |
| +0x24 float | +0x12c | at least 1; scales the flight time when there is no target |
| +0x28 int | +0x2a4 | picks one of four tuning blocks (speeds, heights) |
| +0x2c byte | +0x2c2 | **target on**: allows the height correction below |
| +0x2f byte | +0x2ce | target counts only when more than 0.25 m above or below |

The speed comes from Spider-Man's horizontal speed and the tuning block; a lift (the arc) is added to the vertical speed. **Height
correction:** with +0x2c2 set, the target within 0.92 of the direction (about 23 degrees), and the target no more than 30 degrees below
(`atan2(dy, h)` against 30.0 at `exe+384002c`), the vertical speed gets `(dy + 1.5) × speed / h` added: the arc reaches the target's height
(1.5 m over it) when it has covered the horizontal distance. A free mid-air zip leaves +0x2c2 clear (0.2.0 wrote the target and saw no
height change) [I]. Constants: 0.92 at `exe+384ee28`, 1.5 at `exe+3834a0c`, 0.349 rad (20 degrees) at `exe+3854988` for the no-direction case.

**Where the launch goes (static read, 2026-12-22) [RE]; 0.7.0 run [verified]:** the builder runs **once per zip**, on its first frame (0.7.0
log, 52 zips). Slot 12 then calls `[state+0x108]` (`Hero::HeroTransitionManager`) vtable +0x290, slot 82 `exe+97c9d0`: the same "enter
`HeroStateSwingJump`" entry a swing release uses (section 1.7). It is called as `(manager, velocity*, block*, mode 0x12, flags)`; the block
is built at `rbp-0x70` in slot 12: +0x00 an animation hash, +0x18 the builder's `r8` output (vertical speed / flight time: the pull while
rising), +0x1c the builder's `r9` output (the pull while falling, 18 to 28 m/s² in the 0.10.0 log; not a time, as an earlier version said), +0x20 an extra float (only with +0x2ce set), +0x24 an override (used when not negative). Slot 82 turns the velocity into a request
(`exe+afc920` builds it): a flat unit direction from its x/z, the horizontal speed, the vertical speed (request +0x58), the block's +0x18
and +0x1c (request +0x60/+0x64) and +0x20 (+0x7c), and hands it to the state machine (`[manager+0x50]` vtable +0x50). So **the flight after a
zip is a swing jump** (the jump-family air motion, `exe+a8d5b0`/`exe+a8b520`), flown by the game with its own camera. How the swing jump
reads the request: see below. In 0.7.0, raising the vertical speed to +39.6 m/s (with +0x18 = speed / time) gave
only +7.9 m in the next 0.5 s; lowering it to -18.6 m/s gave -10.2 m. (Only the zip states call `[+0x108]` +0x290 with a `+0x108` load:
`exe+b0a3e8` and `HeroStateWallCrawlToZipLocal` `exe+b52b16`.)

**How the swing jump flies the request (static read, 2026-12-22) [RE], nothing run:** the jump state's slot 11 `exe+a86490`
(`HeroStateJumpLocal[11]`, shared by the swing jump) copies the request: +0x58 (vertical speed) to state **+0x1f0**, +0x5c (horizontal
speed) to +0x274, +0x60 to **+0x1e0**, and +0x64 or +0x60 (`exe+a7d9c0`: +0x64 when it is not below a threshold) to +0x1e4; +0x7c to +0x1fc.
+0x1e0 is a **deceleration** (m/s per s), not a speed: the air motion `exe+a8a2f0` computes the apex height as `0.5 x vy x (vy / +0x1e0)`
(`exe+a8a58e`..`a8a5be`, 0.5 @`exe+382e128`), i.e. `vy^2 / 2a`, and `exe+a88ec0` swaps +0x1e0 for +0x1e4 once the jump time passes +0x1fc
(`exe+a89d4e`). With the zip's own `a = vy / T` the apex is `vy x T / 2`: **half** of what a straight line at `vy` for `T` would give. That
explains 0.7.0's weak climbs: adding `dy / T` to vy climbs about `dy / 2`. To top out at `dy` after `T`: `vy = 2 dy / T` and `a = vy / T`.
The fall (vy negative) is not decelerated this way (the check at `exe+a8a596` needs vy > 0), which fits down zips reaching more of their target.

**Where the drawn web ends (static read, 2026-12-22) [RE], nothing run:** the web is the `Hero::HeroRopeManager` slot (16 of 0x7c8 from
+0x50); the line drawn is a strand of points in the same slot from +0x1c (12-byte points), rebuilt each frame by `HeroRopeManager[15]`
`exe+95f9c0`. Its far end is **not** a value you can pin: while the slot is being shot (`+0x76d` 0 or 1) `RopeManager::Internal_UpdateEventRope`
`exe+679670` rewrites +0x67c each frame and casts **its own ray** (`exe+1826490`, world `[exe+609a570]`) from the hand to the hand's target,
**manager +0x7da8 + 12 x hand** (hand = slot +0x704, 0/1; read by `exe+678600`, written only by `exe+67b7f0` and `RopeManager[0]`). On a hit it
stores the point (+0x67c, world +0x738, +0x72c in the hit body's space, the body's handle at +0x714) and sets +0x76d = 3; from then on the end
follows the hit body. So to land the web on the marker, the hands' targets must point at it while the web is in flight. The `WebLine`
classes (`WebLine::TransitionCollision` `exe+6e1100`, `WebLineUpdateEvent` builders `exe+6e0230`/`6e02e0`) are a separate ledge-path
system, not this web.

**The zip's web is made attached, from its request (static read and 0.8.0 run, 2026-12-22):** the zip's rope slot has `+0x76d` = 3 and its end
fixed from its first frame, with `+0x738` never set (0.8.0 log, 60 zips) [verified], so the rope ray above is not used for it and aiming the hands'
targets does nothing [verified]. The zip is two state objects: `Hero::HeroStateWebZip` (vtable `exe+38d3ee8`, shared with `AutoLaunchSling` and
`ForceReturnWebZip`) and `HeroStateWebZipLocal`. **`HeroStateWebZip[11]` `exe+b065c0`** is entered with a request (rdx) [RE]: +0x47 the zip's target
point (-> state +0x12c), +0x2f / +0x3b the left / right web anchors, used when bits 12 / 13 of the flag dword at +0x6f are set (-> +0x150 / +0x15c,
flags +0x1a0 / +0x1a1), +0x23 an object handle (-> +0xfc) and +0x2b a bone (-> +0x100); **bit 7 = both hands** (both anchors at +0x12c, used only
when no hand is given and no bone, `exe+b068f9`); with no hand given the hand on the target's side is used, anchored at +0x12c (`exe+b06816`). An
animation event handler `exe+b08a10` can set the same fields from an event of the same layout. **`HeroStateWebZip[25]` `exe+b08490`** makes the
web(s) once its time +0x168 has passed (+0x1a2 marks it done): per hand, attached to the object at the anchor (`exe+67d880`), to a bone
(`exe+67d820`) or to the world point (`exe+67d7c0`). `HeroStateWebZip[13]` `exe+b07310` picks the zip animation (left-only zips call `exe+85f640`);
bit 7 plays a two-handed pose that looks like the wall launch (0.9.0 run) [verified]. The HeroTraversalTargeting attach ray that finds the target is `exe+99e220`
("IssueWebZipAttachCollision"). Zips are never closer than 0.73 s apart (0.8.0 log, end to start) [verified].

**When the game's own zip is two-handed (static read and 0.10.0 log, 2026-12-22):** it is bits 12 **and** 13 of the request flags, each hand with its
own anchor (not bit 7). A zip with flags 0x3000 made two webs, and the player saw the two-handed zip [verified, one case]. Who sets them [RE]:
`exe+99e220` casts one ray straight ahead (110 m), then left/right pairs at 11.7, 23.3 and 35 degrees to the side, in three rows 0, 11 and 22
degrees apart in pitch (sign not read [?]). `exe+99f9f0` reads the answers in that order: the straight ray hits, the right hand; a side ray under
25 degrees hits, that hand (both sides at once: one of them at random); nothing nearer but **both 35-degree rays of a row hit: both hands**
(`exe+99fc86` writes 0x101 to HeroTraversalTargeting +0x131a8). The left/right points are at +0x1317c / +0x13188. HeroTransitionManager slot 84
(`exe+97cf40`) copies them into the request through `exe+b091b0` (left, bit 12) and `exe+b091d0` (right, bit 13).

**When a web zip can start at all (static read, 2026-12-22) [RE]:** slot 84 asks `exe+99abc0(HeroTraversalTargeting, count*)` for the target record
(return `exe+97d346`); null means **no zip**, whatever the zip-to-point marker or a webline could reach. It returns +0x11f84 when the count at
+0x12a9c is not 0, else +0x13098 when the byte +0x131ab is set, else null. Slot 84 reads from the record: +0x8c object handle (0 = none), +0xb4 target,
+0xcc direction (negated), +0xe4 / +0xf0 left / right anchor, +0x110 / +0x111 left / right given. The game's launch speed does not depend on the
distance: about 25 m/s across, 0.5 to 0.75 s, for targets 10 to 116 m away (0.10.0 log) [verified].

**How a zip to a point ends (static read, 2026-12-22) [RE]:** slot 90 (`exe+97e8a0`) sends a floor (normal y above 0.85) to `HeroStateZipToGround` only when the
wall target's +0x116 is set and `exe+b82630(position)` says no; with +0x116 = 0 a floor is treated as a wall (Spider-Man crawls on it, seen in game). The ground
zip ends in `HeroStateRollLand` (`exe+b10940`, once state+0x31c is set). The wall zip, in its landed phase (state+0x260 == +0x2a4), asks slot 124
(`exe+983600(manager, flags, into-wall direction, 0)`) with 0x200 = crawl to run (`HeroStateWallCrawlToWallRun`), once the landing animation allows it
(state+0x364), else slot 112 = crawl. Slot 124 without 0x200 enters `HeroStateWallRunMove` directly; bit 0 = no button, speed or angle tests, bit 1 = straight up.
Slot 14 (`exe+96dea0`) enters `HeroStateRun` (type 1 plain, 4 from standing, 5 already moving) and needs the stick pushed (manager+0x168). Held actions this
frame, manager bytes: +0x198 kSwing, +0x199 kSprint, +0x19a kWallRun, +0x19b kAimMode, +0x19c kJump (`exe+991c83`).

Entering the wall run and the run from a landed zip this way works in game **[verified 2026-12-22]** (slot 124 often refuses for the first 1 to 3 frames; why: [?]; bit 18 of manager+0x154 is not set then).

**Starting speed of the runs (static read, 2026-12-22) [RE]; writing params +0x4c works in game [verified 2026-12-22]:** `HeroStateWallRunMoveLocal` slot 11 (`exe+b69350(local, params)`): params +0x24 point, +0x30 normal,
+0x3c heading, +0x4c speed (above 0: used as is; -1: from the mover's velocity), +0x50 least speed. The speed is local+0x1a8, the run's top speed +0x1ac; while +0x1b0
(seconds) lasts a higher speed is held, then `exe+b6b3a0` brakes it. The ground run's update is `exe+aa0180`; `HeroStateRunLocal` slot 20
(`exe+a9b1c0(local, out, dir, float, ptr, speed now, speed wanted, dt)`) returns the frame's step in metres: speed eased towards the wanted one, except during the start
animation (local+0x124 = 2 or 3), when it is the animation's own movement. The speed now is measured from the mover (`MoverStandard` slot 16).
Lengthening the step slot 20 returns, while the start animation plays, carries a zip's speed into the ground run **[verified 2026-12-22]**; the run's own top speed was 29 to 31 m/s there.

**Web strike press against web zip (static read, 2026-12-22) [RE], web strike priority and the zip seen in game the same day:** the combat web strike is HeroTransitionManager slot 44 (`exe+972df0(manager,
exclude, bool)`): `kWebStrike` pressed (`exe+909320(input = manager+0x60, action, seconds, held counts, -)`), then a target from the hero's targeting
(handle at manager+0x7a4, resolved with `exe+16798f0`): `exe+8ff1a0(targeting, kind, true)` for kind 6, then kind 1; an active kind 7 (vehicle) refuses;
kind 2 counts when it is `HeroChaseZip`'s target (+0x48). Kinds are records of 0x30 bytes: handle at +0xba84, flags at +0xbab0 (bit 1 = active). It enters
`HeroStateWebLineFire`. `exe+9097c0(input, action, 0)` uses a press up. **The air states ask slot 84 (web zip) before slot 44** (`exe+a87341`, then
`exe+a87367`; swinging: `exe+aba55a`, `exe+aba784`), so a zip put on the strike press must ask for a strike target itself.
`HeroStateWebZip` is also entered for zips onto a vehicle (slot 91 `exe+97ed50`), an object (slot 83 `exe+97ccc0`) and a combat target (slot 95
`exe+97f3c0`); only slot 84 goes through `exe+99abc0`.

### 12.1 Zip-to-point: travel speed and leaving it early (static read, 2026-12-22) **[RE]**, partly run

The perch, ground and wall zips (`Hero::HeroStateZipToPointLaunch` / `ZipToGround` / `ZipToWall`, vtables `exe+38d5b68` / `38d5c90` / `38d64c8`) share
their travel code.

- `exe+b14dd0(state)` sets the speed once per zip (+0x2c8 marks it done): **+0x234** speed (m/s), **+0x238** speed lost per second, **+0x23c** the
  slowest it gets, +0x240 an addition for a moving target. The speed runs between two pairs of limits in the hero config (`+0x508`, by distance) and
  takes the arriving speed into account. With +0x2dc set, `exe+b14a80` uses distance / +0x284 instead (a fixed time).
- `exe+b19410(state, dt)` moves Spider-Man each frame in a straight line at that speed (called from slot 26 `exe+b12370`). With +0x1bc = 1 the zip
  follows a spline and these fields are not used.
- +0x260 is the current phase; it equals +0x280 while travelling, one of +0x264 / +0x26c / +0x274 / +0x298 before that, and +0x2a4 / +0x2b8 on arrival.
- Slot 18 (`exe+b11600`) estimates the time left from the same fields. Slot 20 (`exe+b118f0(state, matrix*, bool)`) gives the target's matrix.
- The player's side (`...Local`, vtables `exe+38d5dd0` / `38d5ea0` / `38d6608`) holds the state's handle at +0x198 and the HeroTransitionManager at +0x108.
  Its slot 12 (`exe+b19fb0` / `b10940` / `b21dc0`) asks each frame whether to leave. When the perch zip loses its target it calls HeroTransitionManager
  slot 20 (`exe+96e580(manager, velocity*, force, 0)`), which enters `HeroStateFall` with that velocity: the game's own way out of a zip in mid-flight.

0.11.0 run of the local probe (2026-12-22, 67 web zips, 10 zips to a point) [verified]: a record of our own returned from `exe+99abc0` starts a zip; launches of
up to 75 m/s across and 110 m/s up are flown as given, unclamped, and climbs end at the height worked out from the rising pull; writing +0x234 / +0x238 /
+0x23c after `exe+b14dd0` changes a wall zip's speed (the game's own: 27 to 41 m/s, losing 3 to 4.5 m/s each second down to 30); manager slot 20 called
from slot 12 ends a wall zip in a fall (two tries, both worked). A ground zip lets go the same way (two tries, both worked). Not run: letting go of a perch zip. Aimed Webs 1.1.0 uses all of these.
Its web zip launches along the line at Spider-Man's speed plus a boost and does not arrive at the marker; the block's +0x18 (velocity at the start) is read for that [verified 2026-12-22, 36 zips].
