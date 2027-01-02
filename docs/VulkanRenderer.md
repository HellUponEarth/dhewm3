<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# The new Vulkan renderer

dhewm3's renderer is a GPU-driven Vulkan pipeline. It was built next to the old OpenGL renderer over
12 stages and replaced it in stage 12, which deleted the OpenGL renderer. The full plan (one frame of 15
passes plus an async compute branch) is in the project's "New renderer: staged plan".

## Requirements

* A GPU with hardware ray tracing and mesh shaders: NVIDIA RTX 20 series, AMD RX 6000 series, Intel Arc
  or newer, with a Vulkan 1.3 driver.
* Nothing extra at build time: the Vulkan headers (`neo/libs/vulkan`, Apache-2.0) and NVRHI
  (`neo/libs/nvrhi`, MIT) are in the source tree, and SDL loads the Vulkan loader at runtime.
* SDL2 or SDL3. The engine executable and NVRHI are compiled as C++17; the game DLLs are unchanged.
  The dedicated server has no renderer and is built without Vulkan.
* If the GPU or driver can't run the renderer, the engine stops with a message that names the requirements
  (there is no OpenGL fallback any more).

## Using it

| Cvar | Default | Meaning |
| --- | --- | --- |
| `r_vkValidation` | `0` | Khronos validation layer plus NVRHI's validation (slow, for development). |
| `r_vkDevice` | `-1` | Index of the Vulkan device to use, `-1` picks the best one. |
| `r_vkAsyncCompute` | `1` | Run async passes on a compute-only queue so they overlap graphics work (`vid_restart`). |
| `r_vkCopyQueue` | `1` | Copy new meshes and streamed textures with the card's copy-only queue while it goes on drawing (`vid_restart`). The device line of the log says whether there is one; a card without one copies between two pieces of drawing, as with 0. Meshes of the next rooms (`r_vkMeshCopyKB`) are not waited for until the next view, so their ray tracing structures come one frame later. Sub images, video frames and textures that the card compresses itself stay on the graphics queue. Saves graphics card time only, the processor's share of a copy stays, plus one or two submissions in a frame that copies something. |
| `r_vkParallelRecording` | `1` | Record the frame's passes on the job system's worker threads (needs `com_jobs 1`). |
| `r_vkDynamicResolution` | `1` | Lower the 3D render resolution when the GPU misses `r_vkDynResTargetMs`. |
| `r_vkDynResTargetMs` | `0` | GPU frame time to hold; `0` = the display refresh (`r_displayRefresh`, 60 Hz when unset). |
| `r_vkDynResMin` / `r_vkDynResMax` | `0.75` / `1` | Range of the dynamic resolution scale per axis. The scaler waits for frames at a new scale before it changes again and has a dead band (down above the target, up below 80% of it). |
| `r_vkSceneVertexMB` / `r_vkSceneIndexMB` | `256` / `96` | Starting size of the GPU scene's static geometry pools (`vid_restart`). They grow when needed, see `r_vkSceneMaxMB`. |
| `r_vkStreamAnimated` | `1` | Geometry of animated models (md5 monsters) that changed in the last two frames is streamed (one copy per block and view, no meshlets) instead of being copied into the static pools with a new trace-optimised BLAS every frame. Its BLAS is refit (see `r_vkBlasRefit`). 0 = the old path (33 animated zombies: 174 static BLAS builds a frame, 26.5 ms GPU). |
| `r_vkBlasRefit` / `r_vkBlasRefitRebuild` | `1` / `30` | Each animated entity surface keeps one BLAS per frame slot and refits it to the new pose; a full rebuild after 30 refits or when the topology changes. `r_vkShowBlas` prints the refit counts. 0 = a fast build per surface every frame. |
| `r_vkBlasBatch` | `1` | One barrier for all BLAS builds and refits of a view, so the GPU runs them side by side. 0 = a barrier in front of every build, which makes the GPU run them one after another. The first full rebuild of each animated BLAS is also spread over `r_vkBlasRefitRebuild` frames, so a crowd does not rebuild in one frame. |
| `r_skipUnchangedPose` | `1` | An update of an animated entity with the same joints and parms as the last one keeps its skinned snapshot, so a corpse at rest stops being skinned (and its BLAS refit) every frame. A new overlay (blood on the body) forces the next update through. A kept snapshot of an entity the game still updates stays on the streamed animated path (not the static pools, LOD or meshlet culling) and reuses its BLAS without a refit; resting corpses vanished on the static path in build 1224b. 0 = skin again on every update, as before. |
| `r_vkParticleStopAtHit` | `1` | With particle collisions on, a particle of a stage whose material has the `particleStopAtHit` keyword (the remaster's blood drops and spray) vanishes at its first hit instead of bouncing back up head first. Not `noImpact`: stock sparks, blood sprays and debris use that and keep bouncing. 0 = it bounces like other particles. |
| `r_vkSceneMeshletMB` | `160` | Size of the meshlet pools of static geometry (`vid_restart`). |
| `r_vkMaxClusters` | `1048576` | Clusters the visibility buffer can draw per frame, per list (opaque, alpha tested). |
| `r_vkOcclusionCulling` | `1` | Two phase HZB occlusion culling; `0` draws everything in the frustum (for comparisons). |
| `r_vkShowVisBuffer` | `0` | Show the visibility buffer: `1` clusters, `2` triangles, `3` instances. |
| `r_vkVRCS` | `1` | Variable rate compute shading of the material pass; `0` shades every pixel. |
| `r_vkVRCSContrast` | `0.03` | Relative difference between neighbors, times the tile's brightness on the screen, below which VRCS halves the rate along that axis (with `r_vkVRCSSharp 0`: luminance of the albedo). |
| `r_vkVRCSSharp` | `1` | VRCS keeps the detail of dark walls, metal, bumps and screens, and half shadows get their rays per pixel. `0` = coarser and faster, but textures blur in blinking squares and soft shadows are grainy. |
| `r_vkVRCSMotion` / `r_vkVRCSDark` | `12` / `0.02` | Pixels of motion per frame above which, and average luminance below which, a tile shades 2x2. |
| `r_vkShowGBuffer` | `0` | Show the G-buffer: `1` albedo, `2` normal, `3` specular, `4` roughness / metalness / occlusion, `5` emissive, `6` motion, `7` VRCS rates. |
| `r_vkDecalDepthTolerance` / `r_vkDecalDepthScale` | `0.5` / `0.002` | How far (world units, plus a fraction of the distance) a decal may be off the surface below it. |
| `r_vkDecalJoin` | `1` | Overlapping wet decals (lit decal materials with a `pbrParms` roughness up to 0.35, like blood) merge into one layer; `0` stacks them like other decals. |
| `r_vkDecalJoinDeepen` | `0.3` | How much darker joined blood gets at most where many splats overlap; thin spots fill up too. `0` = off. Not for `decalTransmittance` materials. |
| `r_vkLiquidMinLight` | `0.22` | Part of the surface's color that the deepest `decalTransmittance` pool (blood) still lets through in its brightest channel; higher is a brighter red, `0` gets black where splats pile up. |
| `r_vkLiquidBody` | `0.28` | Brightness of blood's own dark red, on stains and on the 3D blood. Higher is a brighter red; `0` = a clear liquid that only tints the surface below, which looks colorless on dark floors. |
| `r_vkLiquidGloss` | `0.12` | Share of the light such liquids (stains and the 3D blood) reflect when looked at straight on. `0` = the material's specular map (real blood: 0.022, hardly visible). A material whose specular stage is `_white` with an `rgb` asks for more with that value (the level blood: 0.35). |
| `r_vkLiquidDepth` | `1.6` | How strongly the thickness of such liquids darkens the surface below; `1` = as measured. |
| `r_decalMaxOverlap` | `8` | Wet decals that may lie on one spot of the world: a new one removes the oldest one it covers past this many. `0` = no limit. Needs `r_vkDecalJoin`, except for `decalTransmittance` materials. |
| `r_decalVolumes` | `1` | Bullet holes and blood as boxes that the card sorts into blocks of the view, see [Decal volumes](#decal-volumes-r_decalvolumes-1). `0` = pieces cut from the meshes, as before; then none of the new passes run. |
| `r_decalVolumesMax` | `16384` | Decals kept at once, 128 bytes each. When it is full, far away ones that are out of sight go first. |
| `r_decalVolumesPerBody` | `256` | Stains one body can have; the oldest go first. |
| `r_decalVolumesPerBlock` | `64` | Decals per block of the view, the newest are kept. Lower bounds the cost of the worst pixel, higher leaves no gaps in piles of blood. |
| `r_decalVolumesAngleFade` | `0.25` | Decals fade out on surfaces that turn away from them by more than this cosine. |
| `r_decalVolumesRays` | `1` | Decals show in reflections and tint the bounce light. |
| `r_decalLevelRays` | `1` | With it: the level's own blood and stains are in the rays too, so that a bloody wall throws red light. `0` = only the decals of fights, as before. F10 menu. |
| `r_decalRayLimit` | `48` | With it: decals a 64 unit cube of the level has for the rays, the newest are kept. |
| `r_decalLevelIds` | `1` | With `r_decalVolumes`: the level's own decals go through one byte per pixel and layer; `0` = blended meshes. |
| `r_decalShapes` | `1` | Level decals that the mapper stretched use the version of their picture with the right proportions (see "The level's own decals"). Read when a level is loaded. `0` = always the original. |
| `r_vkShowDecalBlocks` | `0` | Debug view: `1` decals per block, `2` the level's decals by number. |
| `r_vkRayTracing` | `1` | Build the ray tracing world (BLASes, per frame TLAS); `0` turns every ray traced effect off. |
| `r_vkLighting` | `1` | Deferred lighting; `0` shows the unlit preview of stages 1 to 4. |
| `r_vkShadows` | `1` | Ray traced shadows of every shadow casting light. |
| `r_vkShadowSoftness` | `4` | How soft shadows are. With `r_vkLampSizes` 1 it scales the size of every lamp (4 = as set by `r_vkLampScale`, 8 = twice as soft), else it is the light radius in world units; `0` = Doom 3's hard shadows. |
| `r_vkShadowRays` | `3` | Most shadow rays per pixel in the deferred light pass. Where more shadowed lights overlap, the brightest keep their ray and the others take turns at random (a little noise, averaged by TAA). `0` traces one ray for every light. |
| `r_vkLightChoice` | `1` | Without path tracing: which lights get those rays. Every 8x8 pixel tile remembers up to 128 lights in view, and which share of each light's rays got through. The rays go to the lights whose shadow is in question in that pixel, the others take the remembered share, and one ray at random corrects the memory. Same picture, less noise and fewer rays where many lamps overlap, 13 MB at 1080p. `0` = the brightest lights, as before: its own pipeline, nothing of this runs. Needs `r_vkShadowMemory`. |
| `r_vkLightChoiceNoise` | `0.05` | A light whose shadow could change a pixel by less than this share has no ray of its own there. Higher saves rays, `0` traces while there are rays left. |
| `r_vkShadowBias` / `r_vkShadowBiasScale` | `0.25` / `0.001` | How far (world units, plus a fraction of the view distance) a shadow ray starts off its surface. |
| `r_vkSSDO` | `1` | Screen space directional occlusion: contact shadows of every light (half resolution). |
| `r_vkSSDORadius` / `r_vkSSDOStrength` | `12` / `0.7` | SSDO sample radius in world units, and how much it darkens light from occluded directions. |
| `r_vkSSAO` | `1` | Ground truth ambient occlusion (horizon based, half resolution) of the GI bounce and Doom 3's ambient lights. Replaces SSDO's visibility for the bounce light while on. |
| `r_vkSSAORadius` / `r_vkSSAOStrength` | `32` / `1` | SSAO search radius in world units; strength (0 none, 1 full). |
| `r_vkSSAOMultiBounce` / `r_vkSSAOMaxPixels` | `1` / `96` | Albedo based multi bounce fit (bright surfaces lose less light); longest search on screen in render pixels. |
| `r_vkRTAO` | `0` | Ambient occlusion with rays instead of the search on the screen, so it also knows what is off screen or behind something. Same light, same radius, strength and multi bounce as `r_vkSSAO`. Without ray tracing the setting falls back to `r_vkSSAO`. |
| `r_vkRTAORays` / `r_vkRTAOFrames` | `2` / `16` | Rays per half resolution pixel and frame (1 to 16); most frames averaged (1 = none but this one). |
| `r_vkMaxLights` / `r_vkLightsPerTile` | `1024` / `128` | Most light stages per view, and per 16x16 pixel tile. |
| `r_vkVRCSLighting` | `1` | The lighting pass uses the material pass's VRCS rates (with `r_vkVRCS`). |
| `r_vkShowLighting` | `0` | Instead of the lit image: `1` the SSDO visibility, `2` the ambient occlusion, `3` the bounce light alone, on white surfaces at full strength. |
| `r_vkTranslucentLighting` | `1` | Light translucent surfaces (glass, liquids) with forward interaction passes. |
| `r_vkTranslucentShadows` | `1` | Ray traced shadows on lit translucent surfaces; `0` leaves them unshadowed like the old renderer. |
| `r_vkTranslucentBounce` | `1` | See-through surfaces that lamps light (plastic, tinted panes, tanks) also get the bounce light; `0` = their lamps only. Needs `r_vkGI` and `r_vkRayTracing`. |
| `r_vkTranslucentReflections` | `1` | Those surfaces mirror the room where their material has a specular map, one ray per pixel; `0` = no mirror image. Needs `r_vkTranslucentBounce`. |
| `r_vkGI` | `1` | Ray traced global illumination: irradiance volumes, world radiance cache, per pixel final gather. |
| `r_vkGIIntensity` | `0.1` | Scale of the indirect diffuse light (`1` = full physical bounce, brighter than Doom 3's levels were lit for). |
| `r_vkGIMode` | `2` | How the bounce light is gathered: `2` fast: one ray per 4x4 pixels, better aimed, the depth buffer first; `1` finer and slower: screen probes (Lumen style); `0` one ray per gather pixel as before. Can be switched while playing. A saved `1` from before the fast one was the default becomes `2` once (`r_vkLookVersion` 8). |
| `r_vkGIColorBoost` | `0.5` | How much more light dark surfaces throw on their surroundings, and take up, in their own color. id painted the walls so dark that a bounce kept a few percent of the light. `0` = as dark as they are painted (the former look), `0.5` = like their display color, `1` = like the brightest paint. Mirror images don't change. F10 menu. |
| `r_vkGIFlashlight` | `12` | Strength of the light that what the flashlight hits throws on its surroundings; `1` = like the light of every lamp, `0` = none (the former look: the player's own body blocked it). F10 menu. |
| `r_vkGIFlashlightColor` | `3` | How much more of its bounce light the flashlight gets from surfaces of a strong color (blood, a red pipe) than `r_vkGIFlashlight` says; white and grey ones give less, or they would drown it. `1` = the same from every color, as before. F10 menu. |
| `r_vkGIContact` | `1` | With `r_vkGIMode 1` and `2`, the bounce light in corners and at the foot of objects: `0` darkened by the ambient occlusion, `1` as the rays see it, closer to the reference and free, `2` with `r_vkGIMode 1` also short rays that look for what is close to each pixel (slower, see "Screen probes"). |
| `r_vkGlowLight` | `1` | Glowing materials light the room by themselves, in the bounce light and with path tracing. `0` = only light entities do, for levels that have one at every lamp; the lamps still look lit, also in mirrors. |
| `r_vkGILateTextures` | `1` | Bounce light rays read the textures of what they hit only where the radiance cache has no fresh light (same picture). `0` = at every hit. |
| `r_vkGIQuality` | `2` | Mode 1: `0` a probe per 24 pixels, `1` 16 pixels with fewer extra probes, `2` 16 pixels, `3` 10 pixels. Also the roughness limit of ray traced reflections (0.2 / 0.3 / 0.4 / 0.5) and, at `0`, half the cache updates. The launcher's GI slider sets it. |
| `r_vkGIProbeReach` | `768` | Mode 1: length of the probes' rays; the irradiance volumes answer for what is further away. |
| `r_vkGIScreenTrace` / `r_vkGIImportance` / `r_vkGIProbeFilter` / `r_vkGIProbeFrames` | `1` / `1` / `1` / `8` | Mode 1: depth buffer before the ray tracing world, more rays towards last frame's light, neighboring probes share rays, most frames a probe averages. |
| `r_vkGIReact` / `r_vkGIRelocate` | `1` / `1` | Mode 1: update bounce light at once near lights that change; volume probes in or at a wall step aside. |
| `r_vkGIWorld` / `r_vkGIWorldDistance` | `1` / `1024` | Mode 1: keep surroundings the camera doesn't see in the ray tracing world, so bounce light doesn't change when you turn, and how far. |
| `r_vkGIMonsters` / `r_vkGIMonsterDistance` / `r_vkGIMonsterMax` | `1` / `512` / `12` | Monsters, people and other animated models outside the screen block and reflect the bounce light too: how far from the view, and how many at most (the nearest first). Each one is posed 15 to 30 times a second. `0` = only the ones on screen. |
| `r_vkGIRayShare` / `r_vkGIVolumeShare` | `2` / `2` | Mode 1: a screen probe traces every 2nd direction per frame, half of a cascade's volume probes update at its turn; the rest is kept from the frames before. `1` = all, `4` = a quarter. New probes and places near changing lights always trace fully. |
| `r_vkGICompact` | `1` | Mode 1: rays the depth buffer couldn't answer go on a list and only those are traced (16 MB at 1080p). |
| `r_vkReflFast` | `1` | With `r_vkReflLumen`: roughness limit 0.15 / 0.25 / 0.3 / 0.4 by quality, no world rays for surfaces reflecting less than 3.8%. |
| `r_vkGIAuto` / `r_vkGIAutoMs` | `1` / `16.6` | Mode 1: a quarter of the rays, then lower limits too, while the GPU frame takes over 90% of the target; back below 70%. Off during benchmark captures, which need equal work. |
| `r_vkGIReference` | `0` | Brute force bounce light that converges while the camera stands still (ground truth, very slow, not saved). |
| `r_vkShowGI` | `0` | `1` bounce light alone, `2` screen probes, `3` what they see, `4` cache cells, `5` ray lengths, `6` ray ends (red screen, green world), `7` averaged frames. |
| `r_vkReflLumen` | `1` | With mode 1: sharper, steadier ray traced reflections; rough surfaces reflect the probes' light. |
| `r_vkGIAsync` | `1` | Run the GI world passes and the fog on the async compute queue (with `r_vkAsyncCompute`). |
| `r_vkGIResolution` | `2` | Pixels per final gather ray in x and y (`1` full resolution, `2` a quarter of the rays, `4` a sixteenth). |
| `r_vkGIRayLength` | `2048` | Length of the final gather rays (world units). |
| `r_vkGIDenoise` / `r_vkGITemporal` / `r_vkGIMaxFrames` | `1` / `1` / `16` | Bilateral blur of the gather, temporal accumulation, and the most frames it averages. |
| `r_vkGIProbeCascades` / `r_vkGIProbeSpacing` / `r_vkGIProbeRays` | `4` / `64` / `64` | Irradiance volume cascades of 16x16x16 probes around the camera, probe spacing of the finest cascade (doubles per cascade), rays per probe update. One cascade is updated per frame. |
| `r_vkGIProbeHysteresis` | `0.97` | Share of a probe's old irradiance kept per update. |
| `r_vkGICacheEntries` / `r_vkGICacheRequests` | `262144` / `32768` | World radiance cache size (64 bytes an entry) and the most entries shaded per frame. |
| `r_vkGICacheCell` / `r_vkGICacheReshade` / `r_vkGICacheLights` | `10` / `8` / `4` | Cache cell size near the camera (grows with distance), frames an entry is reused, lights with shadow rays per entry. |
| `r_vkGIBounce` | `1` | Scale of the further bounces (`0` = one bounce). |
| `r_vkGIGridCell` / `r_vkGIGridCascades` / `r_vkGIGridLights` | `128` / `6` / `32` | World light grid: cell size of the finest cascade, cascades of 16x16x16 cells, most lights per cell. |
| `r_vkVolumetricFog` | `1` | Froxel volumetric fog lit by the Doom 3 lights (ray traced shadows) and the irradiance volumes. |
| `r_vkFogDensity` / `r_vkFogAnisotropy` / `r_vkFogDistance` | `0.00002` / `0.3` / `4096` | Fog extinction per world unit (0.0002 greys out the dark), Henyey-Greenstein g, far end of the fog volume. |
| `r_vkFanShafts` | `0.3` | Strength of the light shafts below turning fans (`spin`, `light` and `shafts` in `wallpanels/*.txt`, see `WallPanels.h`), `0` = none. Independent of `r_vkFogDensity`, needs `r_vkVolumetricFog 1`. |
| `r_vkMarsSky` | `1` | The real sky over Mars, see "The sky of Mars"; `0` = id's pictures, nothing of it runs. |
| `r_vkRoomTemperature` | `1` | Rooms have a temperature: frost in freezing ones (`r_vkFrost`), shimmering air in hot ones (`r_vkHeatShimmer`), see [RoomTemperature.md](RoomTemperature.md); `0` = none of it runs. |
| `r_vkMarsStorm` / `r_vkMarsDust` | `-1` / `1` | Storms: below 0 = one every four minutes of level time, 0 = never, up to 1 = always, that strong. Thickness of the dust in the open air (`0` = none). |
| `r_vkMarsSun` / `r_vkMarsSkyLight` | `1` / `1` | Brightness of the sun (`0` = no such light) and of the sky as rays see it: bounce light through windows, reflections. |
| `r_vkFogGridWidth` / `r_vkFogGridHeight` / `r_vkFogSlices` | `160` / `90` / `64` | Froxel grid (depth slices are exponential from 8 units to `r_vkFogDistance`). |
| `r_vkFogShadowedLights` / `r_vkFogAmbient` / `r_vkFogTemporal` | `4` / `1` / `0.9` | Lights with shadow rays per froxel, scale of the volumes' light in the fog, share of last frame's froxels kept. |
| `r_vkFogPickLight` | `1` | One shadow ray per froxel, to a lamp drawn by its share of the light there, instead of one for each of `r_vkFogShadowedLights`; counts all lamps of a place, not only the first four. `0` = one each. |
| `r_vkFogSkipHidden` / `r_vkFogInterleave` | `1` / `1` | Don't light fog behind walls; light half of the fog in every frame, the halves take turns. `0` = all of it in every frame, slower, same picture. |
| `r_vkParticleCollisions` | `1` | Particles bounce off the ray tracing world (opaque and alpha tested surfaces, also off screen). |
| `r_vkParticleBounce` / `r_vkParticleFriction` / `r_vkParticleMaxBounces` | `0.35` / `0.3` / `3` | Share of the speed into the surface kept (reversed), share of the speed along it lost per bounce, bounces before a particle stops where it hits. |
| `r_vkParticleSteps` / `r_vkParticleLift` / `r_vkParticleMax` | `8` / `0.5` / `65536` | Ray segments along a particle's path, how far (share of its size) a collided particle stays off the surface, most colliding particles per frame. |
| `r_vkSoftParticles` | `1` | Particles fade where they meet the opaque scene and near the camera instead of cutting hard lines (needs `r_useSoftParticles 1`). |
| `r_vkParticleLighting` / `r_vkParticleShadowedLights` / `r_vkParticleLightMin` | `1` / `4` / `0.05` | Smoke, steam and dust take the light of their place (lights with ray traced shadows plus the indirect light; needs `r_vkGI` or the fog), lights with a shadow ray per place, least light. |
| `r_vkParticleLightDetail` / `r_vkParticleLightPoints` | `2` / `8192` | Where those particles take their light: `0` = one place for a whole particle system (the former way), `1` = every particle at its own place, `2` = every corner of the particles that are large on the screen, blended across the picture. From `1` on the game's own smoke (guns, impacts) is lit as well. Most places per view; above that particles share places. |
| `r_vkEmbers` / `r_vkEmberParticles` / `r_vkEmberMax` | `1` / `4000` / `32768` | GPU embers rise from burning bodies; embers a body gives off over its burn (each born once, all alive together when the lifetime is longer than the burn; they keep rising after the body is removed); most per frame. While they are on, the game leaves out the stock burn-away particles (burn_imp.prt and similar flakes); `g_burnStockParticles 1` brings them back. |
| `r_vkEmberBurnTime` / `r_vkEmberLifetime` / `r_vkEmberRise` / `r_vkEmberScatter` / `r_vkEmberWidth` / `r_vkEmberTrail` / `r_vkEmberIntensity` | `3` / `5` / `48` / `32` / `0.15` / `0.025` / `9` | Seconds a body gives off embers after it starts to burn, seconds an ember glows, rising and sideways scatter speeds, half width of the hot core (never under about one pixel: a far ember is widened and dimmed; a soft orange-red halo about three times as wide glows around it), streak length in seconds of travel, brightness (above 1 reaches the bloom). |
| `r_vkEmberSwirl` | `1` | How much each ember's path bends into a curling arc and swirls as it rises (0 = straight paths). |
| `r_vkEmberSmoulder` | `1` | Embers also rise from a corpse the game keeps instead of burning away (`g_keepCorpses`: entity shaderParm 9 = smoulder start time, md5 bodies only), for `r_vkEmberBurnTime` seconds, then they fade; nothing dissolves. |
| `r_vkEmberLightLevel` / `r_vkEmberLightRadius` | `1.5` / `256` | Brightness and radius of the flickering red light a burning body's embers give off (ray traced shadows; 0 = none). |
| `r_vkCompressTextures` | `1` | Block compress (BC1 / BC3, on the GPU at load) the images the engine asks to have compressed (`image_useCompression 1`) but loads uncompressed (TGA, PNG, JPG); before this they stayed RGBA8 under Vulkan, 4 to 8 times larger. Images loaded afterwards only (`vid_restart`). |
| `image_cacheCompressed` | `1` | Image cache: the first load of each compressed image encodes it on the CPU (all cores, a better BC1 / BC3 encoder) and writes it with its mipmaps to `imagecache/<image>.ktx2` under the save path; later loads read that file instead of decoding the source. 0 = off, 2 = read only. The console command `buildImageCache` writes it for every image the materials and GUIs use. See *Image cache* below. |
| `image_cacheKtx2` | `1` | New cache files are `.ktx2` (packed with Zstandard, about 40% smaller). 0 = `.dds`, as before. Both kinds are always read. |
| `image_prefetch` | `1` | Level load: the I/O threads (`fs_readThreads`, see EngineCore.md) find, read and unpack the next images of the cache while the main thread uploads. 0 = one after the other. |
| `image_compressORM` | `1` | Block compress the packed PBR (ORM) maps as BC1, like specular maps. The remaster mod's ~500 ORM maps took 1.9 GB of video memory uncompressed. 0 = keep them RGBA8. |
| `r_vkVolumetricParticles` | `1` | Smoke, steam, dust and fire as live gas (see "Volumetric smoke, gas and fire"). `0` = the original sprites; no pass runs and its memory is freed. |
| `r_vkGasBudgetMs` / `r_vkGasBlocks` / `r_vkGasDistance` | `4` / `3840` / `1600` | The gas: most GPU milliseconds per frame before it lowers its own quality (0 = no limit), most blocks of 8x8x8 cells (about 34 KB of video memory each), and how far away effects become gas. |
| `r_vkGasDensity` / `r_vkGasFire` / `r_vkGasHaze` / `r_vkGasShadows` | `1` / `0.05` / `1` / `1` | Thickness of the smoke, brightness of the fire, heat distortion, smoke shadows on the level. |
| `r_vkGasHiddenRate` / `r_vkGasSolves` | `8` / `3` | Cost of moving the gas: smoke out of sight moves in every Nth step only, in longer ones (`1` = like the rest), and rounds of the pressure solve. The former, dearer way: `1` / `5`. |
| `r_vkGasHalfRate` | `1` | The gas moves in every second frame, twice as far, and the picture blends in between: about 40% less work for moving it. `0` = in every frame. |
| `r_vkGasSprites` | `1` | How much of the original smoke and fire pictures is drawn in the gas, carried by it. Smoke gets half of it, and pictures that lie flat along walls and ceilings are never drawn: the gas is there instead. `0` = gas alone, and the pass that carries them doesn't run. |
| `r_vkGasPush` | `1` | How hard the player, monsters and moving things push the gas (0 to 4, `0` = not at all). A fire or steam jet they pass leans over for about a second. |
| `r_vkGasTurbulence` / `r_vkGasBuoyancy` | `220` / `260` | How hard the gas swirls and how fast hot gas rises (units / s^2). |
| `r_vkFireEmbers` / `r_vkFireEmberBrightness` | `1` / `9` | Embers that rise from fires, never from bodies: number and brightness. |
| `r_vkQuake4Gas` | `0` | Use the volumetric gas in Quake 4 too (untested there). |
| `r_vkGasQuality` / `r_vkShowGas` | `-1` / `0` | Testing: fix the quality step (0 best to 6), print the state of the gas every N frames. |
| `r_vkSparks` | `1` | GPU sparks replace the level's continuous spark emitters (needs ray tracing). |
| `r_vkSparkInterval` / `r_vkSparkCount` / `r_vkSparkCone` / `r_vkSparkSpeed` / `r_vkSparkLife` | `3` / `40` / `14` / `1` / `1.2` | Average seconds between an emitter's bursts (each emitter varies it by up to 15%), sparks per burst, half angle of their cone, launch speed scale, longest life. |
| `r_vkSparkSize` / `r_vkSparkStreak` / `r_vkSparkIntensity` / `r_vkSparkSteps` | `0.22` / `0.025` / `9` / `8` | Half width, streak length in seconds of flight, brightness (as bright as the embers), ray segments per flight. |
| `r_vkSparkParticleIntensity` | `9` | Brightness of the game's own additive spark particles (impacts, effects the GPU sparks don't replace), so they reach the bloom; their shape is unchanged (1 = original). |
| `r_vkProjectileLightShadows` | `0` | Ray traced shadows for projectile lights (plasma bolts, rockets) that the game marks with light shaderParm 11 = 1, even though their materials say noshadows. Costs one shadow ray per lit pixel inside each such light, not yet measured. The d3remaster mod turns it on. |
| (decal materials) | | Lit decals and overlays (diffusemap/specularmap stages, sort decal + polygonOffset) are blended into the G-buffer. A decal material with `pbrParms <roughness> <metalness>` also replaces the surface's roughness under it, so wet blood can look glossy in reflections; without pbrParms the surface keeps its own. |
| `r_vkSparkFlash` / `r_vkSparkFlashRadius` / `r_vkSparkLightTime` | `0.9` / `140` / `0.18` | Brightness, radius and fade time of the flash each burst lights its surroundings with (ray traced shadows; 0 = none). |
| `r_vkSparkGlow` | `1` | Brightness of the orange light that flying sparks cast on the walls, doors and floors they pass and bounce off (ray traced shadows). `0` = none, and nothing is collected or traced for it. |
| `r_vkSparkGlowRadius` / `r_vkSparkGlowLights` | `110` / `16` | How far that light reaches (units), and the most such lights in one picture, the brightest and nearest first. |
| `r_vkSparkForks` | `2` | Finer sparks that about a third of the sparks split into in flight (`0` = none). |
| `r_vkArcs` | `1` | Forked electric arcs: at the spark bursts of panels and cables, at lightning beams of the level and where the game asks for them. See docs/ElectricArcs.md for the other `r_vkArc*` settings. |
| `r_vkReflections` | `1` | Reflections (indirect specular): screen space, ray traced on smooth surfaces, reflection probes. Needs `r_vkGI`. |
| `r_vkReflIntensity` / `r_vkReflResolution` | `1` / `2` | Scale of the reflections; pixels per reflection ray in x and y (`1` every pixel, `2` a quarter of them). |
| `r_vkSSR` / `r_vkSSRRoughness` | `1` / `0.6` | Screen space reflections first, on surfaces up to this roughness. |
| `r_vkSSRDistance` / `r_vkSSRSteps` / `r_vkSSRThickness` | `1024` / `32` / `16` | Longest screen space march (world units), its steps, how far behind the depth buffer a step still hits (grows with distance). |
| `r_vkReflRT` / `r_vkReflRTRoughness` / `r_vkReflRayLength` | `1` / `0.3` / `4096` | Ray traced reflections where the screen has nothing, on surfaces up to this roughness, and their length. |
| `r_vkReflProbes` / `r_vkReflProbeSpacing` / `r_vkReflProbeSize` | `1` / `384` / `64` | Reflection probes on a 4x4x2 grid around the camera, their spacing and cube face size. One probe is captured per frame. |
| `r_vkReflDenoise` / `r_vkReflTemporal` | `1` / `1` | Bilateral filter and temporal accumulation of the reflections. |
| `r_vkDenoiser` | `1` | AMD's FidelityFX Denoiser for the ray traced light. It drops old light that no longer fits its surroundings, so the picture doesn't drag it along (ghosting). `1` = path tracing and reflections, `2` = path tracing only, `0` = the engine's own denoisers, as before. Shadows, bounce light and ambient occlusion outside path tracing keep their own: AMD's has no part for them. |
| `r_vkDenoiserStability` / `r_vkDenoiserFrames` | `0.7` / `32` | How much old light may differ from its surroundings (lower = less ghosting, more noise); most frames it is collected over. |
| `r_vkDenoiserLight` | `0.5` | Scale of the light while AMD's denoiser filters it. Its filter leaves out what is much brighter than its surroundings: less keeps more of the room's light, more removes more bright dots. |
| `r_vkPost` | `1` | Temporal upscaling and post-processing of the main 3D view. `0` draws the view at output resolution, clamped, as before stage 9. |
| `r_vkTAA` / `r_vkTAAFeedback` | `1` / `0.1` | Temporal anti-aliasing and upscaling (jittered frames); share of the new frame in the accumulation. `r_vkTAA 0` keeps a spatial upscale. |
| `r_vkMotionBlur` / `r_vkMotionBlurMax` / `r_vkMotionBlurSamples` | `0.5` / `32` / `12` | Motion blur shutter (share of a frame's motion, `0` = off), longest streak in pixels, samples. |
| `r_vkExposure` / `r_vkAutoExposure` | `0.8` / `0` | Manual exposure, lower = darker (menus keep 1); eye adaptation to the scene's average luminance. |
| `r_vkPeaceLight` | `0.5` | Brightness of `mars_city1`, and of `mc_underground` until the invasion begins (then the light goes in five seconds): `0` = as dark as the other levels, `1` = as bright as before the dark look, without its fog. |
| `r_vkDarkShine` | `1` | Keeps what blood and glass mirror visible in dark levels. The contrast of the dark look (`r_vkContrast` 1.35) turns everything below 13% black, which took the gloss off the blood. The reflected light now starts at that black point; the surfaces themselves and the rest of the room stay as dark. Glass also gets a dim mirror image brightened. `0` = without. |
| `r_vkExposureKey` / `r_vkExposureMin` / `r_vkExposureMax` / `r_vkExposureSpeed` | `0.25` / `0.5` / `1` / `1.5` | Auto exposure target, limits and adaptation speed (per second). The largest exposure stays 1 so dark rooms stay as dark as the level was lit. |
| `r_vkBloom` / `r_vkBloomThreshold` / `r_vkBloomKnee` | `0.15` / `0.8` / `0.3` | Bloom intensity (`0` = off), where it starts, softness of the threshold. |
| `r_vkToneMap` | `2` | `2` Doom 3 (unchanged below `r_vkToneMapKnee`, highlights rolled off), `1` ACES filmic (brighter mid tones), `0` clamp. |
| `r_vkToneMapKnee` | `0.8` | Where `r_vkToneMap 2` starts rolling highlights off. |
| `r_vkLookVersion` | `0` | Internal: moves older configs to the current look defaults once. |
| `r_vkChromaticAberration` / `r_vkVignette` | `0` / `0` | Lens effects. |
| `r_vkSaturation` / `r_vkContrast` | `1` / `1.35` | Grade after tone mapping. The contrast drops dark grey to black (menus keep 1). |
| `r_vkFilmGrain` / `r_vkSharpen` | `0` / `0.2` | Film grain; contrast adaptive sharpening. |
| `r_vkLocalExposure` / `r_vkLocalExposurePivot` / `r_vkLocalExposureRange` | `1` / `0.5` / `0.5` | Bright places of the picture are brought down so lamps show detail instead of burning out; the dark is never brightened. Strength, the brightness below which nothing changes, and how many stops above it the brightest places may stay. |
| `r_vkDOF` | `0` | Bokeh depth of field: auto focus on what the crosshair is on (the weapon never blurs). |
| `r_vkDOFFocusDistance` / `r_vkDOFFocusRange` | `0` / `96` | Manual focus distance in world units (`0` = auto focus); range around the focus that stays sharp. |
| `r_vkDOFStrength` / `r_vkDOFMaxBlur` | `0.5` / `16` | Aperture (how fast blur grows away from the focus); largest blur radius in pixels at 1080p. |
| `r_vkDOFBokeh` / `r_vkDOFBokehThreshold` | `4` / `0.8` | How much highlights above the threshold stand out as bokeh discs. |
| `r_vkDOFFocusSpeed` | `4` | Auto focus speed per second. |
| `r_vkGodRays` | `0.4` | Screen space crepuscular rays from the brightest lights on screen (`0` = off). The volumetric fog adds 3D shafts of a few shadowed lights on top. |
| `r_vkGodRaysThreshold` / `r_vkGodRaysDecay` / `r_vkGodRaysLength` | `0.6` / `0.96` / `0.8` | Glow brightness that throws rays; fade per sample; share of the way to the light searched. |
| `r_vkGodRaysSamples` / `r_vkGodRaysSources` | `48` / `4` | Samples per ray; most lights at once. |
| `r_vkEdgeAA` | `0` | Post-process edge anti-aliasing after the tone map (on top of, or instead of, TAA). |
| `r_vkEdgeAAThreshold` / `r_vkEdgeAAMinContrast` / `r_vkEdgeAASubpixel` | `0.125` / `0.04` / `0.75` | Relative and absolute contrast that counts as an edge; softening of single pixel details. |
| `r_vkPathTracing` | `0` | Path trace the main view instead of the deferred lighting and reflections (needs `r_vkGI 1`). |
| `r_vkPTBounces` | `1` | Indirect bounces per path, 1 or 2. |
| `r_vkPTCandidates` | `8` | Light candidates per pixel for ReSTIR. |
| `r_vkPTTemporal` / `r_vkPTHistory` | `1` / `20` | Temporal reservoir reuse; its history cap in multiples of a frame's candidates. |
| `r_vkPTSpatial` / `r_vkPTSpatialSamples` / `r_vkPTSpatialRadius` | `1` / `4` / `16` | Spatial reservoir reuse: neighbors and their radius in pixels. |
| `r_vkPTCache` | `1` | End paths in the world radiance cache where it has light. |
| `r_vkPTRayLength` | `4096` | Longest indirect ray. |
| `r_vkPTReuse` | `1` | Pixels share their paths of indirect light: 1 = ReSTIR GI, 2 = ReSTIR PT (smooth reflections and near hits too), 0 = every pixel keeps its own, as before. |
| `r_vkPTReuseTemporal` / `r_vkPTReuseHistory` | `1` / `10` | Take last frame's path along; how many frames' worth of confidence it may have. |
| `r_vkPTReuseMIS` | `0` | How last frame's path and this frame's are weighted against each other. `0` = by sample counts, as before. `1` = by what each of the two frames could have found (the backward shift of GRIS / "ReSTIR PT Enhanced"): the same picture while nothing moves, no rays. `2` = rays ask what last frame could have found, one more a pixel. |
| `r_vkPTReuseCompact` | `0` | With `r_vkPTReuse 2`: pixels that trace whole paths while sharing are noted in a list and done in a pass of their own, so that the other pixels of their group on the graphics card don't wait for them. The same picture. `0` = one pass, as before. |
| `r_vkPTDualMotion` | `0` | A surface that has just come out from behind a monster, a door or an edge takes over last frame's path of the strip beside it (dual motion vectors) instead of starting from nothing. Up to 40 texels read for such pixels, none for the others. `0` = as before. |
| `r_vkPTReuseCheck` | `4` | Every so many frames a ray checks that a kept path's hit is still there. |
| `r_vkPTReuseNeighbors` / `r_vkPTReuseRadius` | `3` / `20` | Neighbors whose paths a pixel looks at (0 = none), and how many pixels away. |
| `r_vkPTReuseRays` | `1` | Ask with rays which neighbors see the chosen path; 0 is faster and darkens corners. |
| `r_vkPTReuseRoughness` / `r_vkPTReuseDistance` | `0.25` / `8` | Reflections at least this rough and hits at least this far (world units) are shared by their hit, the others by their random numbers (ReSTIR PT) or not at all (ReSTIR GI). |
| `r_vkPTPairs` | `0` | Neighbors share paths as partners by a table, and a pixel shows the light of all their paths (after "ReSTIR PT Enhanced"). One ray a partner instead of one more than neighbors. `0` = as before. For tests, not saved: 43 ms against 5 on an RTX 4060 Ti. |
| `r_vkPTReuseFootprint` | `0.02` | Paired sharing: a hit is shared when one ray stands for at least this many hundredths of a pixel's area there; `0` = by `r_vkPTReuseDistance`. |
| `r_vkPTReuseKeep` | `0` | Paired sharing: a pixel starts the next frame from a path it took from its partners (experimental). |
| `r_vkPTReuseRepeats` / `r_vkPTReuseRepeatsHistory` / `r_vkPTReuseRepeatsPower` | `1` / `1` / `0.1` | With `r_vkPTReuseKeep`: where many pixels hold a copy of the same path it is kept for a shorter time, down to this history, this soon. |
| `r_vkPTHalfRes` | `0` | Trace one pixel of every 2 x 2 block, a different one each frame, and fill in the rest for the denoiser: `1` = always, `2` = while `r_vkPTAuto` needs to save time. A quarter of the rays, about twice the noise before the denoiser. |
| `r_vkPTSortRays` | `0` | The trace pass runs as a ray generation shader and the card sorts its rays by what they hit before shading them (shader execution reordering). `1` = where the card sorts (RTX 40 and newer), `2` = the same shader without sorting, to compare. For tests, not saved: much slower on an RTX 4060 Ti. |
| `r_vkGlowLights` | `1` | Path tracing: glowing surfaces and monitors are lights with their own shape, color and shadows (see "Glowing surfaces" in stage 10). `0` = only rays that happen to hit one bring its light, as before. |
| `r_vkGlowStrength` | `70` | With it: how much more light a glowing surface gives than it shows, where no lamp stands beside it. Monitors have `r_vkScreenGlow` instead. |
| `r_vkGlowLampDistance` | `96` | With it: a glow with a lamp of its color nearer than half of this gives no more light than it shows, from the whole of it on all of its light; `0` = always all. |
| `r_vkGlowSamples` / `r_vkGlowNeighbors` | `8` / `2` | With it: glowing triangles a pixel looks at each frame, neighbors it asks for theirs. |
| `r_vkGlowReplacesLamps` | `1` | With it: the small lamps of a level that only stand in for a sign, panel or screen go out while path tracing is on, the surface gives all of its light. `0` = the lamp stays on. F10 menu. |
| `r_vkGlowScreens` | `16` | With it: how many times as strongly as other screens (`r_vkScreenGlow`) a screen or sign whose lamp is out lights the room, at most: large and white ones give less, so that each is about as strong as a door sign. |
| `r_vkPTGlowBright` | `12` | Path tracing: how many times brighter than its picture a sign, panel or screen looks (linear light), its halo comes from `r_vkBloom`. White pages on screens stay as they are, they have to be read. `1` = as its picture. F10 menu. |
| `r_vkPTMetalShine` | `0.6` | Path tracing: how much smoother than its maps say clean metal is. Rust, dirt, paint and concrete stay as they are. `0` = off. F10 menu. |
| `r_vkPTMetalMirror` | `0.5` | Path tracing: how much more such metal mirrors than its dark paint would. `0` = off. F10 menu. |
| `r_vkShowGlowLights` | `0` | Print how many there are; `2` = also the nearest ones and how far each is from a lamp. |
| `r_vkPTDenoise` / `r_vkPTFilterIterations` / `r_vkPTHistoryFrames` | `1` / `4` / `32` | Denoiser on/off, a-trous iterations, longest temporal history. |
| `r_vkPTDiffuseAlpha` / `r_vkPTSpecularAlpha` | `0.05` / `0.1` | Least share of the new frame in the denoiser history. |
| `r_vkPTPhiLuminance` / `r_vkPTPhiNormal` | `4` / `128` | Denoiser edge stopping: luminance tolerance in standard deviations, normal power. |
| `r_vkDeform` | `1` | GPU deformation of surfaces whose material has `sway` or `flutter`. |
| `r_vkWindStrength` / `r_vkWindYaw` / `r_vkWindGust` | `1` / `30` / `0.5` | Wind for `sway` and `flutter`: strength (scales the material amplitude), direction in degrees, share of gusts. |
| `r_vkVertexMotion` | `1` | Motion vectors follow vertexes that move inside their model: animated monsters and characters, the weapon, hair, cloth, plants and banners in the wind. `0` = only the camera's and the entity's motion, as before. |
| `r_vkVertexMotionMB` | `64` | Most video memory for last frame's vertex positions. |
| `r_vkShowVertexMotion` | `0` | Print how many meshes and vertexes have motion vectors of their own. |
| `r_vkRelief` | `1` | Texture relief: real 3D meshes from the height or normal maps of map brushes and patches, seen by path tracing and ray tracing too (turning it on needs `vid_restart` and a map load). |
| `r_vkReliefProps` | `1` | Static models of the level (crates, pipes, machinery) get real geometry too (turning it on needs `reloadRelief` or a map load). |
| `r_vkReliefAuto` / `r_vkReliefAutoScale` | `1` / `1` | Materials without a `displacementMap` get their heights from the normal map; scale of that depth (1 = as deep as its slopes say). |
| `r_vkReliefScale` / `r_vkReliefMaxDepth` / `r_vkReliefOutward` | `1` / `4` / `0` | Scale of every relief's depth, deepest relief in world units, let heights above the bias stand out of the original surface. |
| `r_vkReliefPixels` / `r_vkReliefMinError` / `r_vkReliefDistance` | `1` / `0.05` / `2048` | Allowed error of a mesh in pixels, finest error in world units, distance beyond which surfaces stay flat. |
| `r_vkReliefPropPixels` / `r_vkReliefPropTriangles` | `2` / `1000000` | Allowed error of props' meshes in pixels, and their own triangle budget on top of `r_vkReliefMaxTriangles` (needs `vid_restart`). |
| `r_vkReliefFade` | `1` | World units over which the relief fades in next to the edges of a surface. |
| `r_vkReliefMaxTriangles` / `r_vkReliefUploadTriangles` | `4000000` / `150000` | Most relief triangles together (sizes the pools, needs `vid_restart`; over it everything gets coarser), most new ones per frame. |
| `r_vkReliefTextureSize` / `r_vkReliefThreads` / `r_vkReliefCache` | `512` / `0` / `1` | Resolution of a texture's height data, background threads (0 = by CPU cores), keep the height data in `reliefcache/`. |
| `r_vkShowRelief` | `0` | Print the state of the relief meshes every frame. `reloadRelief` reads the height data again. |
| `r_vkMeshLod` / `r_vkLodPixels` / `r_vkLodMinTriangles` / `r_vkLodBuildsPerFrame` | `1` / `1` / `128` / `4` | Far meshes draw simplified levels (fewer triangles than the original) whose error stays under that many pixels; smaller meshes are never simplified; most meshes simplified per frame. |
| `r_vkMeshLodAnimated` / `r_vkLodPixelsAnimated` | `1` / `0.5` | Moving monsters and characters use the simplified levels too (their streamed copy gets the level's index list). The second is their own, stricter pixel limit. 0 = always their full mesh. |
| `r_vkRayQueries` / `r_vkRayQueryMax` | `1` / `8192` | Batched GPU ray queries for the game and the engine; most rays per frame. |
| `r_vkShowGraph` | `0` | Print the next frame graph (passes, queues, waits) and the dynamic resolution state. |
| `r_vkPassTimes` | `0` | Every this many frames, print each graphics pass's average GPU time in ms per frame, sorted by cost, with the render resolution. A pass that runs in several views adds up. The forward passes, post chain and 2D share the "frame list" entry. Async compute passes aren't timed. |
| `r_vkShowScene` | `0` | Print GPU scene statistics every frame. |

## Stage 1 (foundation): what works

* Device, swapchain and frame loop through NVRHI; `r_swapInterval` picks the present mode.
* All textures the engine loads (`idImage`, cinematics, ImGui) become NVRHI textures in one bindless
  table, through a small emulation of the GL texture calls, so image loading is unchanged.
* Menus, HUD, console, GUIs and in-world screens are drawn like before: every material stage with its
  blend mode, alpha test, texgen and texture matrix.
* 3D views show a preview until the lighting stages land: a depth pass, the diffuse maps of lit
  materials with a headlight, then the ambient stages (light textures, glows, skies, decals,
  translucent surfaces and `_currentRender` effects). Mirrors and portals are clipped.
* `r_brightness` and `r_gamma` are applied when presenting; ImGui (settings menu, Forge editor) draws
  on top at full window resolution.

Not drawn yet: light interactions, shadows, fog and blend lights, ARB program stages (heat haze, glass).
The old renderer's GL features (shadow maps, post processing, GPU skinning and so on) stay off while
the Vulkan renderer runs; their replacements are the passes of the new pipeline.

## Stage 2 (frame architecture): what works

* **Frame graph** (`vk_graph.cpp`): a frame is a list of passes, each with its own command list. The
  lists are recorded in parallel on the job system, then submitted in pass order to the graphics queue
  or the async compute queue, with semaphore waits where a pass needs the other queue's result. GPUs
  without a compute-only queue run the async passes on the graphics queue with the same results.
* **Dynamic resolution**: two timestamps around each frame measure GPU time; the scale follows the
  average of the last four frames (square root of target / measured, raised slowly, steps of 1/64).
  The visibility buffer stage renders at this size; the temporal upscaler restores the output size.
* **GPU scene** (`vk_scene.cpp`): static geometry is copied once into device-local vertex and index
  pools (also the inputs of the ray tracing BVH builds) and stays there until the vertex cache frees it;
  per-frame geometry goes into a dynamic pool. Every drawn surface becomes an instance with its
  transform, last frame's transform (for motion vectors), geometry, material and flags.
* **No shader compile stutter**: the pipelines that are always the same are created when the renderer starts,
  those a level's materials can need at the end of the level load, on all cores (`VK_PrepareMaterials`). The
  driver's work is kept in `vulkan/pipelines.bin` in the save path, so only the first start of a new version
  takes long. A shader that is still prepared in play gets a line in the log with its name, and the `stop:`
  line of that frame says how long it took: add it to one of the two places.

Stage 2 also had a frustum culling pass on the async queue; stage 3 replaced it with the two phase
culling below.

NVRHI carries two small local changes, listed in `neo/libs/nvrhi/README.dhewm3.txt`: an
application-owned pipeline cache, and concurrent queue sharing for async compute.

## Stage 3 (geometry and visibility buffer): what works

* **Meshlets**: static geometry is split into clusters of at most 64 vertexes and 124 triangles
  (meshoptimizer, MIT) when it enters the GPU scene, each with a bounding sphere and a normal cone.
  Per-frame geometry (deforms, CPU skinning) uses runs of 64 triangles instead.
* **Two phase occlusion culling** (`cluster_cull.comp`): first the instances that were visible last
  frame are drawn without an occlusion test; a hierarchical depth buffer (HZB) is built from that depth,
  then every instance and cluster is tested against it, and whatever turned out visible is drawn too.
  Nothing visible goes missing when the camera turns; it only culls less in that frame. Clusters are
  also culled by the frustum and their normal cone (front sided materials).
* **Visibility buffer raster** with mesh shaders: depth plus a 32 bit ID per pixel (cluster entry and
  triangle). Triangles that face away, are off screen or cover no pixel center are dropped in the mesh
  shader. Alpha tested materials (grates, foliage) use a second, slower variant that reads the opacity
  mask of the material's alpha tested stage. The weapon keeps its depth hack.
* Instances keep a persistent ID across frames for last frame's visibility.
* `r_vkShowVisBuffer` shows the result. Materials and lighting from the visibility buffer come with
  stages 4 and 5; until then the 3D view still shows the stage 1 preview underneath.

Not yet: subviews (mirrors, cameras, portals) skip the visibility buffer until stage 6. The compute
fallback for GPUs without mesh shaders isn't planned, since mesh shaders are part of the minimum spec.

## Stage 4 (materials, VRCS, decals): what works

* **Compute material evaluation** (deferred texturing): every visibility buffer pixel is shaded once by a
  compute pass. Position, texture coordinates, tangent frame and vertex color come from the triangle ID
  and perspective correct barycentrics; their screen space derivatives give the texture gradients
  (compute shaders have no hardware derivatives). Each surface's first diffuse / bump / specular group,
  its PBR maps (`r_pbr` materials) and its first emissive stage are evaluated into the G-buffer: albedo
  and occlusion, octahedral normal, specular and roughness, metalness and shading model, emissive, motion.
* **Motion vectors** (`MotionVector()` in `material_eval.glsl`, the only place that makes them): where the
  pixel's point was on screen in the last frame, from last frame's camera and the entity's last transform.
  Meshes whose vertexes move inside the model (animated models, `sway` / `flutter`, cloth and other meshes
  the game makes anew) also keep last frame's object space positions on the card (`vk_motion.cpp`,
  `r_vkVertexMotion`), and the point is interpolated between those. Without them TAA, FSR, the ray tracing
  filters and motion blur took a swinging arm or a banner for a still surface and smeared it. To give a
  new kind of moving mesh its vectors, call `VK_Motion_Track()` where the scene makes its geometry
  (`VK_FindSceneGeometry()` in `vk_scene.cpp`). See-through surfaces and the blood's surface write none.
* **Material tiles**: an 8x8 classification pass puts each tile into the list of every material type it
  contains (lit, unlit), and one indirect dispatch per type shades only its own tiles.
* **VRCS** (variable rate compute shading, the software VRS of DOOM: The Dark Ages): the same pass picks
  a rate per tile (1x1, 2x1, 1x2, 2x2) from last frame's G-buffer: little detail along an axis, dark tiles and
  fast motion get coarse rates. `material_detail.comp` measures that on the finished G-buffer (color, metallic
  color, glow, bumps, roughness), weighs it by how bright the lit tile is, and keeps one verdict per tile. A coarse tile has lost its detail, so one tile in
  eight is shaded in full each frame to be measured again. In tiles with a half shadow the lighting is per pixel. A coarse group shades one pixel and shares it within the wave; edges
  between surfaces still shade per pixel, and motion vectors are always per pixel.
* **Decals and the deferred G-buffer update**: lit decals (blood, scorch marks, bullet holes; the same
  materials and coplanar test as the mesh decal pass) are drawn into premultiplied albedo, normal and
  specular targets, then one compute pass blends them into the G-buffer before lighting.
* Translucent surfaces, GUIs and post-process materials stay out of the visibility buffer (they are drawn
  forward from stage 6).
* `r_vkShowGBuffer` shows each G-buffer channel and the VRCS rates.
* **Decal batching** (`ModelDecal.cpp`): Doom 3 stores an entity's decals in a chain of small links,
  and each link used to become its own drawSurf. A link held at most 40 vertexes, so it filled after a few
  decals. Now:
  * Each link holds up to 256 vertexes, and all links of a material on one entity or world area become
    one drawSurf. Thousands of decals cost a few draws, not thousands.
  * The per frame fade and cleanup skip links whose oldest decal is still within its stay time, and they
    run once per entity per frame.
  * Adding a decal walks the chain without recursion.
  * The frame temp vertex area is 16 MB (was 2 MB). When it overflows, the overflowing surfaces are
    streamed like temp ones. Before, the Vulkan scene registered each one as new static geometry (a pool
    copy and a meshlet build) every frame.
  * What remains per new decal is Doom 3's CPU clip of the decal against the triangles below it, when the
    decal is made (gore caps it at `g_goreMaxDecalsPerFrame` per frame).
* **Decals and characters** (`decal.frag`): the coplanar test also accepts a character that passes close to a
  decal, so level decals in a doorway were painted onto it. Animated meshes (`VK_INSTANCE_ANIMATED`) now only
  take decals of their own entity, which are the blood overlays projected onto them.
* **Spectrum lights** ("invisible ink", `spectrum` materials): hidden hell symbols are not G-buffer decals and
  their lights are not in the deferred light list. The forward interactions draw the symbols, only under lights
  of their spectrum, as Doom 3 did. Only translucent surfaces can have a spectrum; the game has no others.
* **Joined decals** (`ModelDecal.cpp`, `decal.frag`, `gbuffer_update.comp`): overlapping decals used to
  flicker in patches that looked like Z-fighting. The decals write no depth; the causes and fixes are:
  * Decals made during play had no normals or tangents (Doom 3's are unlit), so lit blood read uninitialized
    memory for its lighting and its coplanar test. They now get the smooth normal of the surface and
    tangents along the decal's texture. Overlays on animated bodies derive theirs again for each pose.
  * Decals were drawn in the order the view reaches their entities, which changes with the camera. The order
    is now fixed: the level's decals, decals made during play, then wet decals, each by material and entity.
  * Wet decals merge with blending that doesn't depend on the order: sums weighted by a high power of the
    coverage, and the largest coverage. The thickest splat decides a pixel, so splats run together into one
    pool without inner rims. Cost: 16 MB more render targets at 1080p, and in views with wet decals a clear
    of the targets, plus a second G-buffer update when there are other lit decals too.
  * The sum of the coverages is kept too, so piled-up blood closes its thin spots and gets darker
    towards a limit (`r_vkDecalJoinDeepen`). Its roughness stays the material's.
  * Lit `translucent` decals without `pbrParms`, `meshDecal` or `decalTransmittance` (id's wall letters, logos, frost) add
    their colors to the surface's instead of covering it, as Doom 3 adds their light. Their textures have a black background
    and no alpha (`R_DecalAdds`). With `r_vkLinearLight` they add amounts of light like the lamps do, otherwise a letter as
    bright as its wall would glow.
  * Decals with `pbrParms` replace the metalness of the surface too, so blood on metal doesn't shine like
    coloured chrome.
  * `decalTransmittance <r> <g> <b> <depthMM>` and `decalThickness <maxMM>` (default 1) make a lit decal a clear
    liquid: the diffuse map's rgb is its thickness (white = maxMM), its alpha times the vertex color the coverage.
    It multiplies the albedo of the surface below by `transmittance ^ (2 * thickness / depthMM)`, per channel
    (converted from linear light, times `r_vkLiquidDepth`; limited by `r_vkLiquidMinLight`), and covers it with a dark red of its own (`r_vkLiquidBody`; the color is
    blood's, so another liquid with the keyword would need its own);
    overlaps multiply again, in any order, whatever `r_vkDecalJoin` is. Specular, `pbrParms` roughness (0.05
    without) and metalness 0 replace the surface's by coverage. Cost: a further decal round (clear and G-buffer
    update) in views that show such decals together with other lit ones.
  * Such liquids use their own shading model (`SHADING_WET`, `wet_surface.glsl`): a tight lamp highlight and a neutral
    reflectance (`r_vkLiquidGloss`) for the reflection passes, over the diffuse color. An opaque material with the
    `decalTransmittance` keyword (the 3D blood) gets it too, with the same red as deep stains instead of its diffuse map. No extra rays: these pixels
    were already traced, their reflection was just too weak to see.
  * Ray traced bounces see the level's own decals as boxes (`r_decalLevelRays`, `idLevelDecals::AddRayVolumes`), one for each flat
    piece. Decals on curved surfaces and in models that move are not among them.
  * Overlays on models have a vertex color of 1 (it was 0, so `vertexColor` materials were invisible on bodies).
  * Lit decals of the level no longer receive decals themselves (the wall behind them does), which doubled
    every splat that landed on them.
  * `r_decalMaxOverlap` bounds how many wet decals pile up on one spot.

Not yet: only the first interaction group of a surface goes into the G-buffer; unlit filter decals,
texgen and cinematic stages stay on the forward path (stage 6). VRCS measures last frame's G-buffer (the final
image takes over with the post chain, stage 9).

### Decal volumes (`r_decalVolumes 1`)

**Bullet holes and blood** are boxes instead of meshes cut from the surface, so a new one is one record of 128 bytes and
nothing older is copied again (`DecalVolumes.cpp`).

* Each frame `decals_cull.comp` to `decals_sort.comp` sort the boxes into blocks of the view, 32 x 32 pixels and 24
  slices deep. The lights have no such blocks (theirs are flat tiles, plus a grid in the world), so decals have their own.
* `decals_apply.comp` goes through the boxes of a pixel's block after the G-buffer is written and before the lighting:
  outside the box is skipped, surfaces that turn away fade out, normals are reoriented onto the surface's. Wet ones join
  as before; the formulas (`decal_blend.glsl`) are shared with the mesh path.
* Stains on bodies are kept in the pose they were made in, so they follow animations and ragdolls.
* A second, coarse grid in the world lets rays find them (`decal_rays.glsl`): 48 x 48 x 48 cubes of 64 units around the
  camera, 16 decals each.

**The level's own decals** (`LevelDecals.cpp`, `vk_level_decals.cpp`) are cut into flat pieces at load. The first 254 in view
get a number, which goes into one of four bytes per pixel (one per layer where they overlap), and `decals_level.comp` reads
each piece's material and texture plane from a table by that number. Curved ones, ones with vertex colors and what lies on
top of these stay meshes.

**Stretched level decals** (`R_AddDecalShapes` in `LevelDecals.cpp`, `r_decalShapes`). Two out of five blood stains in id's maps are pulled
at least 1.5 times longer in one direction. When a decal material `NAME` has versions called `NAME_1x8`, `_1x4`, `_1x2`, `_1x1`,
`_2x1`, `_4x1` or `_8x1` (width x height of the picture on the wall), each decal gets the closest one at load time. The texture
coordinates stay, so the new picture fills the same place without being stretched. Materials without versions are not touched.
`tools/d3r/blood.py` makes such versions of all blood decals from the player's own copy of the game, with normal, roughness and occlusion
maps, as `D3R/zz_d3r_blood.pk4`. Decal materials must not be `twoSided`: a lit two-sided surface is drawn once per side,
and the two opposite normals ruin the reflections.

`decalVolumes_info` prints how many there are. Switching `r_decalVolumes` during play projects existing stains anew, so
one on an object that has moved since may land elsewhere.

Measured on a software renderer (lavapipe) with 4000 decals and new ones each tic, 480 x 270: building the view 5.0 to
0.1 ms, the decal pass 83 to 38 ms. The level's decals (960 x 540): 6.5 to 5.5 ms without overlaps, 8.5 to 8.0 ms when many overlap.
Not measured on a real card yet.

### Weathering: dust, grime and rust (`r_vkWeather 1`)

The base is old, and no texture has to say so: two compute passes (`vk_weather.cpp`) add the dirt to the finished G-buffer,
after the materials and before the decals, so blood lies on the dust. `weather_corners.comp` finds where surfaces meet,
`weather.comp` changes the surfaces.

* **Dust** settles on what faces up: the tops of pipes, ledges, crates, and floors, thickest along the walls. Mars dust is
  red-brown; levels with "hell" in their name get ash.
* **Grime** gathers where two surfaces meet (the foot of a wall, the inside of a frame, behind a pipe), in the crevices that a
  PBR material's occlusion map knows, and in streaks down walls.
* **Rust** eats bare metal in patches, first in corners and under streaks. Bare metal is a pixel with metalness (PBR
  materials) or a bright specular map (the original ones), so paint on the same texture stays paint.

It changes color, roughness, metalness and specular color, never the normal. Where a pixel is in the level decides what it
gets, so the dirt stays put when the camera moves; on doors, lifts and props it is where the pixel is on the model, so it moves
with them, and each copy of a model has its patches elsewhere. Only the search for corners reads the screen: at every second
pixel of every second row, `r_vkWeatherTaps` points in a fixed spiral on the surface, within `r_vkWeatherCorners` world units
(at most 256 pixels at 1080p), are tested for lying behind what the view shows there. The four texels of a 2 x 2 block turn
the spiral differently and are read together, which hides the steps of so few points. Monsters, characters, the weapon in the
hand, skin, hair, eyes, liquids, glass, lamps and screens stay clean, and a monster next to a wall is no corner.

How much a material takes: `VK_Weather_MaterialAmounts` guesses from its name and the level's (clean in Mars City before the
invasion, Administration and the labs; more in the old and the wet levels), or the material says it itself:

    weathering <dust> <grime> <rust>      0-1 each, "weathering 0 0 0" keeps a material clean

| Setting | Default | |
|---|---|---|
| `r_vkWeather` | 1 | 0 = no pass, every surface as its textures are |
| `r_vkWeatherDust`, `r_vkWeatherGrime`, `r_vkWeatherRust` | 1 | amount of each, 0 to 2 |
| `r_vkWeatherCorners` | 20 | reach of the dirt from a corner in world units, 0 = no search, the first pass is left out |
| `r_vkWeatherTaps` | 12 | points per texel for that search (4 to 24) |
| `r_vkShowWeather` | 0 | surfaces glow red where rust, green where dust, blue where grime is added |

The path tracer starts from the same G-buffer and shows the same. What a ray hits on its way (reflections, bounce light) is the
clean material. What hides a corner from the view also hides it from the search: the dirt at the foot of a wall ends where a
crate stands in front of it, and it thins towards the edge of the screen.

Cost: the first pass reads 4 + `r_vkWeatherTaps` view distances for a quarter of the pixels, the second about seven noise
lookups and a dozen reads per pixel of the level; other pixels leave after two reads. Half a megabyte at 1080p. On the software
renderer (lavapipe, 640 x 360, a test room) both together take 35 to 47 ms where SSAO takes 35 to 39 and the materials 92: about
the cost of SSAO. Not measured on a real card yet. Tested in that room only (`r_vkShowWeather`, monsters stay clean); not with
path tracing, not on entities that move, not in the game's levels.

## Stage 5 (ray tracing, shadows, direct lighting): what works

Doom 3 is lit on Vulkan from this stage on.

* **Ray tracing world**: one BLAS per static geometry slot, built the first time it is drawn (most of a
  level in its first frame) and kept until the vertex cache frees the slot; frame temporary geometry (CPU
  deforms and skinning) gets a fast build every frame from a pool. The TLAS is rebuilt every frame on the
  async compute queue, from the view's instances plus the shadow casters outside the view (the front
  end's caster lists, so `noShadow`, `suppressShadowInViewID`, weapons and material flags behave as
  before). Each frame slot has its own TLAS.
* **Light list**: every stage of every view light, exactly as Doom 3 defines lights: projection and
  falloff images, the stage's texture matrix baked into the projection planes, shader parms, `r_lightScale`,
  `nospecular` (`r_supportNoSpecular`) and ambient light shaders. Each entry carries its screen rectangle
  (the light's scissor) and view distance range.
* **Light tiles**: a compute pass gives each 16x16 tile the lights whose rectangle and distance range
  touch its pixels.
* **SSDO** (screen space directional occlusion, Ritschel et al.): 8 samples per half resolution pixel and a
  depth aware blur give a visibility and a bent normal; each light is darkened when it comes from the
  closed side. It catches the small scale contact shadows that the ray traced world misses.
* **Deferred lighting** (compute): Doom 3's interaction model (diffuse plus the specular table) for
  standard materials, GGX from `PBRShading.h` for PBR materials (`r_pbr`), a ray traced shadow per light
  (ray queries into the TLAS; alpha tested casters run their alpha test on the candidate hits), SSDO, the
  ORM occlusion and the emissive. The world position comes from a per pixel view distance that the
  material pass now writes (the depth buffer can't be used: the weapon depth hack compresses it). VRCS
  groups light one pixel and share it.
* The lit image is composited into the view; the forward passes then skip the emissive stage that the
  material pass already took, and draw everything else (translucent, sky, GUI surfaces) as before.

Headless test (lavapipe, no game data): the lit image of a scene with two spheres, a wall, an alpha tested
caster outside the view, a point light with a projected texture and an ambient light matched a CPU
reference of the same model and shadow rays on every pixel.

Not yet (fog, blend lights and lit translucent surfaces followed in stage 6): per light shadow exceptions
(`suppressShadowInLightID`, `NOSELFSHADOW`) aren't separated: a surface that casts for one light casts
for all. Cube map and 3D light projection images light as white. Shadows of parallel lights trace to the
light origin like point lights. The soft shadow option is noisy until the denoiser (stage 10).

## Stage 6 (translucency, fog, heat haze, subviews): what works

* **Lit translucent surfaces**: every light interaction of a translucent surface (the light's
  `translucentInteractions`) is drawn additively with a forward pass after the opaque lighting, before
  the surface's own stages, as the old renderer did: the same interaction math as the deferred pass
  (light image, falloff, bump mapped N.L, diffuse plus specular map times 2 times the specular table,
  vertex color), with a ray traced shadow from the view's TLAS. The old renderer never shadowed
  translucent surfaces; `r_vkTranslucentShadows 0` keeps that.
* **Fog and blend lights**: `RB_FogPass` and `RB_BlendLight` ported: fog over the visible surfaces in the
  light (depth equal) plus the back faces of the fog frustum, blend lights over the surfaces they touch,
  with the old texgen planes evaluated per pixel. Xray views skip fog as before.
* **Heat haze**: the stock `heatHaze`, `heatHazeWithMask` and `heatHazeWithMaskAndVertex` programs
  (glass, fire, flame thrower and shockwave distortion) run as one GLSL shader with the same math, reading
  `_currentRender`.
* **Subviews**: mirrors, remote cameras (security monitors), portal skies, xray views and 3D GUI views now
  go through the GPU pipeline too: visibility buffer, materials and ray traced lighting. Mirrors clip at
  their plane in the mesh shader and flip the triangle winding. The first main view of a frame keeps the
  history the next frame needs (last frame's visibility for occlusion culling, transforms for motion
  vectors, VRCS rates); other views draw everything in their frustum, have no motion vectors and shade
  every pixel, so they don't disturb it.
* Fix to stage 5: the specular of the deferred pass is now twice the specular table, as in the stock
  interaction program.

Cost: one forward draw per light and lit translucent surface (one ray per pixel with shadows on), a full
visibility buffer, material and lighting pass per subview (as the old renderer redrew the whole view), and
one pass over the G-buffer per frame to keep the VRCS history (one verdict per 8x8 tile).

Headless tests (lavapipe, no game data): a mirrored view with a clip plane matched a CPU ray cast on every
pixel, depth included, and left the main view's visibility untouched (without the winding flip it fails on
4 to 7% of the pixels); the forward interaction (diffuse, specular, ambient, ray traced shadow from an
occluder) and the fog / blend light shader matched a CPU evaluation of the same formulas on every pixel;
the stage 5 lighting test still passes with the corrected specular.

Not yet: GPU particles with ray query collisions move to stage 7 with the rest of the async GPU
simulation; particles draw as before (forward stages). Other custom ARB fragment programs than heat haze
(and the d3remaster mod's glass and liquid programs, see docs/Remaster.md) still don't draw (their
stages are skipped). Translucent surfaces get no GI or volumetric light until
stage 7.

## Stage 7 (global illumination, volumetric fog): what works

* **World light grid**: camera centered cascades of 16x16x16 cells (128 units in the finest, doubling per
  cascade) listing the lights whose volume touches each cell, so anything in the world can be lit, not
  just the pixels on screen.
* **Irradiance volumes** (DDGI): cascades of 16x16x16 probes around the camera. Each frame one cascade
  traces 64 rays per probe; an octahedral 8x8 tile per probe stores the cosine weighted irradiance and the
  distance moments for Chebyshev visibility. Probes that see mostly back faces (inside walls) turn off.
* **World radiance cache**: a hash table of small world cells (10 units near the camera, growing with
  distance). Probe and gather rays register the surfaces they hit; once per frame a compute pass shades the
  requested entries (direct light through the light grid with ray traced shadows, emissive, further
  bounces from last frame's volumes) and the result is reused for 8 frames.
* **Final gather**: one ray per gather pixel (a quarter of the pixels by default, the traced pixel rotates
  through each 2x2 block), reading the cache or, before an entry is shaded, the volumes; projected to 2 band
  spherical harmonics per color channel. A separable bilateral blur and a temporal filter (motion vector
  reprojection, per pixel frame count) clean it at gather resolution; the deferred lighting pass upsamples it
  (joint bilateral on depth and normal), evaluates it for the pixel's normal and multiplies by the albedo,
  the occlusion map and the SSDO visibility.
* **Volumetric fog**: a 160x90x64 froxel grid (exponential depth slices) is lit by the Doom 3 lights of the
  light grid with a Henyey-Greenstein phase and ray traced shadows, plus the volumes as ambient, blended with
  last frame's froxels, integrated front to back and applied to the lit image in the composite.
* The world passes and the fog run on the async compute queue, overlapping SSDO and the gather; they wait
  only for the view's light tile pass and the TLAS.

Cost (estimates, not measured on a GPU yet): per frame about 260,000 probe rays, one gather ray per 4
pixels (920,000 at 1440p), up to 32,768 cache entries with up to 4 shadow rays each, and up to 4 shadow rays
per froxel (920,000 froxels). Memory at 1440p with the defaults: about 110 MB of gather resolution targets,
20 MB of probe atlases, 16 MB of probe rays, 17 MB of cache, 3 MB of light grid, 22 MB of fog volumes.
`r_vkGI 0` and `r_vkVolumetricFog 0` remove the passes; the lighting pass then skips the GI term.

Headless tests (lavapipe, no game data), a floor under an emissive ceiling with two lights, each against a
CPU evaluation: the light grid's cell lists; every probe ray's hit distance, back face and miss; the
radiance of every shaded cache entry (albedo times the light through the grid, shadowed, plus emissive);
every texel of the probe irradiance and visibility tiles, borders included, and the probe states; the SH of
every gather pixel (and the mean irradiance against the analytic value, 0.9465 of the ceiling's
radiance); the denoiser (mean kept, variance cut 245x); the resolve with and without history; every
froxel's injected light and the integrated fog.

Not yet: the gather has no screen space step and the ray tracing world only holds what the view and its
lights see (portal culled), so far rooms are missing from the GI; translucent surfaces and particles get
no GI or fog; the sky is not fogged.

### Screen probes (`r_vkGIMode 1`)

The irradiance volumes, the radiance cache and the light grid stay; the final gather and the reflections change:

* A min/max depth pyramid, then a probe per 16x16 pixel tile plus extra ones where the tile's probe doesn't fit
  (edges, thin things). Each traces 8x8 octahedral rays, more of them towards last frame's light.
* A ray tries the depth pyramid, then the ray tracing world, then the volumes. Hits read the radiance cache.
* Probes share rays with neighbors on the same surface, keep a history, and each pixel blends the probes around
  it into the same spherical harmonics as mode 0, so the lighting pass doesn't change.
* Corners and the foot of objects (`r_vkGIContact 2`, sp_near.glsl): on every second gather pixel a short ray compares what
  is close to the pixel with what its probe believed, and the difference goes into the pixel's harmonics. gi_denoise.comp
  and the history take the noise out. About 45 % more time for the gather on the software rasterizer.
* Changed lights shorten the histories around them. The surroundings the camera doesn't see are in the ray
  tracing world with their own instance masks (64 and 128: **all 8 mask bits are used now**).
* Reflections sample the visible GGX normals, read textures at the hit, reproject by the reflected image's depth
  and fall back to the probes' light on rough surfaces.

Relative cost on the software rasterizer (640x360, 24 lights, not a GPU), GI gather + GI world + reflections: 58 ms
with the defaults, 85 ms before the ray sharing, 61 ms for mode 0 at that time. `r_vkPassTimes` lists the steps inside the
two GI passes in brackets; they are part of their pass.

### Fast gather (`r_vkGIMode 2`)

Mode 0's gather with a sixteenth of the pixels traced (`r_vkGIQuality 3`: a quarter) and what the screen probes taught:
the ray walks the depth pyramid before the ray tracing world, its direction is cosine distributed (no bright outliers), the
blur runs twice, the second time wider, and compares distances to the surface's plane instead of depths, and the
history isn't clamped to its neighbors, which single rays would do by chance. In a test room it is closer to the reference than mode 1,
in a third of its gather time at `r_vkGIQuality 2` and two thirds at `3` (software rasterizer). The surroundings, the monitors, changed lights
and the reflections work as in mode 1. Idea from id's talk on idTech 8's bounce light (SIGGRAPH 2025), the code is our own.

Not done: Lumen's surface cache cards (the hash cache serves instead), a far field, front layer translucency,
traversal step counts (ray queries don't expose them), and monsters out of the camera's sight.

## Stage 7b (particle collisions): what works

* Doom 3 particles keep their analytic motion (`idParticleStage::ParticleOrigin`, built on the CPU as
  before), and the stages that move (speed, gravity or a custom path) bounce off the world: sparks, embers,
  debris and blood land on floors and ricochet off walls, including surfaces that are off screen or behind
  the camera, since the rays run against the TLAS and not the depth buffer.
* While the particle model builds a colliding stage, it records each particle's path at 9 ages from 0 to
  its current age. One compute thread per particle walks the path with ray queries; after the first hit
  the particle bounces and flies on ballistically under its stage's gravity (bounces again up to 3 times,
  or rests when too slow) until its age, and its quad moves there. The forward passes draw these surfaces
  from the pass's vertex buffer.
* The result depends only on the particle's age, so there is no particle pool and no history: every view of
  every frame agrees, and nothing needs resetting on level loads, saves or time jumps.
* Rays only see solid surfaces (a new TLAS mask): opaque and alpha tested ones, the alpha test included,
  without translucent surfaces (particles don't hit each other), the view weapon or depth hacked models.
  One sided back faces are passed through, so particles emitted inside a model or behind a wall don't stick.
* Colliding stages: translucent materials, no speed table, some motion. Others, and the particles past
  `r_vkParticleMax`, draw unchanged. Aimed stages (sparks, streaks) collide as well (see "Particles" below);
  strip animated aimed stages don't.

Cost (estimates): CPU 9 extra `ParticleOrigin()` calls per colliding particle (a few microseconds per 100
particles); GPU one thread per particle with up to 8 short rays along the path and up to 16 after a hit;
the surfaces' vertexes are uploaded to the pass's buffer instead of the frame's stream buffer (same size).
`r_vkParticleCollisions 0` removes the pass and the CPU work.

Headless test (lavapipe), a floor, a wall and a translucent quad, every particle against a CPU version of
the same rules: a particle that bounces off the floor; one high up, one passing through the translucent
quad and one rising through the floor's back face stay unchanged; one hitting the wall (a path sample
exactly on it) bounces back and falls; a tilted entity with model space gravity; a scaled entity; one
landing slowly that rests; a long fall with several bounces. Texture coordinates, normals, tangents and
colors are unchanged.

Not yet: particles from deform surfaces (`deform particle`) and the game's smoke trails
(`idSmokeParticles`) don't collide; the stage's own path ends at the first hit (a helix or orbit turns
ballistic); collisions don't change a particle's fade or size.

## Particles: soft, lit steam, bouncing sparks, embers

* **Soft particles** (`r_vkSoftParticles`, with the existing `r_useSoftParticles`): the first soft particle
  surface of a view copies the view's opaque depth (`backDepth` is the bound attachment) into a texture in
  the bindless table. The plain stage shader turns the stored depth back into view distance and fades the
  particle over its softening radius (twice that for blended stages) where the scene is close behind it, and
  near the camera. Blended stages fade their alpha, additive ones their color; other blends are left hard.
  Cost: one depth copy per view that has soft particles (about 15 MB of copy at 1440p) and a texel fetch
  per particle pixel.
* **Lit steam, smoke and dust** (`r_vkParticleLighting`): particle surfaces that are a medium rather than a
  light source get the light of their place. Blended particle stages count unless their material name says
  they glow (fire, flame, spark, flare, ember, muzzle, plasma, energy, explosion and so on); additive ones
  count when their name says smoke, steam, dust, mist, fog, cloud, vapor or haze. `particle_light.comp` adds the
  Doom 3 lights of the place's light grid cell, with ray traced shadows for the first
  `r_vkParticleShadowedLights`, and the irradiance volumes, and writes the sum into a table; the stage shader
  multiplies the particle by it (at least `r_vkParticleLightMin`). Without `r_vkGI` and without the
  fog there is no light grid, and particles keep their full color as before.
  **Place by place** (`r_vkParticleLightDetail`): with `0` a particle system has one place, the middle of its
  bounds, so a steam jet that leaves a lit room stays bright all the way. With `1` every particle has its own.
  With `2` a particle wider than 6% of its distance has one per corner, halfway to its middle (the corner itself
  is often inside the wall the smoke hangs on), and `stage.vert` blends the four across the picture: one side of
  a cloud is bright while the other stays dark. Particles that collide take the place the collision pass moved
  them to (`VK_GI_AddParticlePlaces`). The game's own smoke (`idSmokeParticles`: every puff of a level in one
  surface) is lit from `1` on; before it kept its full color. Cost: one compute thread per place with up to four
  shadow rays, `r_vkParticleLightPoints` at most; over that budget the corners go first, then two, four, eight
  particles share a place. `r_vkPassTimes` lists it as "particle light". Not measured on a real card.
* **Sparks** (aimed stages) bounce off the world on the GPU with the other colliding particles: the CPU
  also records the trail points (`ParticleVerts`: point j at age - j * trailTime / (trails + 1)), and after the
  first hit each trail point flies on to its own age, so the streak bends at the wall or floor instead of
  passing through it.
* **Embers** (`r_vkEmbers`): while a body burns away (`shaderParms[7]`, the burn's start time, set by
  `idAI::Event_Burn`; only MD5 bodies count, other entities use parm 7 for other things), several thousand
  small glowing embers scatter up from it for `r_vkEmberBurnTime` seconds. They are stateless like the
  collisions: ember k is born at a time that only depends on k and the burn's age, on a random point of the
  body's current triangles (picked on the CPU from the skinned mesh). `ember_sim.comp` moves it (slowing
  rise, a sideways scatter, swirl), cools it from yellow to dark red with a flicker, fades it and writes a
  small capsule shaped streak from where it was a moment ago to where it is (`glow_quad.glsl`, the
  `_vkGlowCapsule` texture); the main view draws them additively after its shader passes, bright enough for
  the bloom. Each burning body also gives off one flickering orange point light above its middle with ray
  traced shadows (`r_vkEmberLightLevel`), rising and fading with the burn: one light per body rather than per
  ember. Embers are drawn in the main view only (not in mirrors or cameras). Cost: about 3000 triangle
  picks per burning body on the CPU (a fraction of a millisecond), one thread per ember, one draw and one
  shadowed light per burning body, only while something burns.
* **GPU sparks** (`r_vkSparks`): continuous spark emitters of the world (particle stages that cycle forever,
  whose material name has "spark", on an entity that stands still, not the view weapon) are taken off the
  CPU particle model (`VK_Sparks_ReplaceStage` in `Model_prt.cpp`). Each fires one short burst of
  `r_vkSparkCount` sparks every `r_vkSparkInterval` seconds (each emitter has its own interval within 15% and
  its own phase), in a `r_vkSparkCone` degree cone around the emitter's direction (its +Z axis, the axis
  Doom 3's particle cones are around) instead of the old steady fountain. `spark_sim.comp` flies each spark
  under gravity against the solid world with ray queries (`particle_trace.glsl`, shared with the particle
  collisions): it bounces, then rests; it cools from white hot to orange, fades, and is drawn as a small
  capsule streak along its motion. Each burst also flashes a point light at the emitter with ray traced
  shadows (`r_vkSparkFlash`), so sparks light the walls around them. Moving entities (projectile trails)
  and one-shot effects (bullet impacts) keep their CPU particles and their GPU collisions. Cost: one thread
  per live spark with `r_vkSparkSteps` ray segments for its head and its tail, one draw, and one shadowed
  light per burst for a fraction of a second.
* **Light of flying sparks** (`r_vkSparkGlow`, `vk_spark_lights.cpp`): Doom 3 lights a broken panel's sparks with
  one lamp at the panel for half a second, while they fly for more than a second and land elsewhere. Up to six
  sparks of each effect (one in twelve), its leaders, now carry a small shadowed light until they have cooled down.
  It covers the sparks of particle models (panels, doors, bullets that ricochet), of the game's smoke (bullets on
  armour) and the GPU sparks. The GPU bounces the visible sparks, so a leader is flown a second time on the CPU, one
  trace per frame; dense models are traced as their box. Leaders close together share a light. Not lit: slow drips,
  fire sparks, blue and green sparks, view weapons, mirrors. Cost only while sparks fly: about 15 to 30% longer
  frames on a software GPU with one door's sparks filling the view; not measured on a real card.
* **Particle lights**: the ember and spark lights join the view's light list after the level's lights
  (within `r_vkMaxLights`) as Doom 3 point lights (generated `_vkPointDisc` projection and `_vkPointFalloff`
  images), so the deferred and forward lighting, the light grid, the GI and the lit smoke all see them.

Headless tests (lavapipe): the collision test above plus four aimed sparks (floor hit with the whole trail
following, a wall hit that bends the trail, one in the air unchanged, a young one whose tail is before its
birth), all matching a CPU version vertex by vertex; the soft fade of an additive quad that slants through a
wall at distance 20, read from a depth copy made with the renderer's state sequence, matching the expected
fade per pixel with and without the particle light multiply, with the validation layer on and no messages;
the ember pass (rising, capsules whose width runs across the line of sight, cooling colors, dead embers
degenerate); the spark pass against a floor and a wall (young sparks within the cone, none going backwards,
none behind the floor or the wall, sparks aimed at the wall bounce back, sparks aimed at the floor land,
the streak runs along the motion, sparks fade out at the end of their life). The particle light
compute shader only has a compile check: it needs the GI world, which has no headless harness yet.

## The sky of Mars (`r_vkMarsSky 1`)

The materials `textures/skies/desert` and `textures/skies/commoutside` no longer show id's pictures. `neo/renderer/MarsSky.cpp`
finds the places of a level under such a sky, keeps the weather and adds both to every view that sees one of them;
`vk_sky.cpp` and `shaders/sky_*` make the pictures.

* **Sky** (`sky_common.glsl`): colors of haze, sun and clouds as functions of the direction, chosen to go with id's pictures: a clear
  evening for `desert`, dark clouds for `commoutside`. Change the look in `SkyAir()`, `SkyClouds()` and `SkyWall()`.
* **Landscape** (`sky_land.comp`): hills, a crater rim and the base, 6144 x 384 pixels all around, made on the graphics card once per
  level. Haze and storm cover it by distance when it is drawn.
* **Storm**: a wall of dust rises over the horizon, covers the sky and brings thick dust and lightning. It follows from the level's time
  alone: nothing of it is saved, and everybody in a multiplayer game sees the same.
* **Dust**: `fog_inject.comp` adds drifting dust to the volumetric fog where a coarse grid says that the sky is overhead (five rays per
  cell on the processor when the sky is first seen, 30 to 80 ms).
* **Sun**: one light per open place in view, with ray traced shadows (`VK_AddSuns`). Only the engine knows it, no map has it. It needs the
  bounce light with its surroundings (`r_vkGI 1`, `r_vkGIMode` 1 or 2, `r_vkGIWorld 1`), or walls behind the player would throw no shadow.
* **Light of the sky**: rays that hit a sky surface read a 128 x 64 map of the sky in their direction, renewed every frame.

Cost: 14 MB of video memory and about a dozen texture reads per pixel of sky; outdoors also one light more and its shadow rays in the fog.
Levels without such a sky and `r_vkMarsSky 0` run none of it.

## Volumetric smoke, gas and fire

`vk_gas_effects.cpp` (front end) and `vk_gas.cpp` (back end), shaders `gas_*.comp`.

* **What becomes gas**: particle stages whose material name says smoke, steam, dust, fire, flame or explosion, both
  level effects and the game's own smoke (guns, impacts). Sparks, blood, insects, energy effects and the first
  person weapon's effects stay as they are. The console command `vkGasListStages` lists the choice for every stage.
  Every particle that would have been born becomes a puff with the sprite's path, size, color and opacity.
* **Grid**: blocks of 8x8x8 cells, 4 units for smoke and 2 for fire and small puffs near the camera, only where there
  is gas. The GPU reports what each block holds and the CPU adds and frees blocks two or three frames later.
* **Walls**: the collision world's triangles, and doors, lifts and props with solid surfaces, block the faces between
  cells, so a wall thinner than a cell holds the smoke. Models made only for looks (more than 60,000 triangles
  without a collision surface) are left out. Grates let it through.
* **Movement**: the player, monsters and anything else that moves push the gas as ellipsoids: it parts in front, streams
  round them and is drawn in and whirled behind them (up to three of their radii away). Gas inside a fast body
  goes, or it would travel along in front of the player's eyes. The 32 nearest bodies count.
* **Original pictures**: the effect's own quads are drawn as well, so fire and smoke keep their texture. `gas_sprites.comp`
  carries every particle (the nearest 4,096) through the gas and round walls; the front end reads the drift back two or
  three frames later and moves the quads by it. The gas then has 60% less glow and 45% less smoke, so both together are
  about as bright and thick as the original. The quads cost their old overdraw on top of the gas budget.
* **Step**: advection, forces, divergence with the expansion of explosions, warm started red-black pressure. Time beyond 1/30 s
  per frame is left out. Paused time stops the gas.
* **Half rate** (`r_vkGasHalfRate 1`): a step covers the time of two frames and its work is spread over them. The first frame
  moves the gas and takes in the puffs, the second one solves the pressure and lights it. What the picture reads goes half
  of the way to the new state in the second frame and the other half in the next one, so it changes in every frame, one to
  two frames later than at the full rate. Embers and the original pictures move in every frame. Frames longer than 28 ms take a
  whole step each. In the burning room of Communications (lavapipe) moving the gas took 61 instead of 98 ms per frame, with
  the same spread and thickness of the smoke and no more flicker between frames.
* **Light**: the light grid with up to 3 ray traced shadows per sample, the smoke's own shadow and the irradiance volumes,
  for a quarter of the blocks per frame. Needs GI or volumetric fog; without them smoke has a constant dim light.
* **Picture**: a ray march per pixel, drawn before the translucent surfaces, which are dimmed by the share of the
  smoke in front of them.
  Heat bends the scene behind it. Smoke throws a half resolution shadow on the level, which takes at most
  35% of a light: under a long bank of dust, as at Site 3, the ground would otherwise be black.
  The sky and glowing surfaces get none.
* **Embers** rise from fires that have burned in one place since they appeared, for at least two seconds, with no
  monster or body near. A fire on something that moves never gives off embers.
* **Budget**: above `r_vkGasBudgetMs` the quality drops a step: light every 8 frames; fewer pressure sweeps and no smoke
  shadows; longer ray steps, with distant smoke moved into the fog; half resolution; smaller reach; fire in the coarse
  grid. It climbs back after three seconds well below the limit. A benchmark holds the best step.
* The fog now always traces the shadow ray of a light at the eye (the flashlight), which could lose its beam where many
  lights overlap: one more ray per fog cell in its beam.

Headless tests (lavapipe, a test room): steam against a wall 2 units thick spreads over it and nothing passes; steam splits
at a pillar; a closed door holds steam and an opening one lets it through; fires, explosions, embers and a walking
monster draw. A monster and the player drag smoke and flames along, compared with `r_vkGasPush 0`. Its cost on a real GPU is not measured.

## 3D blood on the graphics card (`r_vkBloodFluid 1`)

`shaders/fluid_*.comp` do what `framework/fluid/FluidSim.cpp` does on the processor, with the same constants: change both
together. `vk_fluid.cpp` runs them once per frame in the main view, as the pass `blood on the graphics card`.

1. **Input.** The fluid's thread throws the new drops and sends them with the colliders of each sub step
   (`framework/fluid/FluidGpu.h`). The triangles of the level and of doors go to the card once.
2. **Simulation.** Drops are sorted into a repeating grid of 32 x 32 x 16 cells, push each other, collide and come to rest.
3. **Surface.** Bricks of 8 x 8 x 8 cells near drops are meshed in parallel (surface nets), then put together per region of
   the level. Single drops become ready made balls.
4. **Result.** Two or three frames later the processor reads which regions exist, a hash of each mesh, the places that got
   wet (for the stains) and how much blood lies how long. No vertex ever comes back. The game shows each region as a render
   entity whose surface only carries the region's name (`srfTriangles_t::gpuMesh`); the scene copies the meshes.

So the blood is a few frames behind the wound. When the hash of a region stays, its ray tracing structure is kept.

## Stage 8 (reflections): what works

* **Order of sources**, per reflection ray: screen space first (this frame's lit image), then a ray into
  the ray tracing world on smooth surfaces (`r_vkReflRTRoughness`), shaded from the world radiance cache like
  the GI (no material evaluation at the hit), then the reflection probes, then the irradiance volumes in the
  reflected direction. A screen space hit that fades out near the screen's edges is completed by the next
  source, so there are no hard seams.
* **Screen space reflections**: a quadratic march (fine steps near the surface) against the view depth,
  5 bisection steps to refine a hit, hits on back faces are passed (the ray went behind something), and the
  starting pixel's neighborhood is skipped so grazing surfaces don't reflect themselves.
* **Reflection probes**: Doom 3 maps have no probe entities, so a 4x4x2 grid of probes follows the camera
  (toroidal, a probe keeps its slot while the grid moves). One probe per frame is captured with a ray per
  texel into the ray tracing world (64x64x6 rays, radiance from the cache), GGX prefiltered into its mips
  (roughness = mip / last mip) and averaged; a probe whose rays mostly hit back faces (inside a wall) is
  ignored. New cells go first, nearest first, then the probes are refreshed in turn. A pixel blends the
  probes of its cell (trilinear, weighted towards probes in front of its normal) and rescales them by the
  irradiance volumes at the pixel over the probe's average, so a probe captured in a bright room doesn't
  light a dark corner. Mirrors and remote cameras read the main view's probes.
* **Resolve**: a joint bilateral filter on normal, depth and roughness (nothing on mirrors, radius 1 on
  glossy and 2 on rough surfaces) and temporal accumulation (motion vector reprojection, 4 frames on smooth
  and up to 16 on rough surfaces) at trace resolution; the apply pass upsamples it (joint bilateral),
  weights it with the split sum environment BRDF (Karis' fit; F0 = the Doom 3 specular color, or the PBR
  F0), the occlusion map and the SSDO visibility, and adds it to the lit image before the composite.
* Doom 3 materials have no roughness map: their roughness comes from the material pass (stage 4) as before.

Cost (estimates, not measured on a GPU yet): one reflection ray per 4 pixels (920,000 at 1440p) with up to
32 screen space steps, ray traced only on smooth surfaces where the screen missed; 24,576 probe rays and
about 260,000 prefilter taps per frame. Memory: 8 MB of probe cubes (32 probes of 64x64, RGBA16F, mips),
about 40 MB of trace resolution targets at 1440p. `r_vkReflections 0` removes every pass; `r_vkReflRT 0`
and `r_vkReflProbes 0` remove the rays and the probe capture.

Headless test (lavapipe), a mirror floor and an emissive wall seen at an angle, each against a CPU
evaluation: screen space reflections return the wall's lit color where the mirrored ray meets it (all
2,030 pixels whose hit is well on screen) and nothing when the hit is off screen; ray traced reflections
return the wall's emissive at the analytic hit distance and nothing on a miss; the trace guide; every texel
of a captured probe; the prefilter keeps the mean radiance; the probe average, its luminance and validity
(a probe behind the wall is rejected); probe sampling in the trace against a bilinear lookup of the
captured cube; the resolve without and with history; the apply pass for every pixel. The SSR test found a
self intersection on grazing floors, fixed before this PR.

Not yet: hits are shaded from the cache, so reflected surfaces show the cache's lighting (no view dependent
specular in reflections); translucent surfaces and particles get no reflections; the probes' GI rescale is
not covered by the headless test; there are no BC6H compressed or baked probes yet.

## Stage 9 (resolve and post-processing): what works

* **HDR window framebuffer**: the window framebuffer is RGBA16F, so the lit image, additive surfaces and
  fog keep values above 1 until the tone map. Without the post chain (`r_vkPost 0`, subviews, GUI 3D views)
  present clamps them as before. Blends that multiply the framebuffer (modulate) now see values above 1
  where the 8 bit framebuffer had clamped them first.
* **Render resolution**: the main 3D view (the first non-subview view of the frame) is drawn at the dynamic
  resolution size into the bottom left corner of its area: the visibility buffer and lighting already were;
  now the forward surfaces, fog lights, heat haze and `_currentRender` copies follow (scissors scaled into
  the corner), and the composite writes one lit texel per pixel.
* **Jitter**: a Halton (2, 3) sub pixel offset in the view's projection (8 phases at full resolution, more
  when upscaling). The G-buffer motion vectors carry the change of jitter; the post passes take it out.
* **Temporal upscale (TAA)**: at each output pixel, a 3x3 reconstruction of the jittered render samples
  (Gaussian weights, luminance weighted against fireflies), the history reprojected with the closest
  surface's motion vector (Catmull-Rom), clipped to the variance of the samples in YCoCg (1.25 sigma) and
  blended (more of the new frame where a sample lands near the pixel). Off screen history is rejected.
* **Motion blur**: camera and objects, along each pixel's motion vector (12 samples, jittered), a closer
  surface contributes only where its own blur reaches the pixel.
* **Exposure**: log average luminance over 64x64 points, auto exposure toward a key with limits and
  smooth adaptation; manual exposure by default.
* **Bloom**: dual Kawase (Bjorge 2015), down to 6 levels at half resolution and back up, soft threshold
  with a knee, after the exposure.
* **Local exposure** (`r_vkLocalExposure`): the log brightness of the image at an eighth of the resolution,
  blurred wide. Where a place of the picture is brighter than `r_vkLocalExposurePivot` the tone map brings it
  down, at most to `r_vkLocalExposureRange` stops above the pivot, so a lamp and the wall under it stay below
  white and show what is in them. The factor is never above 1 and exactly 1 below the pivot: nothing dark gets
  brighter. Before the bloom, so the glow around lamps stays.
* **Tone map and grade**: chromatic aberration, exposure, bloom, vignette, ACES filmic (Narkowicz's fit)
  or clamp, saturation and contrast, then the level's colour mood (`r_vkLevelTint`).
* **Final**: contrast adaptive sharpening (after the idea of AMD's CAS), film grain in the mid tones and a
  one step dither, drawn into the view's area. The 2D GUI (HUD, menus) is drawn over it at full output
  resolution, after the upscale.
* `r_vkShowVisBuffer`, `r_vkShowGBuffer` and `r_vkShowLighting` switch the post chain off so the debug
  views stay one pixel per texel.

Cost (estimates, not measured on a GPU yet): at 2560x1440 output, TAA reads 9 render samples and 5 history
taps per output pixel, motion blur up to 12 taps, bloom works at half resolution and below; together about
1 ms on a mid range GPU. Memory at 1440p: about 140 MB of output resolution targets (two histories, motion
blur, tone mapped, the bloom chains) plus 15 MB for the RGBA16F window framebuffer. `r_vkPost 0` removes
every pass and the jitter.

Headless test (lavapipe), each pass on its own inputs against a CPU evaluation of the same math: TAA
without history (jittered 3x3 reconstruction with a 1.5x upscale) and with history (motion reprojection,
768 off screen rejections, 1,869 variance clipped pixels); motion blur with a closer moving block (301
partially weighted samples); exposure (log average, target, clamp, adaptation half way); bloom down levels
0 and 1 (exposure, threshold, used area of the mips) and up; the tone map with every effect on; the final
pass (sharpening, grain, dither, and nothing outside the view). All within half float precision.

Depth of field, god rays, edge AA and SSAO came later (see "Depth of field, god rays, edge AA, SSAO" below).
Not yet: HDR10 output, FSR 3.1 as an alternative upscaler, color
grading LUT files, our own frame generation. The GI and reflection temporal filters reproject with motion
vectors that include the jitter change (under half a render pixel). Heat haze and other `_currentRender`
surfaces at dynamic resolution below 100 percent need a check in game.

## Depth of field, god rays, edge AA, SSAO

Sikkmod style effects on the Vulkan post chain, each behind its own cvar; nothing of an effect is recorded
or allocated while it is off.

* **SSAO** (`gtao.comp`, `gtao_blur.comp`, in the lighting passes): GTAO (Jimenez et al. 2016) at half
  resolution, 2 slices x 6 steps per side, rotated per pixel and frame, then a depth aware 5x5 blur; the
  temporal upscaler averages the rest. The lighting pass multiplies the GI bounce and the ambient light
  shaders by it, with the albedo multi bounce fit. Direct lights keep SSDO's contact shadows. About 0.3 ms
  at 1080p, 1 MB. Not used by the path tracer.
* **RTAO** (`r_vkRTAO`, `vk_rtao.cpp`, `rtao.comp`, `rtao_temporal.comp`): replaces the GTAO search, fills the same
  image. Rays spread by the cosine around the normal, with lengths spread so that a blocker counts as much as GTAO's
  distance falloff makes it count; averaged over frames along the motion vectors, held to what this frame's rays
  allow (no trail behind monsters), then GTAO's blur. The view weapon keeps the GTAO search. Compare the two with
  `r_vkShowLighting 2`. 9 MB at 1080p, only once it was turned on; its GPU time (`r_vkPassTimes`, "RTAO") was not
  measured on a real card yet. Not used by the path tracer.
* **Depth of field** (`post_dof_*.comp`, after motion blur, before the exposure): auto focus averages
  1 / distance over the middle of the view (not the weapon) and adapts over time; the circle of confusion
  grows with |d - F| / d outside the in focus range; the bokeh is a half resolution scatter as gather over a
  golden angle spiral with a highlight weight; the composite mixes by the full resolution circle of
  confusion or by how much a blurred foreground covers the pixel. About 0.4 ms at 1080p, 16 MB.
* **God rays** (`post_shafts*.comp`, added in the tone map before the exposure): the glow mask is the
  emissive G-buffer and the void above a threshold (lit surfaces are the occluders, the weapon is left
  out); up to four lights whose origin is in the view frustum (parallel lights: their origin is 100000
  units along the light) are chosen by brightness and distance on the CPU; each pixel walks toward each
  source with a decay, only counting glow near that source on screen. About 0.3 ms at 1080p, 4 MB.
* **Edge AA** (`post_edgeaa.comp`, after the tone map): luma edge detection, edge end search and
  sub pixel blend in the style of FXAA, our own code. About 0.15 ms at 1080p, 16 MB.

Weapon detection reads the visibility buffer's cluster list and instances (`post_scene.glsl`).
Checked: glslang compiles, the C++ compiles warning free, and a CPU port of the GTAO math gives about 1 on
open floors and 0.5 in a wall/floor crease. Not yet run in game.

## Stage 10 (path tracer): what works

`r_vkPathTracing 1` replaces the deferred lighting pass and the reflections of the main view with a path
tracer; the G-buffer, the composite (fog), the forward passes and the stage 9 post chain stay the same, and
the temporal upscale brings the result to the output resolution. Subviews keep the deferred path.

* **Primary hit**: the G-buffer (visibility buffer and material pass), so the path tracer sees every
  material feature, decal and mesh blend of the raster path.
* **Direct light with ReSTIR** (Bitterli et al. 2020): each pixel draws 8 lights from its world light grid
  cell and keeps one by weighted reservoir sampling (target: the unshadowed contribution); last frame's
  reservoir of the same surface is merged (motion vector, depth and normal checked, the light recognised by
  its position and color since the light list is rebuilt every frame), then 4 neighbors within 16 pixels.
  One shadow ray per pixel, toward a point of a light sized disc when soft shadows are on. Every light in
  the grid can be picked, so many lights cost the same as few.
* **Indirect light**: one ray per pixel from the G-buffer surface, diffuse (cosine) or specular (GGX
  visible normals, Heitz 2018) by the lobes' reflectance. At the hit: its emissive plus one light of its
  grid cell with a shadow ray. The path ends in the world radiance cache of stage 7 when its cell has light
  (the cache holds several bounces, the idea of NVIDIA's SHaRC) or else the irradiance volumes.
  `r_vkPTBounces 2` adds one more diffuse bounce. Indirect radiance is clamped against fireflies.
* **Glowing surfaces** (`r_vkGlowLights`, `vk_glow.cpp`): signs, light panels, console lights and monitors are area lights. Before, a
  random ray had to hit one, and the clamp against fireflies cut what it brought, so a sign never tinted the wall beside it.
  `glow_build.comp` lists the triangles around the view with a glow stage that is on, and how much light each gives;
  `glow_sum.comp` adds that up, `glow_cells.comp` draws 16 triangles for every cell of a world grid around the eye (the idea of
  ReGIR, Boksansky, Jukarainen and Wyman 2021). In `pt_glow.comp` a pixel looks at 8 triangles of its cell, keeps one by
  reservoir sampling with last frame's choice and two neighbors', and sends one shadow ray. The radiance cache and the hits of
  paths pick from the cells too, so the light bounces on. Rays pass the glow over meanwhile, mirror images still show it.
  - *Nothing is lit twice*: most fixtures of a level have a light entity that stands for their light. A glow with a lamp of its
    color beside it gives only the light it shows, as before. The option shows where there
    is none, like the consoles of Mars City 2, and where the lamp goes out:
  - *Lamps that only stand in for a surface* (`r_vkGlowReplacesLamps`, `R_IsStandInLamp`): the relit levels name theirs `d3r_glow_*`
    and `d3r_screen_*`. They go out while path tracing is on, and the surface gives their light. Lamps of a room stay on, and so
    does a stand-in lamp that no glowing surface is found for, so a room can't turn black.
  - *Monitors* have the mean color of their picture. Static was counted as covering the whole screen, which made a red sign grey
    (`idGuiModel::AverageColor`); the mask is looked at only while this option is on, the normal picture stays as it is.
  - Measured with the software driver (Mars City 2, 320x180, 120 frames): the glow's light is 11 percent below that of 32 samples
    without neighbors. Not measured on a GPU. Memory: 5 MB, and 32 bytes for every traced pixel (63 MB at 1080p).
* **Shared light paths** (`r_vkPTReuse`): the indirect path goes into a reservoir, together with the path the same surface
  kept last frame and those of 3 neighbors; the pixel shows the one chosen in proportion to the light it brings. Adapted
  from [Lumen](https://github.com/yuphin/Lumen) by Yunus Can Cakir (MIT; not Epic's Lumen). ReSTIR GI connects a neighbor's
  hit to this surface; ReSTIR PT also replays a neighbor's random numbers where that fails, on smooth surfaces and right
  next to a wall. Hits scatter diffusely, so a path is kept as its first hit and the light that leaves it (32 bytes).
  `pt_reuse_trace.comp` replaces `pt_trace.comp`, `pt_reuse_spatial.comp` follows it. A kept path's light is read again
  from the radiance cache every frame. The neighbors' choice is not kept for the next frame: feeding on each other's choice ends in blotches.
  It adds up to 4 short rays per pixel (does the pixel see the chosen hit, do the 3 neighbors), more where paths are
  replayed, and 64 bytes per pixel (127 MB at 1080p), taken only while path tracing runs with it.
  Measured on two levels with the software driver (320x180): the same average light as without it (within 3 percent for
  ReSTIR GI), the bounce light flickers about 40 to 45 percent less after the denoiser, and the path tracing pass takes 1.8 (GI) to
  2.1 (PT) times as long. ReSTIR PT was not clearly cleaner than GI there, hence the default. Not measured on a GPU yet.
* **Paired sharing** (`r_vkPTPairs 1`, off by default), written from the paper "ReSTIR PT Enhanced" (Lin, Kettunen and
  Wyman, 2026), not from NVIDIA's code. Tables give every pixel its partners, and the partner's entry leads back
  (`VK_PT_MakeLinks`: neighbors that change places in 2 x 2 blocks until they are spread like a bell curve; the tables are laid
  over the screen turned and moved anew each frame). `pt_pair_shift.comp` moves every pixel's path to its partners, with one ray
  each that asks whether the hit is in sight, and keeps what they would see of it; `pt_pair_resolve.comp` then has both
  directions of every pair and adds the light of all paths, each weighted by who was how likely to find it (pairwise
  weights). No path is chosen by its brightness there, which takes colored grain out. Also from the paper: the test of when a
  hit may be shared goes by the area a ray stands for (`r_vkPTReuseFootprint`), and `pt_repeats.comp` counts the copies of a
  path in the 17 x 17 pixels around, which shortens its history when `r_vkPTReuseKeep` lets paths travel from pixel to pixel.
  Not taken from the paper: one reservoir for direct and indirect light, Russian roulette, compacted replays, the forced
  connection to a light, the second motion vector. Memory: 4 + 12 bytes a partner for every traced pixel (83 MB at 1080p with
  3 partners), tables 0.8 MB.
  Measured like the sharing above (software driver, two levels, picture rendered at 213x120): average light within 2 percent
  of path tracing without sharing, noise per frame the same as the former sharing (0.57 against 0.59 and 0.33 against 0.31
  of the light), the sharing step 38 to 44 ms against 38 to 49. The paper's gain of 2 to 3 times is over a sharing that moves
  every path both ways; ours never did, so the pairs save one ray of four, not half the work. With 2 partners the step took
  26 ms and with 1 partner 18, and the noise of a still view did not rise (`r_vkPTReuseNeighbors`). On an RTX 4060 Ti (player's
  log of build 1231d) the sharing step took 43 ms at 1140x641 with pairs, against 4.5 to 5.4 ms with the former sharing.
* **Half resolution** (`r_vkPTHalfRes`): the passes before the denoiser work on a grid of cells (`pt_common.glsl`), one cell a
  pixel, or one a block of 2 x 2 pixels of which a different one is traced each frame, all four in four frames. Reservoirs and
  paths are kept by cell. `pt_upsample.comp` gives every pixel the light of the traced pixels around it that show its surface
  (depth, normal, roughness), so the denoiser gets a full picture and its history stays by pixel. The light is stored without
  the surface's color, so textures stay sharp; edges of shadows and reflections are softer until the four frames have passed.
  Measured as above: the path tracing pass took 53 to 60 ms instead of 110, the average light stayed within 2 percent, the
  error of one frame before the denoiser was 1.4 to 2.1 times as high, and the same as at full resolution once 128 frames
  were averaged. How it looks in motion with AMD's denoiser has to be seen in game.
* **Sorted rays** (`r_vkPTSortRays`): `compile_shaders.py` builds `pt_trace.comp` and `pt_reuse_trace.comp` a second and third time
  as ray generation shaders (`.rgen`, `.sort.rgen`). They still ask with ray queries; the sorted one calls
  `reorderThreadNV` between finding a hit and reading its textures (`TraceScene` in `gi_trace.glsl`), with the hit's instance
  as the hint, so that rays that go on alike run together. Needs `VK_KHR_ray_tracing_pipeline` and
  `VK_NV_ray_tracing_invocation_reorder`; the log says at start whether the card sorts. The pipelines are made when the
  option is first turned on. The software driver cannot sort: there the unsorted ray generation shader gave the same
  picture and time as the compute shader, and Vulkan's validation layer had nothing to say. On an RTX 4060 Ti (same log)
  frames with sorted rays took 90 to 120 ms, and the 3 ms trace step became the whole of it.
* **Reflections** (`HitRadiance()` in `pt_path.glsl`): monitors and door panels give the room 160 times the light of their picture
  (`r_vkScreenGlow`); a reflected ray takes that back and shows the picture as the eye sees it. It also reads the light at its
  hit on the texture there instead of the one color of a cache cell, and doesn't use a cell that a wall shares with a monitor.
* **Our own ray reconstruction (denoiser)**, after SVGF (Schied et al. 2017): diffuse illumination (divided
  by the albedo, so texture detail isn't blurred) and specular radiance are filtered separately. Temporal
  accumulation with motion vectors, a history length and luminance moments per pixel (young histories take
  the variance of their neighbors); then 4 iterations of an edge avoiding a-trous wavelet filter (depth,
  normal, and luminance scaled by the standard deviation; smooth surfaces keep sharper reflections). The
  first iteration is next frame's history. The compose pass multiplies the albedo back in. This is the
  base for the trained version planned later (per game models), which replaces the a-trous filter.
* Doom 3 materials keep their model: specular color as reflectance at every angle (no Fresnel), the 2x
  specular table for direct light; PBR materials use GGX with Fresnel.

Cost (estimates, not measured on a GPU yet): per pixel 2 ray queries (shadow, indirect) plus 1 at the hit
(its light), 2 more with 2 bounces; ReSTIR evaluates 8 + 1 + 4 lights without rays; the denoiser is 6
full screen passes. At 2560x1440 with 85 percent render scale on an RTX 3070 class GPU we expect 4 to 7 ms.
Memory at native 1440p: about 180 MB of reservoirs and about 490 MB of denoiser targets (allocated at the
window size the first time `r_vkPathTracing` is turned on, freed with the renderer). `r_vkPathTracing 0`
(the default) runs none of it and allocates nothing.

Headless test (lavapipe): a floor and a wall, two point lights, the world light grid: direct light from
the reservoirs without reuse averages to the analytic result over 256 frames (0.05 percent off on the
whole image, 95 percent of pixels within 2 percent); with temporal and spatial reuse 0.3 percent off and
the noise per frame down from 0.034 to 0.019; one bounce of indirect light (14 percent of the light)
matches a CPU Monte Carlo integral within 0.1 percent; temporal accumulation (with and without history),
an a-trous iteration and the compose pass match CPU evaluations within half float precision.

Not yet: opacity micromaps, sun/sky sampling beyond Doom 3's
lights, the trained ray reconstruction, path traced translucency. Needs a check in game: light flicker from
the reservoir key when two lights share a position.

## Stage 11 (gameplay ray queries, GPU deformation): what works

**Ray queries.** The game code and the engine can ask the GPU for ray casts against the frame's ray
tracing world. A request returns a ticket at once; the rays of a frame run in one compute dispatch after
the TLAS build, and the answer is read back on the CPU one or two frames later (the game is written to
accept that latency). An answer has: hit or miss, fraction of the ray, point, the normal facing the ray,
whether that side is the surface's front, the material and the render entity hit. Alpha tested surfaces run
their alpha test. Uses: the material under an impact (which sound or decal), particle and debris
collisions, streaming and spawn checks, tools.

* Game DLLs reach it through `common->GetAdditionalFunction( idCommon::FT_GpuRayQuery, ... )` and
  `FT_GpuRayQueryResult` (`framework/Common.h`: `gpuRayResult_t`, `GPURAY_SOLID` / `GPURAY_ALL`, status
  `GPURAY_PENDING` / `HIT` / `MISS` / `UNKNOWN`). The engine side is `VK_RayQuery_Submit` /
  `VK_RayQuery_Result` in `vk_public.h`. Without the Vulkan renderer both answer "unknown", so game code
  keeps its CPU trace as the fallback.
* `GPURAY_SOLID` sees opaque world and model surfaces (the ray mask used for particle collisions);
  `GPURAY_ALL` sees translucent surfaces too.
* Answers are kept 60 frames; tickets wrap after about a billion rays.
* `testGpuRay [length] [flags]` casts a ray from the view (flags `1` = `GPURAY_ALL`) and prints the answer when it arrives.

Limit: the rays only see this frame's ray tracing world, which is the main view's visible surfaces plus
the shadow casters of its lights. A ray far outside the view can miss what is there; use the CPU trace
(`idClip`) for anything gameplay critical, such as hit scan damage.

**GPU deformation.** Two new material keywords move vertexes in a compute pass, on the GPU, before the
visibility buffer and the ray tracing world are built (shadows, GI and reflections see the motion too):

* `sway <amplitude> <frequency> <height>`: vegetation. Vertexes bend along the wind, more with height
  above the model's lowest point (`height` = units until full bend), with gusts and a phase from the
  position in the world so neighbouring plants differ.
* `flutter <amplitude> <frequency> <length>`: cloth such as flags and banners. Vertexes move along their
  normal in a wave that runs with the wind (`length` = wave length); the top edge stays still.

Cost: one compute dispatch per view, one invocation per deformed vertex (15 floats in, 15 out), and the
surface's BLAS is rebuilt each frame like other dynamic geometry. Surfaces without the keywords cost
nothing; `r_vkDeform 0` turns it off.

Limits: deformed surfaces have no per-vertex motion vectors yet (TAA and motion blur treat them as rigid);
flutter does not rotate the normals; deformed surfaces are drawn with the linear clusters of dynamic
geometry.

Headless test (lavapipe): 3000 rays against a one sided floor and wall (from above, from below the floor,
with and without the translucent wall in the mask) match a CPU ray cast in hit or miss, distance (relative
error under 1e-4), normal, front or back face, material and entity; sway and flutter jobs match a CPU
evaluation of the formulas within 3e-5 units, copy the other vertex floats and write nothing else.

Next (stage 11b): Jolt Physics for rigid bodies, ragdolls and debris on the job system, exposed to the game
code as an engine service.

## Stage 11b (Jolt Physics): what works

The engine carries Jolt Physics 5.7 (MIT, `neo/libs/JoltPhysics`) as a physics service for the game code:
`framework/PhysicsService.h` is the interface (plain floats, Doom 3 units and conventions, no Jolt headers),
`framework/JoltPhysics.cpp` the implementation. Engines built without it (`-DJOLT=OFF`) answer "unavailable" and
the game keeps its own physics. On by default, and switched on once for settings saved while it was off
(`com_physicsVersion`); F10 > Game options has both switches. Original Doom 3 mode runs without it.

| Cvar | Default | Effect |
|---|---|---|
| `g_physicsJolt` | 1 | moveables, barrels, debris, gibs, dropped items on Jolt; read when a map starts (single player and servers) |
| `g_physicsJoltRagdolls` | 1 | with `g_physicsJolt 1`: ragdolls, chains and the parts of torn bodies too; may change at any time |
| `g_physicsJoltStats` | 0 | prints body counts every second |

* The map's collision model becomes static triangle meshes (solid and moveable clip surfaces, with their
  materials, so impacts still pick the right sound and decal). `func_static` and other `idPhysics_Static`
  entities become static bodies.
* Everything else that is solid (players, living monsters, doors, lifts, bound objects) gets a kinematic proxy that
  follows its clip model each frame. Doors and lifts push and carry what Jolt moves through it; `idPush` leaves
  those entities alone until one is squeezed (`idJoltWorld::IsSqueezed`): then the mover stops, turns back or crushes
  as in the original.
* A proxy has endless mass for Jolt, so what hits a player or monster gives them its impulse through
  `idJoltWorld::HitOther`: both masses and only the object's own movement count, not that of the one who landed on it.
  Players and monsters that move faster than `MAX_WALKER_SPEED` were put there and sweep nothing away. What the player
  pushes keeps the way Jolt already moved it in that step (`idPhysics_RigidBody::Translate`), and a landing pushes with
  no more than the player's own momentum.
* What nothing may push (`notPushable`, `noimpact`) is solid ground while it rests, like the floor grates that wait
  for their trigger to fall.
* Collision surfaces are one-sided, so nothing would hold a part whose middle got behind one: `GoesThroughWall` keeps
  parts and loose objects in front. A limb that something holds out of its joint for half a second is put back.
* Torn bodies: what a cut leaves of a bone is no larger than its shape in the `.af` file and weighs its share of it
  (`idAF::LoadBody`), a piece turns as one (`idTearManager::Split`), and `idPhysics_AF::KeepInside` moves a whole
  figure out of the floor or a wall when a part would start behind it. No part spins faster than `MAX_SPIN`.
* Cinematics hold everything that is not in them, as in the original.
* Rigid bodies and ragdolls hand the game's changes to Jolt (teleports, velocities, impulses, forces, rest) and
  read their new state back each frame. New contacts reach `idEntity::Collide` as before.
* Ragdolls (`physics/JoltRagdoll.cpp`): `idPhysics_AF` still owns the state, only its solver is exchanged. Figures
  using what Jolt has no part for here (bound to a master, steering, suspensions, contact motors) stay on the
  game's solver. In a pile, a body that only crept for two seconds is slowed down so the pile comes to rest,
  and a moving neighbour wakes only what is at rest.
* Debris (`idDebris`, items) hits the world, props and actors but not other debris. Small and debris bodies use
  swept collision so they don't pass through thin walls.
* Jolt runs on its own worker threads while the game thread waits. The world is rebuilt on every map load; saved
  games hold nothing of Jolt, so they load with either setting.

Cost: about 35 MB once a map uses it, and 0.3 ms per game step on average in quiet levels (cloud machine), at 60 and at
120 steps a second. Entities that don't think are only looked at in every fourth step, and Jolt doesn't step while
everything rests. With `g_physicsJolt 0` no step, proxy or Jolt body exists.

Nothing here may count steps: the game runs 60 or 120 of them a second.

### Using it from another game's code

`common->GetAdditionalFunction( idCommon::FT_PhysicsService, ... )` hands the interface to any game DLL; check
the version first, `PHYSICS_SERVICE_VERSION` is 2. New functions are only added at the end. Besides bodies, rays and
contacts, version 2 offers:

* `CreateJoint`: fixed, swing-twist, hinge, slider, distance; limits, friction, a force it breaks at. Call
  `physJointDesc_t::Init` first, it sets the size that keeps old DLLs working.
* `SetBodyFilter`: Doom's contents and clip mask rule, and groups for the parts of one figure.
* `SetBodyGravity`, `SetWorldGravity`: gravity that changes direction, per body or for all.
* `CreateVehicle`, `SetVehicleInput`, `GetWheelState`: wheels on springs under any dynamic body.

Vehicles are driven by the player, see Vehicles.md. No game code uses the sliders, distance joints or breaking joints
yet; they are only tested on their own.

### Tested

In the cloud, on software rendering, with the real base game: every single player level for seven seconds with Jolt
against without, lifts and doors closing on bodies and crates, a pile of 12 monsters, torn bodies, cinematics, saving
and loading, slow motion, level changes, a server with a client. Resurrection of Evil's game code ran on a level of
the base game. Not tested: Resurrection of Evil's own levels, the Windows build, a whole playthrough.

## Scarier, more realistic look

Everything here can be switched off on its own; the F10 menu has a row for each. The gameplay parts are off in "Original Doom 3".

| Cvar | Default | Effect |
|---|---|---|
| `r_vkLinearLight` | 1 | light is added up as light (linear) in direct light, bounce light, reflections and path tracing; 0 = the display values of 2004 |
| `r_vkLampOverlap` | 0 | the plain linear sum; 0.8 keeps most of the brightness the levels had where lamps overlap, brighter rooms |
| `r_vkLampSizes`, `r_vkShadowFilter` | 1, 40 | soft shadows after the size of the lamp, and the filter for their noise |
| `r_vkLampScale` | 3 | how large those lamps are: shadows are sharp where something stands on the floor and dissolve with the distance. 1 = small lamps, whose shadows look much like those of 2004 |
| `r_vkFillLightShadows` | 1 | lamps that id marked `noshadows` for speed cast shadows too, however small or far away, also with path tracing. Not in the bounce light, fog and smoke; complete after a level load |
| `r_vkMaterialShine` | 1 | materials without a roughness map get one from their specular map |
| `r_vkWetness` | 1 | puddles and dripping walls in sewers, caves and machine rooms |
| `r_vkFlesh` | 1 | wet film on monsters, flesh and eyes |
| `r_vkDetail` | 1 | fine detail on surfaces seen from up close, strength; `0` = off ([DetailTextures.md](DetailTextures.md)) |
| `r_vkDetailDistance` | 1 | from how far that detail shows |
| `r_vkSkinWrinkles` | 1 | skin folds where an animation presses it together, see [SkinWrinkles.md](SkinWrinkles.md) |
| `r_vkLevelTint` | 1 | the colour mood of each level: a tint for its shadows, middle tones and highlights and how strong its colours are. 0 = off, above 1 = stronger. The moods are in `renderer/LevelMood.cpp`; a file `levelmoods.txt` in the game or mod folder changes them or adds levels (`writeLevelMoods` writes one to start from, `reloadLevelMoods` reads it again, `levelMood <level>` prints one, `r_vkLevelMoodTry` tries ten numbers without a file). A mood never changes the brightness |
| `r_vkFlashlightBeam`, `g_flashlightLag` | 1, 1 | beam with a hot center and spill, trailing the view a little |
| `g_muzzleFlashReach`, `g_muzzleFlashBrightness` | 3, 1.5 | how far and how bright the flash of every gun lights the room, the monsters' guns too; 1, 1 = the original game |
| `g_plasmaLights` | 1 | plasma bolts and their impacts light the room as strongly as the flash of the gun and cast shadows; `g_muzzleFlashReach` and `g_muzzleFlashBrightness` count for them too. 0 = no light, as in the original game. Needs `g_projectileLights 1` |
| `r_vkScreenGlow` | 1 | monitors light the room with the mean colour of their picture (`r_vkGIMode 1`) |
| `g_lampFailures` | 1 | lamps buzz and die for a few seconds near unseen monsters. `nofail 1` on a light keeps it out; lights that scripts use are never touched. `testLampFailure` tries one. The same director runs the scares, see [HorrorDirector.md](HorrorDirector.md) |
| `g_fear`, `r_vkFearEffects` | 1, 0.6 | colours drain and the edges close in when hurt or threatened |
| `r_vkCinematicDOF` | 1 | depth of field in cutscenes only |
| `g_livingMonsters`, `g_ownShadow` | 1, 1 | monsters breathe and flinch; the player casts a shadow |
| `r_vkPTAuto`, `r_vkPTAutoMs` | 1, 16.6 | path tracing takes fewer samples, then hands over to the normal lighting, when a frame takes too long |
| `r_vkHDROutput`, `r_vkHDRPaperWhite`, `r_vkHDRPeak` | 0, 200, 800 | HDR10 or scRGB output on a monitor in HDR mode |

Wet blood (`SHADING_WET`) keeps its own way of adding light, so its approved look doesn't change.
Screens are in the ray tracing world only. Screen space rays that end on one go on in the world (`ScreenGlowsAt()`), because the G-buffer holds the dark glass under the picture.
Shaders that call `SampleIrradianceVolumes()` for a display value define `GI_VOLUMES_FOR_DISPLAY` before `gi_common.glsl`; otherwise it returns linear light.

## Texture relief: real geometry from textures

Brushes and patches get real 3D geometry with the shape of their texture, made in game (`vk_relief.cpp`,
`renderer/ReliefMesh.cpp`). It replaced the compute tessellation (user, 2026-12-23), whose vertexes were new
every frame: tracing them meant rebuilding acceleration structures every frame (20-31 ms at 1080p), so the path
tracer only ever saw flat walls. A relief mesh is built once, by background threads, and is ordinary static
geometry afterwards: the visibility buffer, ray traced shadows, GI, reflections and the path tracer use the same
triangles and a BLAS that is built once.

* **Heights**: `displacementMap <image>` (white = high, in the bump map's texture space) with
  `displacementParms <depth> <bias>` (depth in world units, defaults 2 and 0.5; the bias only matters with
  `r_vkReliefOutward 1`). Without one, `r_vkReliefAuto 1` integrates the normal map's slopes back into heights.
  `noDisplacement` keeps a material flat. They are worked out once per texture at level load and cached in
  `reliefcache/` under the save path; a newer image replaces its cache file. A real height map is better: a normal
  map has no steps in it, only slopes. Normal maps must be in the engine's convention, green towards
  the bottom of the image ("DirectX"); a green up ("OpenGL") map is lit upside down and gives wrong depth here.
  Painted normal maps don't add up to a surface (a bevel is often missing on one side), so the solver minimizes
  absolute instead of squared errors: the mismatch stays at that bevel and flat plates stay flat. The heights use
  two cells per texel where `r_vkReliefTextureSize` allows it, with contours smoothed by their curvature, so that
  slanted and round edges of small pictures don't come out as stairs.
* **Triangles where the shape is**: the height field is a right triangulated irregular network over one texture
  tile. Flat panels need a handful of triangles, bevels and bolts many. The error allowed is `r_vkReliefPixels`
  pixels at each point's distance from the camera.
* **Moving**: a mesh stays good while the camera is within a radius of where it was built for (a third of the
  distance, at least 64 units). Past that a new one is built in the background and the old one stays until it is
  there. Only the player's view asks for meshes; mirrors and cameras use what exists.
* **Into the surface only** by default: pushing walls outwards covered grilles, trims and signs modelled flat on
  them. Collision stays with the original brushes.
* **No cracks between surfaces**: outlines stay where they were and the relief fades in next to them over
  `r_vkReliefFade` units, since the neighbour knows nothing about this surface.
* **Budget**: over 90% of `r_vkReliefMaxTriangles` unseen surfaces go first, then every mesh is made coarser.
* Decals keep sticking: their depth tolerance grows by the view's deepest relief. Fog and blend lights test each
  pixel against the light volume on relief surfaces.

* **Props** (`r_vkReliefProps`): static models loaded with the level get the same, with every skin that was asked for.
  Instances share meshes, so a prop's mesh is made for a range of distances (up to 64 units, then doubling) instead
  of a camera position, and moving around builds nothing once the ranges in use exist. The depth is at most 0.3 of
  the thinnest place of a part, found by tracing rays through the model; sheets stay flat. Parts that use pieces of
  an atlas count their depth from the highest point of their own piece, and only shapes up to about a third of the
  image come out of an atlas' normal map. Without a height map, a curved part's depth stays within 5% of its
  radius, because such a normal map repeats roundness that the model already has. At most 60000 triangles per mesh, fewer when it covers
  few pixels. Props have a budget of their own (`r_vkReliefPropTriangles`), so they never make the walls coarser. `reloadModels` drops the props' relief
  until `reloadRelief`.

Cost: no work per frame for a still camera beyond drawing and tracing more triangles. About 45 bytes per triangle
in the pools (reserved for both budgets plus a quarter at start) plus the BLASes, 1 MB of system memory
per material, one BLAS build per new mesh.

Left out: animated models (monsters, characters), weapons, gibs, models over 50000 triangles per surface, models
that are first loaded in the middle of a level, decals, translucent, two sided, wind deformed and `polygonOffset` surfaces, bump maps with a texture matrix, and alpha tested ones unless
they have their own `displacementMap`.

## Mesh LOD

Fewer faces than the original far away (`r_vkMeshLod`, `vk_meshlod.cpp`): meshes of at least `r_vkLodMinTriangles`
get simplified levels (meshoptimizer, borders locked so neighbouring surfaces stay closed, each about half the
triangles of the one before) the first time they are far enough to use one, at most `r_vkLodBuildsPerFrame` per
frame. A surface draws the coarsest level whose geometric error stays under `r_vkLodPixels` pixels at its nearest
point. Static and skinned meshes alike (the levels are index lists over the same vertexes); the ray traced world
uses the same level, so shadows match. The view weapon is never simplified. Levels cost static index pool memory, at
most the original's index count again. `r_vkShowScene 1` prints the simplified surfaces.

## GPU skinning

Animated MD5 models are posed by a compute shader (`r_vkGpuSkinning 1`, the default; `0` = the original skinning on the CPU).

- The front end keeps the joints with the surface (`srfTriangles_t::pose`) and sets its bounds from the joints. `skin.comp` writes the posed vertexes into the view's dynamic vertex pool, where rasterization and the BLAS refits read them.
- The normals and tangents come from the posed triangles, with the same formulas as `R_DeriveTangents()`, so the shading stays the same.
- `tri->verts` of such a surface is out of date. Code that reads it calls `R_MD5_PoseOnCpu()` first, which skins once per pose. Bullet traces and new wounds do; overlays ask for single vertexes (`R_MD5_PosedVertex()`).
- Translucent surfaces, GUIs and materials with a deform stay on the CPU, as do models the game instantiates for itself.
- A mesh is packed after a few uses. The pool for the meshes starts at 4 MB and needs about 3 MB for a mesh of 50,000 triangles. `r_vkShowScene 1` prints how much was posed.

### Joints that keep their shape (`r_jointBlend`)

id's skinning puts a vertex between two bones at the average of the two places the bones would carry it to. Those
places lie on a circle around the joint and their average inside it, so a bent elbow or knee gets thinner (a ring of
skin at a 90 degree elbow keeps 71% of its radius) and a wrist or shoulder twisted half way round pinches to a point.
With `r_jointBlend 1` (default; `0` = the original, values between mix the two) the vertex goes to where the average of
the two motions carries it, which stays on the circle (dual quaternion blending, `idJointDualQuat`).

- It is an offset added to id's result (`idJointDualQuat::BlendOffset`), only for vertexes with more than one joint, and
  zero while their joints move as one. The same offset is added everywhere a vertex is posed: `skin.comp`,
  `idMD5Mesh::SkinSurfacesJob`, `R_MD5_PoseOnCpu`, `R_MD5_PosedVertex`. So shots, wounds, overlays, ray tracing,
  motion vectors and the bounds see the skin where it is drawn.
- The pose it measures from is the default pose of the model (`idRenderModelMD5::skinBind`). A model without any
  vertex on two joints (machines, doors) does no extra work at all.
- Left to id's blend: a body made fat or thin (`SHADERPARM_MD5_SKINSCALE`) and vertexes on a joint the game shrank.
- Cost: on the CPU one dual quaternion per joint and pose (0.003 ms for a monster of 100 joints, measured on a cloud
  machine), and about 75 ns for each blended vertex that is posed there; on the graphics card 32 more bytes a joint and
  about a hundred operations per blended vertex in the first pass of `skin.comp`.

## Performance options

| Cvar | Default | What it does |
|---|---|---|
| `r_vkClusterLod` | 1 | Distant level geometry and large props are drawn from coarser clusters of triangles. `r_vkClusterLodPixels` is the allowed error in pixels, `r_vkShowClusterLod 1` shows the levels. |
| `r_vkHalfResParticles` | 1 | Smoke, particles and other translucent layers that cover much of the screen are drawn at half resolution. |
| `r_vkGlassSharedRays` | 1 | Neighbouring pixels of glass share their reflection rays. |
| `r_vkGlassClean` | 1 | How much clean glass reflects. id's panes show their cube map only through a picture of smudges and in a dark color, which leaves next to nothing of a true mirror image. `0` = as before. Broken panes keep the mask, because there it is the shape of the shards. |
| `r_vkShadowMemory` | 1 | Pixels that are fully lit or fully in shadow for a light trace fewer shadow rays. |
| `r_vkBlasCompact` | 1 | Static ray tracing data is compacted after it was built. Not archived. |
| `r_vkOpacityMicromaps` | 0 | Rays through grates and fences skip most alpha tests on cards with `VK_EXT_opacity_micromap`. Needs a restart. Not tested on real hardware yet. |
| `r_vkSceneMaxMB` | 0 | How far the memory for level and model meshes may grow. 0 = a quarter of the card's memory, 1 = it never grows. Once the limit is reached, meshes that no view has had for 60 frames make room. The console says when it grows (`grew from`) and when it is full. |
| `r_vkReuseStatic` | 1 | The depth and overlay passes draw walls and props from the static pools instead of copying them to the graphics card for every frame. Not archived. |
| `r_vkDepthReuse` | 1 | The depth buffer of the view is taken from the visibility buffer instead of drawing the solid surfaces a second time. Surfaces that a later pass draws over with an equal depth test (fog, glow stages, overlay shaders, the weapon) are still drawn. Off in mirrors. Not archived. |
| `r_vkKeepPoses` | 1 | A posed monster stays on the graphics card until its pose changes (bodies at rest, distant monsters), and all monsters of a kind share one index list. 0 = pose and send them in every frame. |
| `r_monsterUpdateLod` | 1 | Monsters that are small on screen get a new pose 60, 30, 20 or 15 times a second, those off screen 30 or 15 times. They still move in every frame. 0 = every monster in every frame, higher = starts closer. |
| `r_fastModelTrace` | 1 | Traces against animated models (sight and attack checks, bullets) pose and test only the groups of triangles near the line, straight from the joints of this tic, and don't wait for the render thread. 0 = pose the whole drawn model and wait. 2 = do both and print every difference. The poses of the last 96 traced models are remembered, because in a crowd many monsters look past the same one in one tic. |
| `r_keepDecals` | 1 | Blood stains and bullet holes that didn't change for 30 frames get a surface of their own per entity and material, uploaded once. Before, every frame copied all of them again. Costs one more copy of their vertexes in memory. 0 = copy them in every frame. |
| `r_monsterFullRate` | 16 | In a crowd, this many monsters (the largest on screen) move in every frame, as many again 30 times a second and the others 20 times. 0 = no limit. |
| `r_vkLodRays` | 4 | Monsters off screen, seen only as shadows or in reflections, may be this many times coarser. 1 = as on screen. |
| `r_vkPoseClusters` | 1 | Animated monsters are split into clusters like walls and props, so parts that are off screen, turned away or hidden aren't drawn. Needs `r_vkKeepPoses 1`. Costs a small compute pass per new pose. Not archived. |
| `r_movingLightLists` | 0 | 0 = a moving light (the flashlight) uses whole walls and props instead of cutting a list of the triangles it touches on the processor; the graphics card culls them anyway. So does every light for props and 3D walls of 256 triangles and more. 1 = cut the lists as before. |
| `r_vkAsyncBlas` | 1 | Ray tracing structures are built on the compute queue while the graphics queue draws the visibility buffer and the materials. Without a separate compute queue nothing changes. Not archived. |
| `r_vkLightVolumes` | 1 | A 16x16 pixel light tile leaves out lights whose volume none of its pixels is in. Same picture. Not archived. |
| `r_vkLightAreas` | 1 | No shadow rays between surfaces of the level and lamps whose light can't get there through the doorways. Doors count as open. Not archived. |
| `r_vkPackedVertexes` | 1 | Vertexes of walls, props and monsters take 36 instead of 60 bytes on the graphics card. Needs `vid_restart`. |
| `r_vkHalfFloats` | 1 | 16-bit maths in the filters of soft shadows, reflections and bounce light. Those three shaders exist twice (`shaders/half.glsl`). 1 = only on RTX 2000 cards, which issue it at twice the rate of 32-bit maths; other cards run the 32-bit shaders. 2 = on every card that can, for tests. 0 = never. The gain has not been measured on a card yet. Needs `vid_restart`. |
| `r_vkMeshCopyKB` | 2048 | The meshes of the next rooms are copied to the graphics card before the player gets there, this many KB per frame, and so are new meshes that only the bounce light and mirror images see. What is on screen or throws a shadow into it is never held back. Costs a few milliseconds of the render thread while there is something to copy. 0 = everything in the frame that first needs it. |
| `r_vkMeshAheadRooms` | 3 | How many doorways ahead, closed doors included. 0 = none. `r_vkShowMeshCopies 1` prints what is copied. |
| `r_vkKeepScene` | 1 | Of the instance, surface and geometry tables only the 4 KB blocks that changed since the last view are sent. Materials and static shadow casters are worked out once per view. Same picture. |
| `r_useConstantMaterials` | 1 | Materials without time, sound or entity values are evaluated once when they are loaded. The setting is Doom 3's own, but never had an effect: the parser didn't set its flag. Not archived. |
| `r_vkSubviewScissor` | 1 | A mirror's view is drawn and lit only where the mirror shows it, not at the size of the screen. |
| `r_cameraViewRate` | 30 | How many times a second a security camera's picture is drawn again. 0 = in every frame. |
| `r_cameraViewFit` | 1 | A camera's picture gets half or a quarter of its size when its monitor is small on the screen. |
| `r_vkSwapHistory` | 1 | Fog, screen probes and reflections of the last frame change places with this frame's instead of being copied. Same picture. |
| `r_vkFSR` | 0 | AMD FSR 3.1 upscaling: 1 native, 2 quality (67%), 3 balanced (59%), 4 performance (50%). `r_vkFSRSharpness` sharpens. In the launcher (Graphics) and the F10 menu (Video Options); the launcher only sets it once it was changed there. |
| `image_streamMode` | 2 | Texture streaming: 0 off, 1 always, 2 only on cards with less than `image_streamSmallCardMB` of video memory. Where images start small, they are compressed even if the Ultra preset turned compression off; `image_showStreaming 1` prints the state. |

## Stage 12 (cutover): what changed

The Vulkan renderer is now the only renderer. Before the OpenGL renderer was deleted, the features that
only it had were ported:

* **Blend layers** (`r_blendLayers`, painted material layers): the material pass reads the paint volume
  as a 3D texture and mixes the layers' bump, diffuse and specular maps by the painted weights, with the
  height sharpening of `blendContrast` and the wetness channel. `r_showBlendLayers 2` tints the weights.
* **Skin subsurface scattering** (`r_sss` and its CVars): skin pixels are marked in the G-buffer by the
  material pass; two separable blur passes after deferred lighting (`vk_sss.cpp`) scatter only the
  diffuse light of those pixels. Cost: the two passes, which only do work on skin pixels.
* **Virtual texturing** (`r_virtualTexture`, `vt_*`): `VirtualTexture.cpp` keeps the streaming, the page
  cache layers go through the GL texture emulation, the page tables are one storage buffer
  (`vk_vt.cpp`), the material pass samples them and writes the page feedback, which is read back when
  the frame has finished.

Then the OpenGL renderer was removed:

* Deleted: the ARB2 back end (`tr_backend`, `tr_render`, `draw_common`, `draw_arb2`), its post-processing
  (HDR, bloom, TAA, SSAO, SSR, motion blur, dynamic resolution), shadow maps, clustered forward, PBR,
  mesh decals, GLSL ray tracing, GPU skinning, GPU culling, draw merging, bindless, GPU light culling,
  GPU deforms, GPU shadow volumes and GPU particles. The Vulkan renderer has its own version of each.
* The few helpers that the front end and the Vulkan back end still use (texture matrices, the ARB
  program name table, shadow caster lists, the decal material test, the `r_sss*` CVars) moved to
  `renderer/RenderCommon.cpp`. Stencil shadow volumes are no longer built: every light keeps its
  caster list for the ray traced shadows.
* The window and startup code (`sys/glimp.cpp`, `R_InitOpenGL`) only create the Vulkan renderer;
  `r_backend` is gone. Textures still load through the `qgl` texture calls, which the GL texture
  emulation (`vk_glemu.cpp`) implements.
* The old Windows MFC editors (Radiant, GUI, material, particle, sound, PDA, script and AF editors) drew
  with OpenGL and were removed; the in-engine Forge editor replaces them. The script debugger stays.
* `renderbumpFlat` needed the OpenGL renderer and now prints that it is unavailable; `renderbump` still
  works (its progress display is gone).
* Configuration.md and the feature documents were updated; the documents of features that only existed
  in the OpenGL renderer (bindless and draw merging, GPU culling, GPU compute passes) were removed.

Not drawn yet: debug lines, text and polygons from the game. The game still records them
(tr_rendertools.cpp); drawing them is a follow-up. The debug overlays of the old back end (`r_showTris`,
`r_showLights`, `r_showTrace`, ...) are gone, and so are their cvars.
Liquid ripples were fed to the ARB programs of custom materials; the Vulkan material pass doesn't read
them yet.

Tested: every touched file compiles on its own (engine and dedicated server configurations); the blend
layer, SSS and virtual texture passes passed headless tests against CPU references in the container.
Not yet built as a whole or run in game.

## Image cache

The remaster mod's levels took about a minute to load against about seven seconds for the original game. Its 11,138 upscaled `.tga` textures (20.8 GB) were decoded, mipmapped and compressed again on every load. Disk reads weren't the problem: they sit on a fast NVMe drive.

- **First load of an image:** decode as before, then encode every mipmap level as BC1 (opaque `DXT1` requests) or BC3 (everything with alpha, including the `RXGB` normal maps). The encoder (`vkbc::EncodeRowsRefined` in `vk_bcencode.h`) refines the endpoints by least squares; block rows are spread over the job system's workers. The blocks are uploaded directly (no GPU encode pass) and written to `imagecache/<image>.ktx2` under `fs_savepath`.
- **Later loads:** read the file and upload it as it is, about a quarter of the decoded size in video memory with mipmaps included. The I/O threads read and unpack ahead (`image_prefetch`).
- **Validity:** the file stores a key of the requested depth, clamp mode and the `image_useCompression`, `image_useNormalCompression` and downsize cvars. It is used when the key matches and the file is not older than the image's sources (all files of an image program). When the sources are gone, any cache file of the image is used whatever its key, so a mod can ship the cache in a `.pk4` (stored, not deflated) without its source images.
- **Uncompressed images** (`image_useCompression 0`, `image_useNormalCompression 0`, `highquality`, fonts, `r_vkCompressTextures 0`) are cached as RGBA8 levels: no smaller, but the decode and mipmapping are skipped. Not cached: image functions and cube maps.
- **Normal maps:** use `image_useNormalCompression 2` (the default). The Vulkan shaders always read RXGB (x in alpha). Value 1 used to skip that swap unless the palettized path existed, which it never does under Vulkan; it now swaps too.
- **`buildImageCache`:** parses every material and the images under `guis/`, `gfx/` and `fonts/`, loads each image that isn't loaded (purging it again afterwards) and writes `imagecache/uncached.txt`, the images that have no cache file. A mod that drops its source images has to keep the sources of those.
- **Cost:** the first load of each image is slower (about 75 MB/s of source pixels per core); the cache takes about a quarter of the decoded images' size on disk. `EndLevelLoad` prints how many images came from the cache and how long they took.

### KTX2 files

`neo/renderer/ImageCacheFile.cpp` reads and writes both kinds of cache file. A `.ktx2` holds the same blocks as a `.dds`, packed without loss, so it changes the size on disk and the loading time, not the picture, the video memory or the frame rate.

- If there is a `.ktx2` and a `.dds` of one image, the one that comes first in the search path counts; in the same folder or pack the `.ktx2`.
- **Accepted:** a flat texture with power of two sides up to 16384 and all mip levels down to 1x1, in BC1, BC3, BC7 or RGBA8 (UNORM or SRGB, read the same way), packed with Zstandard or not at all. Basis Universal (ETC1S, UASTC) is not supported: BC1 and BC3 already are what the card reads.
- **Normal maps** are stored RXGB as below and carry `KTXswizzle` = `agb1`. Without that value a file counts as a colour map.
- **`D3Rcache`** in the key/value block is ours: `1 tool <depth>` in files made by a tool, `1 <key> <depth> <hash> <GL format>` in files made by the engine.
- **Convert a pack:** `python3 tools/d3r/ktx2.py in.pk4 out.pk4` turns every `.dds` below `imagecache/` into a `.ktx2` and checks that the blocks are the same. The new pack needs an engine with KTX2.

### Image cache files written by tools

The rules for a `.dds`. The name, the normal maps, the sizes and the age work the same for a `.ktx2`.

The remaster installer builds the cache offline, without launching the game. The engine accepts such files when they follow these rules:

- **Name:** `imagecache/` + the image name mapped like `idImage::ImageProgramStringToCompressedFileName`, without its leading `dds/`.
  - The first four `/`, `\` or `(` become `/`; later ones become a space.
  - `< > : | " .` become `_`.
  - A space right after a `/` is dropped, `)` and `,` are dropped, and `.dds` is appended.
  - Example: `textures/base_wall/foo` gives `imagecache/textures/base_wall/foo.dds`.
  - The image name is exactly the string in the material: the stage's map, including any image program, without the file extension the material gives.
- **Header:** the `DDS ` magic, then a standard 124-byte header with `dwFlags` including `DDSD_MIPMAPCOUNT`, and a full mip chain down to 1x1, largest first, no padding.
- **Pixel format:**
  - `DXT1` (opaque) or `DXT5` FourCC; or
  - uncompressed RGBA8 (no FourCC, `DDPF_RGB|DDPF_ALPHAPIXELS`, 32 bits, bytes in R, G, B, A order) with `dwReserved1[5]` = the GL internal format (`0x8058` GL_RGBA8).
- **`dwReserved1`:**
  - `[0]` = `'D3IC'` (0x43493344, little endian)
  - `[2]` = the depth: 0 specular, 1 diffuse, 2 default, 3 bump, 4 high quality
  - `[6]` = `'TOOL'` (0x4C4F4F54)
  - the rest 0
- **Normal maps** (`bumpmap` stages, depth 3) must be stored RXGB: the source's x (red) moved to alpha, red cleared, then encoded as DXT5. A normal map request only takes a file with depth 3, and other requests only take files without it.
- **Sizes:** power of two, as the engine would resample: each side rounded down to a power of two by box filtering. The engine skips levels above the downsize limits itself.
- **Staleness:** a file older than its source image is ignored, so write the cache after the sources, or drop the sources (`.pk4` timestamps count).

## Source layout

* `neo/renderer/Vulkan/vk_public.h`: everything the rest of the engine calls.
* `vk_device.cpp`: instance, device, swapchain, frames, stream buffers.
* `vk_common.cpp`: the calls every pass starts with: load a shader, describe a layout, make a pipeline, a buffer or an image, keep binding sets.
* `vk_glemu.cpp`: GL texture emulation and the bindless texture table.
* `vk_backend.cpp`: executes the render command list (views, copies, present), level pipelines.
* `vk_graph.cpp`: frame graph, parallel recording, async compute submission, dynamic resolution.
* `vk_scene.cpp`: GPU scene (geometry pools, meshlets, instances, persistent IDs).
* `vk_visbuffer.cpp`: two phase culling, visibility buffer raster, HZB, debug view.
* `vk_material.cpp`: material classification and VRCS, compute material evaluation, decals, G-buffer update.
* `vk_decals.cpp`, `vk_level_decals.cpp`: decal volumes and the level's decals by number.
* `vk_weather.cpp`: dust, grime and rust added to the G-buffer.
* `vk_raytrace.cpp`: BLAS cache and per frame builds, per frame TLAS.
* `vk_lighting.cpp`: light list, light tiles, SSDO, deferred lighting, composite.
* `vk_forward.cpp`: forward interactions of translucent surfaces (stage 6).
* `vk_gi.cpp`: light grid, irradiance volumes, radiance cache, final gather, volumetric fog (stage 7).
* `vk_particles.cpp`, `vk_particles.h`: particle collisions with the ray tracing world (stage 7b), aimed trails.
* `vk_embers.cpp`, `shaders/ember_sim.comp`: embers of burning bodies. `shaders/particle_light.comp` (pass in `vk_gi.cpp`): the light of lit particles.
* `vk_gas_effects.cpp`, `vk_gas.cpp`, `vk_gas.h`, `shaders/gas_*`: volumetric smoke, gas and fire.
* `vk_reflections.cpp`: reflection probes, screen space and ray traced reflections, resolve (stage 8).
* `vk_post.cpp`: jitter, temporal upscale, motion blur, exposure, bloom, tone map, final pass (stage 9).
* `vk_pathtracer.cpp`: ReSTIR direct light, path tracing, denoiser, compose (stage 10).
* `vk_glow.cpp`, `shaders/glow_*`, `shaders/pt_glow.comp`: glowing surfaces as lights of the path tracer (stage 10).
* `vk_rayqueries.cpp`: batched GPU ray queries for game and engine (stage 11).
* `vk_deform.cpp`: GPU sway and flutter deformation (stage 11).
* `vk_skin.cpp`, `neo/renderer/GpuSkinning.cpp`: skinning of animated models in a compute shader.
* `vk_fsr.cpp`, `neo/libs/fsr3upscaler`: FSR 3.1 upscaling (AMD FidelityFX SDK shader headers, MIT, `LICENSE.txt`).
* `vk_clusterlod.cpp`, `vk_halfres.cpp`, `vk_blascompact.cpp`, `vk_micromap.cpp`: cluster LOD, half resolution translucency, BLAS compaction, opacity micromaps.
* `vk_relief.cpp`, `neo/renderer/ReliefMesh.cpp`: real 3D meshes from height and normal maps for map surfaces and static models; `vk_meshlod.cpp`: simplified mesh levels.
* `neo/renderer/MarsSky.cpp`, `vk_sky.cpp`, `shaders/sky*`: the sky, sun, dust and storms of Mars.
* `neo/renderer/RoomTemperature.cpp`, `vk_temperature.cpp`, `shaders/room_temperature.glsl`, `frost_surface.glsl`, `room_shimmer.frag`: the temperature of each room, frost and shimmering air.
* `vk_sss.cpp`: skin subsurface scattering; `vk_vt.cpp`: virtual texture page tables (stage 12).
* `neo/renderer/RenderCommon.cpp`: back end globals and helpers shared by the front end and the Vulkan renderer (stage 12).
* `neo/framework/PhysicsService.h`, `neo/framework/JoltPhysics.cpp`: the Jolt Physics service; `neo/game_shared/physics/JoltWorld.cpp`: its game side (stage 11b).
* `neo/libs/meshoptimizer`: meshlet building (MIT, `README.dhewm3.txt` lists the version).
* `vk_imgui.cpp`: Dear ImGui drawing.
* `shaders/*.vert|frag|comp`: GLSL sources (`scene.glsl` mirrors the GPU scene structures; `pbr_brdf.glsl` is generated from `renderer/PBRShading.h`). `shaders/compile_shaders.py` regenerates `vk_shaders.cpp` with
  `glslangValidator` (only needed after changing a shader).

## Quake 4 render options (Vulkan)

Read only under the Quake 4 game profile (the game fills `renderEntity_t::q4`, `renderLight_t::q4` and the engine sets `renderView_t::q4.viewFlags`); Doom 3 is unchanged.

| Option | Vulkan behaviour |
|---|---|
| Portal sky (`Q4VIEW_PORTAL_SKY` view, `portalSky` materials) | The sky view's finished picture is copied (`_vkPortalSky`) and drawn in screen space into the primary view's `SS_PORTAL_SKY` surfaces after the composite, in place of their own stages. The sky view never becomes the history view. |
| `noDynamicShadows` light | Shadow rays use the instance mask `VK_RT_MASK_WORLD_SHADOW`, which only static world geometry has. |
| `shadowLODDistance` | An entity farther than this from the view casts no ray traced shadow (it stays visible to GI and reflections). |
| `suppressLOD` | The mesh LOD never swaps the entity's surfaces for a simplified level. |
| `overlayShader` | The overlay copy of a surface (`DSF_Q4_OVERLAY`) stays out of the visibility buffer and draws on the stage path over the base surface (depth test passes on equal depth). |
