# Doom 3 Remaster features

Every feature here is off by default: with the default cvars the game plays and looks like the
original release. Nothing in this repository contains id Software game data; tools that derive
files from the game work on your own copy and write into a separate folder that is for your
own use only.

## Gore (`g_gore`)

Brutal-style gore built only from the blood the game data already defines for each monster
(`mtr_splat_<surface>` decals and `smoke_wound_<surface>` particles in the entityDefs), so it
looks like the stock blood and never appears on things that don't bleed (bots, metal).

| cvar | default | meaning |
|---|---|---|
| `g_gore` | 0 | 0 = original, 1 = brutal, 2 = extreme (twice the blood) |
| `g_goreSprayCount` | 10 | blood drops thrown per hit (times `g_gore`) |
| `g_goreSpraySpeed` | 360 | launch speed of the drops |
| `g_goreSplatSize` | 20 | average splat size |
| `g_goreWoundBleedTime` | 12 | seconds a wound keeps dripping (0 = off) |
| `g_goreWallRuns` | 0.5 | chance that blood on a wall runs down it |
| `g_goreCeilingDrips` | 0.4 | chance that blood on a ceiling drips from it |
| `g_goreGibScale` | 4 | how much more blood a gibbing throws |
| `g_goreMaxDrops` | 512 | drops in flight at most |
| `g_goreMaxDecalsPerFrame` | 32 | decal projections per frame at most (CPU cost) |
| `g_goreDripParticle` | "" | particle shown at drips (empty = the monster's wound particle) |

What happens with `g_gore 1`: every hit sprays ballistic blood drops along the shot, back at
the shooter and upwards; they splat where they land. Splats on walls can run down the wall as
streaks and drip off ledges; splats on ceilings drip onto the floor below. Wounds keep pumping
the stock wound particle and drip from the moving body for a while. Gibbing throws a large
burst and leaves a pool. Everything is a client side visual: it uses its own random
generator, is not saved in savegames and is cleared on map change. `g_bloodEffects 0` turns it
off as well.

Cost: one trace per drop per frame and up to `g_goreMaxDecalsPerFrame` decal projections per
frame while blood is flying; nothing with `g_gore 0`.

## Shotgun (`g_shotgunDamageScale`, `g_shotgunSpreadScale`)

The stock shotgun fires 13 weak pellets in a wide cone. Both cvars default to 1 (original);
the d3remaster mod's `remaster.cfg` sets damage 2.5x and spread 0.65x. They apply to
`weapon_shotgun` and Resurrection of Evil's `weapon_shotgun_double`. Server side in multiplayer.

## Survival tuning

| cvar | default | d3remaster | meaning |
|---|---|---|---|
| `g_clipSizeScale` | 1 | 0.6667 | clip (and low ammo warning) sizes; clips stay at least 1 (pistol 12 -> 8, shotgun 8 -> 5, machinegun 60 -> 40) |
| `g_flashlightConeScale` | 1 | 0.7 | width of the flashlight beam; range and brightness unchanged |
| `g_ambientLightScale` | 1 | 0.65 | brightness of ambient (fill) lights, so shadows are darker |

Clip and flashlight changes apply when the weapon is selected again; ambient lights when they
change or the map loads.

## PBR materials (`r_pbr`)

Two new material keywords give surfaces physically based reflectance data for the reflection
passes (SSR / reflection probes from `r_postProcess`, ray traced reflections from
`r_rayTracing`). Direct lighting keeps the original diffuse / specular maps.

```
textures/base_wall/panel1
{
	pbrMap textures/base_wall/panel1_d_orm.tga	// R = AO, G = roughness, B = metalness (glTF ORM)
	pbrParms -1 -1									// optional constants overriding the map (-1 = map)
	...
}
```

The ORM map uses the texture coordinates of the material's diffuse stage.

| cvar | default | meaning |
|---|---|---|
| `r_pbr` | 0 | 0 = reflectivity from specular maps (original), 1 = use pbrMap / pbrParms |
| `r_pbrMaxRoughness` | 0.7 | rougher surfaces don't reflect (saves rays) |

With `r_pbr 0` no ORM image is loaded. Turning it on in game loads the maps on first use.

## The d3remaster mod folder

The remaster is a mod folder, `d3remaster`, that runs on top of `base`. `mods/d3remaster` in
this repository holds only our own content (new materials, meshes, art, level rework patches,
MegaTexture build lists); `d3remaster.py` merges it with the files it generates from the
player's copy into `<game dir>/d3remaster`. See `mods/d3remaster/README.md` for the layout.

## Texture upscaling and PBR generation (`tools/remaster/d3remaster.py`)

Generates the remaster data from your own installation:

```
py -3 -m pip install numpy pillow
py -3 tools/remaster/d3remaster.py --game "C:/Games/Doom 3/base"
dhewm3 +set fs_game d3remaster        (or pick "Doom 3 Remastered" in the launcher)
```

* Upscales every texture under `textures/`, `models/` and `particles/` (guis and fonts stay
  pixel exact) by 2x by default: Lanczos, a light unsharp mask and a little synthesized fine
  detail that follows the local contrast of the original. `--ai-upscaler` blends in the result
  of Real-ESRGAN ncnn-vulkan if you have it (`--ai-blend`, default 0.5). Normal maps are
  resampled as vectors, get fine detail from the colour map and are renormalized.
* Writes an ORM map next to every lit material's colour map and a copy of every material file
  with `pbrMap` (or `pbrParms` where there is no colour map) added. The material class comes
  from surfaceparms or the path; `d3remaster_report.csv` lists the class chosen for each.
* `remaster.cfg` sets `r_pbr 1`, `g_gore 1`, the shotgun buff and `image_usePrecompressedTextures 0` (otherwise the game's own
  .dds copies would be used instead of the upscaled textures).

Run it again with `--force` to regenerate; `--scale 4` for a stronger upscale, `--no-upscale`
for PBR data only. For Resurrection of Evil pass `--game base --game d3xp`.

The output folder is derived from copyrighted game data: keep it for yourself.
