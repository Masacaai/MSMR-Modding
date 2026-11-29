# Lighting, atmospheres and time of day

## Lighting, atmospheres and the time of day (2026-11-09; found for Manhattan Skies, details in `docs/internals/atmosphere-and-menu-recon-log.md`)

All `[V]` = verified in game. Addresses are `exe+RVA`.

- **Seven lighting modes** [V]: index 0 Day, 2 Sunset, 5 Night, 1 Night variant, 3 and 6 Overcast, 4 Early Morning (the game's `kBlackout`; the opening mission's dawn).
  The setter is `exe+1f7f9e0(world+0xe10d0, index)`, the world getter `exe+1f707e0`, the current mode `world+0xe2040`. The game's own Settings option only offers Day,
  Sunset and Night. Each mode swaps a base **atmosphere** (sky, sun, reflected light, exposure, fog) and a world "levellight". The lit windows and street lamps follow
  the mode, not the atmosphere: nothing we tried (overlay zones, levellight headers, atmosphere fields, a Day/Night 0/1 switch at `exe+728390c`) changes them alone.
- **The game sets its remembered mode while a world loads** [V]: the setter is called with the mode field still unset (`-1`), once per load (story missions too, which is why a
  mode forced there applies to missions). **Never call the setter later during a load**: a call 3 s after the field became readable hung the loading screen for good.
  Swapping the index inside the game's own load-time call works with no transition.
- **Atmosphere pool** [V]: manager `exe+60430c0`; `AtmosphereAdjust` `exe+162f020(mgr, slot, delta, mask, min, max)` adds weights (base = 2; the map screen adds 1000);
  recompute `exe+162ff10(mgr)`; slots are 0x8c0 bytes each. Load any of the **124** atmospheres in the toc with `exe+1626380(manager, id, ...)`, release a slot with
  `exe+1624e80(manager, slot)`. Slot fields: refcount dword `+4`, asset id `+8`, sun block `+0x2a8..0x2bc`, fog distance `+0x588..0x594`, fog density `+0x598..0x5ac`,
  fog colour `+0x5b4`, haze `+0x5c0`, exposure `+0x484`, colour filter `+0x668/66c/670`, clouds `+0x81c`. `+0x47c/+0x480` give black or white screens: leave alone.
  The game's own activation of the next base atmosphere (`caller exe+1a1b59e`, delta > 0) must be swallowed while an override is on.
- **Rain** `[RE, 2026-11-29]`: part of the atmosphere, not a separate system. `AtmosphereDef.Weather` (`WeatherDef`, `recon/atmospheredef_flat.txt` from `+0x880`) holds
  `WeatherConstant`, `WetSurfaces {Enabled, PorosityTexture, StreakTexture, SplashTexture, Wetness, GlossLimit, VFXSplashRange, VFXSplashRate}`, **`Particles {Enabled, Texture,
  NearFadeDistance, MaxDrawDistance, WindInfluence, Turbulence, Density, Speed, Size, Alpha, Color, ExposureDuration, MotionStretchMax(Far), RainBloomInfluence}`** (the rain streaks)
  and `Wind {Enabled, Intensity, Azimuth, WindGustsIntensity}`; global splash tuning is `WeatherSettings`. So a rain switch is an atmosphere edit (or a lighting mode that has it).
  Pedestrians follow it: the pedestrian environment update (`exe+d6c040`) reads a rain intensity from the live atmosphere state (`q[exe+6043288]`, an array of 4 pointers, one per view;
  value at `+0x43c`, threshold `d[exe+73cf58c]`) and sends `PedestrianRainToggleEvent {Enabled}` (`0xfe3e2b8a`) when it crosses the threshold (umbrellas); `PedestrianLoadConditionWeather
  {Default, Rain}` picks rain wardrobe sets. There is **no sky lightning or thunder system**: every "lightning" class belongs to combat (Electro, Vulture's lightning rush, chain lightning).
  Water look is per water volume (`VolumeDef.Water` = `WaterDef {Type kOverrideOcean/kLocalWater/kOcean/kHole, ReflectionMap, Material, WaveAmplitude, ChopScale, WindSpeed, TimeScale,
  Foam*, Darkening, Depth, Color}`), not linked to the weather.


## What follows the time of day (2026-11-29)

`[RE]`, not run. The game's day/night is the two-value `LightingMode` {kDay, kNight} (the seven atmosphere looks are `LightingModeGame` {kDay, kNight, kSunset, kOvercast, kBlackout,
kNightRain, ...}). A change sends **`LightingModeTransitionStartedEvent`** (`0x4d116e75` `{CurrMode, NewMode}`, from `exe+1f7eb20`) and **`LightingModeTransitionFinishedEvent`**
(`0x8dd5dcd8` `{PrevMode, CurrMode}`, from `exe+1f7e9b0`). What listens to the start event: `VehicleSystem` (traffic sets: `VehicleSetEnableFilter.LightingModes[]`,
`VehicleSetOverridePrius.LightingMode`), `ParkedCarSystem` (parked cars), `DynamicLoadScreenSystem` (the transition load screen), `SaveFile`. Pedestrian sets choose by
`PedestrianLoadConditionTimeOfDay {Day, Night}` (and the override static `d[exe+5dbb6a0]` in [systems-map](systems-map.md)), `...Weather {Default, Rain}`, `...Act`,
`...Mission`, `...MissionObjective`. Overlays can load by mode (`LightingModeOverlayTriggerPrius`), mission objectives and checkpoints carry `OverrideLightingMode` / `LightingMode`,
the open-world tiles have `_ground_overlay_act1_2_day` / `_night` variants, and `OnLightingModeChangedAction{StartActive, TriggerOnRegionLoad, MaxTimesToFire}` lets scripts react.
Music does not key off the mode directly (the open-world music states are per act; see `recon/wwise_script_names_4.0630.txt`).

## Photo mode (2026-11-29)

`[RE]`, not run. Entering photo mode runs `exe+c942d0` ("PhotomodeSystem::Update actor"; it pushes a pause reason on `GameAudioStateSystem` with `exe+2ea280`, adds a
`PhotoModeUpdaterComponent` (type `exe+70917c0`) to the hero and sends **`PhotomodeActivateEvent`** (`0x54c6ff04`, handled by `PedestrianSystem`); leaving runs `exe+c95d30` (pops
the pause reason with `exe+2eaff0`, sends **`PhotomodeDeactivateEvent`** `0x4efb1d7f`). A time-of-day mod that should freeze while photo mode is open can watch those two events.
Selfie mode has its own pair (`PhotomodeSelfieActivateEvent` / `...DeactivateEvent`), saving sends `PhotomodeSaveEvent`, the photo lights send `PhotoModeLightEnabledEvent
{LightIndex, EnableState}`. Everything photo mode offers is data in `configs/system/system_PhotomodeConfigGame.config` (type `PhotomodeSystemConfig`, 0x1ba8 bytes): the cameras
(`FreeMove`, `OrbitCam`, `FirstPerson`, `Cameras`), `SelfieMode` / `SelfieModePeter` / `SelfieModeMJ` / `SelfieModeMiles`, `LookSwapsPerModel`, `EyeMode`, `StickerMode`,
`LightSettings`, `LightDefaults`, **`Frames[]`** and **`Filters[]`** (the photo filter list), `DofRangeNear`, `SavePauseTime`. A lighting or time-of-day slider in photo mode would be
an extra entry in that config's UI data or a mod-side overlay; the config has no time-of-day field `[I]`.

## Reflections and city lights are baked per lighting condition (2026-11-29)

`[RE]` from the reflected types, not run. The game bakes its indirect light offline for five **`LightingConditions`** {kDay, kOvercast, kSunset, kNight, kBlackout}: the capture jobs
`EnvProbeJob {ProbeZones[], Zones[], Atmosphere, LightingCondition, CaptureDirectOnly, UpdateProbeProxy}` (reflection probes) and `LightGridCaptureInfo2 {GridInfo[], Zones[],
Atmosphere, LightingCondition, BounceCount, HighQualityCapture}` (the light grid) are tool-side records, and zones carry one atmosphere and one `.levellight` per condition
(`LightingConditionAtmosphere {Atmosphere, LightingCondition}`, `LightingConditionLL {File, LightingCondition}`, `LightingConditionEngineItem`). Consequences `[I]`: reflection probes
and bounce light **do not re-capture when the sky changes**; they switch between the five baked sets with the lighting condition, so a custom sky keeps the nearest condition's
reflections. Live parts are SSR (`AtmosphereDef.SSRSettings {Enabled, Strength, RayTracingDistance}`), the ray-traced reflections setting, the sky cube map
(`SkySettings.SkyBoxCubeMap`), `EnvLighting.FillLightCubeMap` and `Ocean.ReflectionMap`. **City light colours** (windows, street lamps, neon) are not an atmosphere field: they come
from the per-condition `.levellight` assets (`levellight` is its own asset type) and the emissive materials; the atmosphere only scales VFX light (`EnvLighting.VFXLightMultiplier`),
the light grid (`LightGridIntensity`, `LightGridSkyMultiplier`) and the key light material (`KeylightMaterialScale`).
