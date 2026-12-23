# Surface, Wetness & Blood Lock

An addon for [Kerosene](https://kerosene.gg): GTA VI, Xbox Series build 1.0.2.1, story mode, offline only.

A small addon for Lucia and Jason. Keep them soaked and dripping water. Put sweat or dirt on them and keep it there.
Keep fresh blood on them. Clean everything off with one press.

## What it does

- **Lock Wetness** keeps the player ped soaked. Wetness is set every frame, so the ped does not dry out.
  **Wetness Height** sets how high the wet look goes: 0.0 is the feet, 1.0 the torso, 2.0 the whole body.
- **Water dripping**: while Lock Wetness is on, the ped drips water like after a swim in a pool.
  **Water Dripping** (On/Off) turns this off. **Drip Time** sets how long it lasts: 0 = no dripping,
  15 (the middle) = a short drip like the game, 30 (the top) = it never stops and the row reads "Drip Time (Forever)".
  To drip again after the time ends, turn Water Dripping off and on.
- **Lock Sweat / Dirt** keeps the sweat and dirt you put on. It does not add sweat or dirt by itself.
  Press **Apply Sweat** and/or **Apply Dirt** first, then turn this on to keep them on you.
- **Apply Dirt** puts the game's dirt/mud look on the ped: maximum outfit dirt and the dirt/mud damage pack.
- **Apply Sweat** sets sweat to maximum.
- **Wet-to-Sand Clumping**: when the ped is wet (in water, in rain, or Lock Wetness on) and stands on sand,
  the dirt and sweat look is applied so sand sticks to the skin.
- **Lock Blood Decals** re-applies the game's fresh blood injury packs every frame, so blood (also blood from
  carrying a bleeding ped) stays on the body and does not fade or wash away.
- **Apply Fresh Blood** applies the game's fresh blood injury packs once.
- **Rinse All Clean** clears wetness, water dripping, environmental dirt, ground dirt, outfit dirt, sweat and blood.
  It also clears what Apply Sweat and Apply Dirt put on, so Lock Sweat / Dirt keeps nothing until you press them again.
  Active locks apply again on the next tick.
- **Save Config (.ini)** writes all settings to `SurfaceBloodLock.ini` next to the `.asi`.
  Settings also save by themselves when you change them.

Kerosene's **Turn Everything Off** switches the locks and water dripping off.

## Menu

The addon page is **Addons > Surface, Wetness & Blood Lock** in Kerosene.

**Surface**

- Lock Wetness (On/Off)
- Wetness Height (0.00 to 2.00)
- Water Dripping (On/Off)
- Drip Time (0 to 30 s, step 1)

**Dirt & Sweat**

- Lock Sweat / Dirt (On/Off)
- Wet-to-Sand Clumping (On/Off)
- Apply Dirt
- Apply Sweat

**Blood**

- Lock Blood Decals (On/Off)
- Apply Fresh Blood

**Actions**

- Rinse All Clean
- Save Config (.ini)

## You need

- Kerosene with its ViceHook: https://kerosene.gg. Built with the Kerosene addon API 1.3 header (Kerosene 0.13.5 or newer).
- Game build 1.0.2.1 (Xbox Series). Tested under Vodka.

## Install

1. Close the game.
2. Copy `SurfaceBloodLock.asi` (from Releases, or from `build\Release` after a build) into your mods folder,
   the one that has `Kerosene.asi` in it.
3. Start the game and open Kerosene's menu: Addons > Surface, Wetness & Blood Lock.

On first run the addon makes `SurfaceBloodLock.ini` next to `SurfaceBloodLock.asi`.

### Updating

Copy the new `SurfaceBloodLock.asi` over the old one. Your `SurfaceBloodLock.ini` stays.

## Settings file

`SurfaceBloodLock.ini` sits next to the `.asi`. The addon writes it when you change a setting or press Save Config (.ini).

| Key | Menu row | Values |
| --- | --- | --- |
| `LockWetness` | Lock Wetness | 0 or 1 |
| `WetnessHeight` | Wetness Height | 0.00 to 2.00 |
| `DripEnabled` | Water Dripping | 1 = on, 0 = off |
| `DripTime` | Drip Time | seconds, 0 to 30; 30 = forever |
| `LockSandDirt` | Lock Sweat / Dirt | 0 or 1 (the key keeps its old name) |
| `WetSandClumping` | Wet-to-Sand Clumping | 0 or 1 |
| `LockBlood` | Lock Blood Decals | 0 or 1 |

What Apply Sweat and Apply Dirt put on is not saved. After the game starts, press Apply Sweat and/or Apply Dirt
again if you want Lock Sweat / Dirt to keep them on.

## How it works

Nothing in the game's files is changed. The addon calls the game's own natives from Kerosene's tick and uses the
game's own effects.

- **Wetness**: `SET_PED_WETNESS_ENABLED_THIS_FRAME`, `SET_PED_WETNESS_HEIGHT` and `_SET_PED_WETNESS_AMOUNT` at 1.0 every frame.
- **Water dripping**: the game's own `ped_water_drips` particle effect (0xB5E4E859) from the `core` particle asset
  (0xC27BFEA1). It is started on the player ped with `START_PARTICLE_FX_LOOPED_ON_ENTITY` and removed when the time ends.
- **Dirt**: `_SET_OUTFIT_DIRT_LEVEL` at 1.0, the dirt/mud damage pack (0xBD2F3424, the one the Thrillbilly Mud Club
  script uses) and `_SET_PED_DAMAGE_CLEANLINESS` at 0 (poor).
- **Sweat**: `SET_PED_SWEAT` at 100.
- **Blood**: the four injury damage packs the game's scripts use on a wounded ped: 0xFA2CAD42, 0xECDB5427,
  0x8974AC5B and 0x34299488.
- **Wet-to-Sand Clumping**: every 0.4 s a ground raycast (`_GET_GROUND_Z_AND_MATERIAL_FOR_3D_COORD`) reads the
  material under the ped. If the material is sand and the ped is wet, dirt and sweat are re-applied every frame.
  Each new material hash is written to `ViceHook.log`.
- **Rinse All Clean**: the game's own clean steps, plus the outfit dirt reset to 0, the persistent-character dirt
  reset, the clean pack (0x4FD8E7BF) and cleanliness set to good.

## Problems

Check `mods\ViceHook.log`. Lines to look for:

- `SurfaceBloodLock ready: ...` - the addon loaded, and which optional natives the game binds.
- `Apply Dirt: applied; Lock Sweat / Dirt will keep it on` and `Apply Sweat: applied; Lock Sweat / Dirt will keep it on`.
- `Water drip: started (effect 0xB5E4E859, timer)` and `Water drip: stopped`.
- `Water drip: effect did not start yet ...` - the drip effect did not start. The addon keeps trying.
- `ground material under the player: 0x........ (sand: yes/no)` - the material under the ped for Wet-to-Sand Clumping.

Send `mods\ViceHook.log`, and say which layer you use and which Kerosene version.

## Remove

Delete `SurfaceBloodLock.asi` and `SurfaceBloodLock.ini` from your mods folder. Nothing in the game's files was
changed, so your saves keep working.

## Build

Windows, Visual Studio 2022 with "Desktop development with C++" and CMake 3.20 or newer. The Kerosene addon header
and the ViceHook import library (ViceHook SDK 0.29.2) are in `third_party`.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The result is `build/Release/SurfaceBloodLock.asi`.

## Disclaimer

A fan project, not affiliated with Rockstar Games or Take-Two. No game files are included.
