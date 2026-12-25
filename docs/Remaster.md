# Doom 3 Remaster features

> **2026-12-23: the remaster installer is gone.** At the user's request the generator tool
> (`tools/remaster/d3remaster.py`, `install_d3remaster.bat`, `run_d3remaster.bat`, the AI upscaler,
> texture cache, packer, gore texture and subtitle scripts) and every mod it had installed were deleted.
> The user is remaking the assets themselves; they will be put together into an all-in-one mod later,
> from files and instructions the user provides. The game and engine code described here (gore, limb
> damage, corpses, options, HUD, survival balance) stays; sections about the installer describe the
> removed tool and are kept only for reference.

Every feature here is off by default (the default cvars play and look like the original release),
except the gore: since 2026-12-23 heavy gore is on by default in the standard game (`g_gore` 3,
wall runs, ceiling drips, dismemberment, limb damage, red mist, kept corpses, headshots kill humans). Nothing in this repository contains id Software game data; tools that derive
files from the game work on your own copy and write into a separate folder that is for your
own use only.

## Gore (`g_gore`)

Brutal-style gore built only from the blood the game data already defines for each monster
(`mtr_splat_<surface>` decals and `smoke_wound_<surface>` particles in the entityDefs), so it
looks like the stock blood and never appears on things that don't bleed (bots, metal).

| cvar | default | meaning |
|---|---|---|
| `g_gore` | 3 | Gore Amount slider in the Game options: 0 = off (original), 1 = standard, 2 = 2x, 3 = 4x, 4 = 8x, 5 = 16x the blood. Counts scale with the amount, lengths and pool sizes with its square root; budgets grow up to 4x |
| `g_goreSprayCount` | 30 | blood drops thrown per hit (times `g_gore`) |
| `g_goreSpraySpeed` | 360 | launch speed of the drops |
| `g_goreSplatSize` | 20 | average splat size |
| `g_goreWoundBleedTime` | 12 | seconds a wound keeps dripping (0 = off) |
| `g_goreWallRuns` | 1 | chance that blood on a wall runs down it |
| `g_goreBodyRuns` | 1 | chance that a wound sends blood running down the side of the body (overlay on the model, grows over about a second; needs `g_goreTextures`) |
| `g_goreWetBlood` | 1 | lit blood decals (`d3remaster/gore/wet/*`): diffuse with coverage in alpha, a thickness normal map, a wet specular map and `pbrParms` roughness 0.12-0.18, blended into the G-buffer by the Vulkan decal pass, so blood takes the light and reflects; dark where the room is dark. 0 = the unlit stains |

The installer also rebuilds the levels' own unlit blood decals (`textures/decals*` named blood or splat, one filter or blend stage) as lit wet decals: `textures/d3remaster/wetdecals/*_d.tga` (dark red, coverage in alpha from the original image), `_n.tga` (thickness), the gore `wet_s.tga` specular and `pbrParms 0.15 0`. `--no-wet-decals` keeps them unlit.
| `g_goreCeilingDrips` | 1 | chance that blood on a ceiling drips from it |
| `g_goreCeilingSplash` | 0.8 | chance that a hit throws blood onto the ceiling above it (gibbing always does) |
| `g_goreWoundDripRate` | 3 | how much faster wounds drip than in the first version |
| `g_goreGibScale` | 4 | how much more blood a gibbing throws |
| `g_goreMaxDrops` | 1536 | drops in flight at most |
| `g_goreMaxDecalsPerFrame` | 64 | decal projections per frame at most (CPU cost) |
| `g_goreDripParticle` | "" | particle shown at drips (empty = the monster's wound particle) |
| `g_goreTextures` | 1 | use the mod's own blood textures (below) in place of the monster's splat |

What happens with `g_gore 1`: every hit sprays ballistic blood drops along the shot, back at
the shooter and upwards; they splat where they land. Splats on walls can run down the wall as
streaks and drip off ledges; splats on ceilings drip onto the floor below. Wounds keep pumping
the stock wound particle and drip from the moving body for a while. Gibbing throws a large
burst and leaves a pool. Everything is a client side visual: it uses its own random
generator, is not saved in savegames and is cleared on map change. `g_bloodEffects 0` turns it
off as well.

Cost: one trace per drop per frame and up to `g_goreMaxDecalsPerFrame` decal projections per
frame while blood is flying; nothing with `g_gore 0`. The amounts were tripled after the first
version (closer to Brutal Doom): up to 1536 drops in flight and 64 decals a frame, so a firefight
costs about three times the CPU of the first version. Lower `g_goreSprayCount` to trade blood for speed.

### 3D blood (`g_bloodFluid`, default 1)

Wounds, stumps, spilled guts, severed limbs and gibbed bodies pour real fluid: particles that fly, pool,
run down walls and stairs, hang from ceilings until they drip, and flow over doors, lifts and corpses. Wherever
it touches, it leaves the blood decals above, which stay after the fluid has dried. Wounds follow their
bone, pour, and spray in pulses until the body has run dry, dead or alive. `neo/framework/fluid/FluidSim.*` is the simulation and the surface mesh,
`neo/framework/FluidService.*` its threads and render models, `neo/game/BloodFluid.*` the wounds. It needs
the material `d3remaster/gore/fluid` of the current gore pack; with an older pack it stays off and says so in
the console.

| cvar | default | |
|---|---|---|
| `g_bloodFluid` | 1 | 3D blood on (needs `g_gore`) |
| `g_goreOldBlood` | 0 | 1 = also the older effects below: sprayed splats, streaks on walls and bodies, ceiling stains, drips, blood particles, the stock splats and wound marks |
| `g_bloodFluidPour` | 0.5 | how much a wound pours; grows with the square root of the gore amount too |
| `g_bloodFluidMaxDrops` | 8192 | particles at most; when it gets full, the oldest resting blood dries up at once (its decals stay) |
| `g_bloodFluidStepTime` | 10 | ms; when a step takes its threads longer, the particle limit goes down by itself |
| `g_bloodFluidJets` | 1 | strength of the pulsing sprays out of wounds; 0 = wounds only pour. Up to 4 per body and 12 in all, the newest wounds first |
| `g_bloodFluidStayTime` | 30 | seconds resting blood stays 3D |
| `g_bloodFluidDetail` | 0.8 | cell size of the surface mesh, about a unit |
| `g_bloodFluidDecals` | 24 | decals per frame; more wait in a queue; 0 = the fluid leaves no decals |
| `g_bloodFluidDebug` | 0 | prints particles, vertices and time every second |

The 3D blood is the only blood: every hit on something that bleeds feeds it, and the sprays, splats and streaks
described further down only show with `g_goreOldBlood 1`, or when the fluid can't run (older gore pack).

The simulation runs on up to six threads of its own and the game never waits for it: when it can't keep up,
the blood gets slower, not the game. `bloodFluidTest [flow] [seconds]` pours blood where the player looks.
Code that opens a wound calls `bloodFluid.AddWound` / `Burst`. Living monsters don't stop the fluid (their clip
model is one box around the whole body), and the fluid casts no shadow.

### Holes and bodies cut in two (`g_carve`, default 1)

Every bullet, claw, blade and explosion that hits a monster takes a real piece out of its mesh: a sphere, a
box or a blade shape, placed at the impact and pushed in along the shot, with a flesh wall inside (material
`d3remaster/gore/carve_flesh`). The monster gets its own copy of the model, so the hole is the same in the
image, the shadows, the ray and path tracer and for the next shot, which can pass through it. Holes on the same
spot in one frame (shotgun pellets) become one bigger hole.

Around the hole, blood is splattered over the skin and clothes, longer in the direction of the shot. It follows
the body's own surface, so it moves with it, and it uses the same wet blood shading as the other decals. The rim
is a swollen, torn lip of flesh instead of a clean edge, and holes in the chest show the ribs: they follow the
shape of the monster's own skin, and the ribs that were hit are broken off. The layout (blood picture placed in the
space of the hole, anatomy in the gap) follows Valve's GDC 2010 talk on the wounds of Left 4 Dead 2; the meshes
are generated and the textures are ours (`tools/remaster/gore/make_wound_textures.py`). It needs the current gore
pack.

When a hole eats through a bone, the body is cut there: both ends get a stump with broken bone and the
part that came off is an entity of its own (`idCarvedPiece`) with the ragdoll bodies of that part. It can be
shot, holed and cut again. The living lose only arms this way; a neck, leg or waist is cut once the monster
is dead, or when limb damage (below) takes the limb. Bosses (`finalBoss`) keep their limbs, players are never
carved. The pieces stay, like the corpses. Every hole and cut pours 3D blood.

| cvar | default | |
|---|---|---|
| `g_carve` | 1 | holes on; 0 is the old behaviour (single player only) |
| `g_carveSplit` | 1 | bodies come apart where a hole goes through a bone |
| `g_carveScale` | 1 | size of the holes |
| `g_carveBlood` | 1 | reach of the blood splattered around a hole, 0 to 2; 0 = the older single stain |
| `g_carveDetail` | 1 | torn edges and ribs; 0 = plain holes |
| `g_carveLiving` | 1 | living monsters get holes too, not only the dead |
| `g_carveBoneThickness` | 0.35 | how far past the bone a hole has to reach to cut it, as a share of the limb's thickness; lower = bodies come apart sooner |
| `g_carveMinDamage` | 4 | weaker hits leave no hole |
| `g_carveMaxHoles` | 40 | holes per body |
| `g_carveMaxPieces` | 48 | parts lying around at once; past that, bodies only get holes |
| `g_carvePerFrame` | 1 | holes started and put into bodies per frame; the rest of the hits wait |
| `g_carveThread` | 1 | cut on a thread of its own; 0 = in the frame of the hit |
| `g_carveDebug` | 0 | prints every hole and cut, and the time they take |

Defs: a damage def can set `carve_radius` and `carve_shape` (`sphere`, `box`, `blade`); a monster `carve 0`,
`dismember 0`, `mtr_carve_flesh`, `mtr_carve_stump`, `mtr_carve_bone`, `mtr_carve_blood` and
`carve_ribs 0` (no ribs in its chest). `carveTest [radius] [sphere|box|blade] [entity]` cuts a
hole where the player looks.

The mesh work runs on a thread of its own (`g_carveThread`), so a hole shows up a frame or two after the hit and
a split body another one or two later. The game thread only copies the model for it and puts the result in: 0.7 ms
on average and 1.8 ms at most in a test with 30 holes in one body, against 21 ms and 94 ms with `g_carveThread 0`
(build container, software Vulkan; the renderer's upload of the new mesh is not in these numbers).
A few thousand more triangles on that monster,
with limits per body. A monster without holes costs nothing extra to draw; one with
holes no longer shares its model with others. Savegames store the list of holes, not meshes, and cut them again
on load. Code: `neo/renderer/CarveMesh.*` (geometry), `ModelCarve.*` (engine side), `neo/game/Carve.*`.

Realistic blood textures (`g_goreTextures`, also in F10 > Game Options): our own images (made
for this project, CC BY-NC-SA 4.0) in `mods/d3remaster/textures/d3remaster/gore`, made from the
source images by `tools/remaster/make_gore_textures.py`, with materials in
`materials/zz_d3remaster_gore.mtr` and particles in `particles/zz_d3remaster_gore.prt`. With it on,
only red blood is replaced (a splat material named `*splat*` or `*blood*`): big splats on floors
become one of four pools, single drops leave small drop splats, ceilings get a soaked stain with
hanging drips, a drop that hits a wall leaves one streak decal turned to run down the wall (instead
of the chain of round splats), drips are a single falling drop, and hits and pumping wounds throw a
spurt of droplets with a short spray along the wound. The installer (tool 1.16) packs these files into
`<Doom 3>/base/zz_d3remaster_gore.pk4`, so the standard game gets the new blood too (and the mods
see it through base); without that pk4, or with `g_goreTextures 0`, the stock splat is used. The stump caps and the tiling wet blood are defined (`d3remaster/gore/stump_human`,
`stump_demon`, `wet`) for the Blender limb stubs; no code uses them yet. Cost: the same number of
decals as before; the spurt adds about 30 particles per hit.

Ceilings: drops thrown at `g_goreSpraySpeed` only rise about 60 units, so the upward spray is now
launched fast enough to reach the ceiling above the hit (traced, up to 512 units), and
`g_goreCeilingSplash` paints the ceiling straight above some hits (every gibbing), which then drips.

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

## Survival balance, pistol and headshots

| cvar | default | d3remaster | meaning |
|---|---|---|---|
| `g_ammoPickupScale` | 1 | 0.5 | ammo from pickups (boxes, clips on the floor, dropped by enemies); at least 1 |
| `g_enemyDamageScale` | 1 | 2 | damage enemies do to the player, on top of the skill level's own scale, so harder skills stay harder |
| `g_pistolDamageScale` | 1 | 1.5 | pistol damage |
| `g_headshotScale` | 1 | 2 | damage of the player's hits on an enemy's `head` damage zone (singleplayer) |
| `g_oneHeadshotKill` | 1 | 1 | (was `g_headshotKill`, which old configs keep off) one head hit by the player kills a human enemy at once: entity defs whose name starts with a prefix in `g_headshotKillClasses` (`monster_zombie monster_zsec`), never imps or demons; a def can set `"headshot_kill" "0"`/`"1"` |
| `g_bleedDamage` | 0.5 | 0.5 | enemies bleed: after a hit that leaves a wound they lose this share of its damage again, until they die or the wound dries up (0 = off). Not friends, bots or final bosses; a def can set `"bleed_damage" "0"` |
| `g_bleedTime` | 14 | 14 | seconds a wound bleeds, fast at first, like the 3D blood that pours out of it |
| `g_bleedLimb` | 0.6 | 0.6 | blood lost with a limb, as a share of the enemy's full health |

## Exploration (`neo/game/RemasterExplore.cpp`)

Searching the levels pays off, and skipping the lockers, cabinets and PDAs leaves the player short,
without any level edit (level design stays with the mapper). Single player only; every default is
the original game and the mod's `default.cfg` turns it on. All of these are in the F10 settings
menu, Game Options, "Survival and Exploration".

| cvar | original | d3remaster | what it does |
|------|----------|------------|--------------|
| `g_pathSupplyScale` | 1 | 0.5 | ammo, health and armour of open pickups on the main path |
| `g_stashSupplyScale` | 1 | 2 | the same for items in lockers, storage cabinets and gun racks |
| `g_enemyDropScale` | 1 | 0.5 | items monsters drop (the zombies' clips and shells) |
| `g_lateGameSupplyScale` | 1 | 0.75 | extra factor for path pickups and drops on the levels in `g_lateGameMaps` (Delta 4 onwards, Hell, the caverns; ROE's Erebus 6, Phobos 3 and 4, Hell) |
| `g_logMaxHealthBonus` / `g_logMaxHealthCap` | 0 / 50 | 2 / 50 | maximum health for every PDA and video disc found, up to the cap |
| `g_logHealBonus` | 0 | 10 | health restored when a new PDA or video disc is found |
| `g_healthStationScale` | 1 | 0.5 | charge of the health stations (from the next level start) |
| `g_healthStationNeedsPDA` | 0 | 1 | stations stay offline ("Find a PDA in this area") until a PDA of the level is picked up; levels without a PDA keep their stations |
| `g_bossHealthScale` | 1 | 1.5 | health of `monster_boss_*` |

`g_ammoPickupScale` (0.5 in the mod) applies on top, so main path ammo is a quarter of the
original and locker ammo the original amount; health and armour are half and double. Stash items
are found when a level spawns: items that must be triggered first (cabinet contents), items inside
an `env_storagecabinet`, and items at gun racks, peg mounts and wall cabinet or locker doors. A
mapper can set `"d3r_stash" "1"` or `"0"` on an item to decide it. Weapons, keys and PDAs are never
scaled. The console prints how many stash and path items a level has.

## Dismemberment (`g_dismember`) and burn-away (`g_burnAllEnemies`)

Damage each limb takes (the def's `head`, `left_arm`, `right_arm` and `legs` damage zones) is added
up on the enemy. Once it is dead, a limb that took `g_dismemberDamage` (60) comes off: the animator
shrinks the limb's top joint and everything below it into the cut (`idAnimator::CollapseJoint`, also
on ragdolls), and the gore layer sprays blood from the stump, which keeps dripping. Only defs that
bleed flesh and can be gibbed take part (`"dismember" "0"/"1"` overrides). The severed joints are
kept in the spawnArgs, so savegames keep them without a format change.

Since the limb damage work, every monster with head, arm or leg damage zones takes part (most stock
defs, the imp and the bosses included, set neither `mtr_splat_flesh` nor `gib`, so the first rule
left them out); `"dismember" "0"` still turns it off for a def.

### Explosions (`g_goreExplode`, default 1)

`1` (default, since 2026-12-24) tears the body open and leaves it where it fell: the blood burst, some
limbs torn off with their stumps, the guts spilled. With `g_keepCorpses` the stock overkill gib does the
same instead of hiding the body, and the dead bodies placed in maps only get the blood. `2` is the red mist
below, which removes the body; saved configs hold `1`, so nobody gets it back by accident. `0` = original.

With `2`: splash damage (barrels, rockets, grenades: `idGameLocal::RadiusDamage`, or a damage def with a
`radius`) of at least `g_goreExplodeDamage` (40) that leaves an enemy dead, or hits its corpse, bursts
it: the stock gib runs (sound, gib models where the def has them, removal), the body is hidden, the
gore layer throws the gib burst twice over plus a cloud of spurt particles (the stock blood decal
when neither the enemy nor the explosion has a splat), and the head, both arms, both legs and the
guts fly out of the blast as bleeding physics pieces (the limb damage gibs). Bots (`"dismember" "0"`)
are left to the stock code.

### Guts (`g_guts`, default 1)

Intestines pour out of a monster when its belly took `g_gutsHealth` of its full health (chest hits count
half), when a shot into the body kills it, and when its body is torn in half. More come out with more damage,
three times per monster at most. The strands hang in the wound, so a monster that still walks drags them
along, and one of them is a loop with both ends in the wound. Explosions throw them. Works without `g_dismember` and `g_limbDamage`.
A def can name its own with `def_guts`; `bleed 0` or `dismember 0` means no guts.

| cvar | default | |
|---|---|---|
| `g_guts` | 1 | guts on |
| `g_gutsHealth` | 0.1 | damage to the belly before they come out, as a share of full health |
| `g_gutsCount` | 3 | strands at a time |
| `g_gutsMax` | 24 | strands in the level; the oldest goes when there are more |
| `g_gutsJoints` | `waist stomach belly hips ...` | joint names that count as the belly |
| `g_gutsGib` | `d3remaster_gibs_intestines` | the entityDef; the stock `moveable_item_left_waist_pork` when it is missing |

They replace `g_gutDamage`, `g_gutJoints` and `g_gutGib`, whose old values live on in saved configs. The strands
are ropes with physics of their own (`Guts.cpp`): only the level stops them, not bodies, and shots pass through.
Cost: about 0.04 ms of CPU time per moving strand and frame (software test machine), next to nothing at rest.

### Limb damage (`g_limbDamage`, mod default 1)

Locational damage on top of the health bar: every hit still costs the enemy health as before, and is
also counted on the limb it hit.

| cvar | default | |
|---|---|---|
| `g_limbDamage` | 1 | limbs come off living enemies and fly off |
| `g_limbHealth` | 0.5 | damage a limb of a living enemy takes before it comes off, as a share of the enemy's full health (bosses' limbs are as tough as their health bar) |
| `g_limbKillZones` | `head legs` | zones whose loss kills outright, bosses too; a def's `limb_kill_<zone>` overrides; a `kill` 1 in the mesh's `.stumps` file also kills |
| `g_limbGibHead` / `Arm` / `Leg` | stock `moveable_item_*_pork` | entityDef thrown for the severed limb (a def's `def_limb_<zone>` wins) |
| `g_limbGibTime` | 60 | seconds a severed part stays |
| `g_limbBleedTime` | 8 | seconds it trails blood (longer with more gore) |
| `g_limbThrowSpeed` | 260 | how fast it flies off |

A severed limb is a physics moveable thrown along the shot and up, tumbling, and the gore layer
drops blood from it wherever it goes, so it paints its path across the floor. A zombie's separate head
model is hidden when the neck is cut. Stump caps: the remaster meshes (tools/remaster/d3stumps.py)
come with `<mesh>.stumps` (`<joint> <bit> <zone> <kill>` per cut); the cut sets that bit of
`shaderParms[10]`, which turns the cap surface on. The stand-in gibs are the game's own human
"pork" pieces until our own limb and gut models exist; point the cvars or def keys at those.
Cost: one entity per severed part (removed after `g_limbGibTime`), a drop every 40-600 ms per
bleeding part.

With `g_burnAllEnemies 1` every dead enemy whose def does not already burn away (zombies, soldiers)
runs the demons' preBurn / burn / remove sequence after `g_burnAwayDelay` (2.5) seconds, with the
imp's burn particles. The tool gives their materials (and the zombie heads') the imp's two `parm7`
burn stages (`--no-burn` to skip). Renderer hook: a render entity with shader parm 7 != 0 is burning
away since that time in seconds (for effects like rising embers).

`g_keepCorpses 1` (mod default; standard game 0) overrides all of that: dead monsters and demons never
burn away or vanish. The burn events and the death script's `remove()` are ignored while a ragdoll
body lies dead and visible, and ROE's soul harvesting no longer burns the body. Gibs, the red mist and
hidden bodies (waiting to be resurrected) still go; a def can opt out with `"keepCorpse" "0"`. Lost
souls and other bodies without a ragdoll still shrivel away. A ragdoll at rest is not simulated, so
each corpse costs only its drawing (GPU skinned, like the zombies that always stayed in Doom 3).
Nothing burns or gives off embers: shader parm 7 (the materials' burn-away stages and the renderer's
embers) is never set on a kept body, nor on a gibbed body or its gib pieces, which also stay, as do
severed limbs and guts (no `g_limbGibTime` removal).

## Modern comfort

In the mod these options are in the game's own Options menu (main menu and the Esc menu): the
tool writes a `guis/mainmenu.gui` copy whose Game page has a **Default Resources** tick box
(`g_defaultResources`: the original amounts of ammo, health and armour) and a **REMASTER >** button
(pages GORE, SUPPLIES and HUD), and whose System page has an **EFFECTS >** button (LIGHTING and
POST FX). The standard game keeps its menu; there, and for every other option, the dhewm3 settings
menu (**F10**) has them all: Game Options, Control Options, and Video Options under "Renderer".

| cvar / command | default | d3remaster | meaning |
|---|---|---|---|
| `hud_anchor` | 0 | 1 | the HUD guis in `hud_anchorGuis` keep their shape on wide screens: each element goes to the nearest screen edge or corner (thirds of the 640x480 layout) |
| `hud_scale` / `hud_safeArea` | 1 / 0 | | size of the anchored HUD; distance from the screen edges (share of the screen) |
| `r_weaponFov` | 0 | | field of view of the weapon model, separate from `g_fov` (0 = same) |
| `g_hitmarker` | 0 | 1 | a short X on the crosshair when a shot hits an enemy |
| `g_headBob` | 1 | 2 | 0 = off, 1 = original, 2 = gentle (small step dip and sway) |
| `com_skipIntroVideos` | 0 | 1 | the main menu starts without the intro video |
| `g_subtitles` / `g_subtitleScale` | 0 / 1 | 1 | subtitles for PDA audio logs and videos from `subtitles/*.subs` (`"sound shader" { start end "text" ... }`) |
| `toggleMap`, `mapZoom <in/out>` | | `bind m toggleMap` | level map, shown only inside the PDA (the map key opens the PDA on the map), built from the level's AAS walk areas, current floor bright, objective markers (from the objective's trigger) and the level exit. The tool adds a MAP button to the PDA (`guis/pda.gui` copy, game command `pdaMap`) |
| `g_aimAssist` | 0 | 0.5 | gamepad stick only, singleplayer: slows the stick over an enemy and pulls gently towards it |
| `joy_rumble` | 0 | 1 | gamepad rumble on damage taken and weapons fired (`in_rumble <low> <high> <ms>`) |

Doom 3 has no transcripts, so `tools/remaster/make_subtitles.py` makes them on the player's PC:
it finds the sound shaders of the PDA audio logs and videos (`newpdas/*.pda`), transcribes their
sound files with faster-whisper (`--model small.en` by default, on the CPU; the model downloads on
the first run) and writes `<mod>/subtitles/d3remaster.subs`. `install_d3remaster.bat` runs it after
the texture tool (`--no-subtitles` skips it). Like the other generated files it is not for sharing.

Autosaves at level start (`com_disableAutoSaves`) and quick save / load (F5 / F9) are stock. All of
these are in the dhewm3 settings menu (Game and Control options). The tool now writes the remaster
values as defaults into the mod's `default.cfg` (the game's own default.cfg plus the remaster lines),
so a choice made in the menu is kept; `remaster.cfg` only holds what the generated data needs.

## PBR materials (`r_pbr`)

Two new material keywords give surfaces physically based reflectance data for the reflection
passes (SSR / reflection probes from `r_postProcess`, ray traced reflections from
`r_rayTracing`) and for direct lighting from lamps and the flashlight (see below).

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

### PBR direct lighting

With `r_pbr 1`, surfaces of materials with `pbrMap` / `pbrParms` are lit with a physically based
model instead of Doom 3's lookup table specular, in all three lighting paths: the stock multipass
interactions, clustered forward (`r_clusteredForward`) and virtual texturing (`r_virtualTexture`,
where an ORM layer counts as well).

* Model: GGX / Cook-Torrance (GGX distribution, height correlated Smith visibility, Schlick
  Fresnel) plus Lambert diffuse scaled by `1 - metalness`, the glTF 2.0 metallic-roughness model.
  The BRDF is scaled by pi so a rough white wall is exactly as bright as before; smooth and metal
  surfaces get tight, bright highlights and metals take their color from the diffuse map.
* The diffuse map is the albedo, the diffuse stage color times the light color is the light's
  radiance. The specular stage of a PBR material is not used for direct light (the microfacet lobe
  replaces it).
* Ambient lights keep the original diffuse response, darkened by the ORM ambient occlusion.
  `nospecular` lights and `r_skipSpecular` drop the specular lobe.
* Shadows are unchanged: stencil shadows, shadow maps, ray traced shadows and normal map self
  shadows (destination alpha) apply exactly as before.
* Materials without `pbrMap` / `pbrParms` keep the original shading and the mod's own
  `interaction.vfp`, if any. Mesh decal receivers (`r_meshDecals`) keep the original shading in
  the stock path.
* Clustered forward needs 15 texture image units and virtual texturing 9 for the ORM map; with fewer
  (very old GPUs), those paths keep the original shading for PBR materials.
* Cost: one more texture fetch and about 40 more shader instructions per pixel and light on PBR
  surfaces only. Nothing runs with `r_pbr 0`.

The GLSL of the model lives in `neo/renderer/PBRShading.h` (`PBR_GLSL_BRDF`), written in the
common subset of GLSL 1.10 and 4.50 so a Vulkan backend can compile the same functions to SPIR-V.

## Glass (`glprogs/d3remaster_glass.vfp`, `r_currentRenderBlur`)

`d3remaster.py` rebuilds every translucent material with the `glass` surface type (44 in Doom 3,
including id's big windows that already used a heat haze stage) as one stage running our own
program `mods/d3remaster/glprogs/d3remaster_glass.vfp`:

- refraction of the scene behind the pane, bent by the material's normal map;
- Schlick Fresnel: almost no reflection looking straight through, a mirror at grazing angles,
  from the material's own environment cube map (`env/gen1` when it has none), scaled by the
  smudge mask of id's window materials;
- the material's colour map as a tint filter and its additive map as grime and streaks;
- frosted edges along the border of each texture tile, broken up by the game's own frost decal
  (`textures/decals/frosty`): blurred, lightened, rougher and less reflective. No new textures.

The blur reads `_currentRenderBlur`, a second, mipmapped copy of the scene the engine makes only
in views that draw a material sampling it (Doom 2016 style: an LOD bias picks the blur radius,
so a wide blur costs four taps). `_currentRender` and every stock effect stay as they were.

| cvar | default | meaning |
|---|---|---|
| `r_currentRenderBlur` | 1 | build the mip levels of `_currentRenderBlur`; 0 = materials get the sharp copy |

Cost: only while such glass is on screen, one extra screen copy (RGB8) plus mip generation
(about a third more memory than `_currentRender`), and 9 texture reads per glass pixel.
Like `_currentRender`, the copy is 8 bit, so very bright HDR light behind glass is clamped.
Frosted edges follow the texture tiles: on panes mapped with one tile per pane they sit on the
frame; on materials whose texture repeats across a pane they repeat too (`--glass-frost-width`,
`--glass-frost 0`). Models and crystals get no frost. `--no-glass` keeps the original materials.

## Glass and liquids on the Vulkan renderer

The Vulkan renderer has no ARB programs, so it runs the two programs as GLSL shaders
(`neo/renderer/Vulkan/shaders/remaster_glass.frag`, `remaster_liquid.frag`), chosen by the program name
in the mod's materials; the material stages, images and vertexParms are the same. Differences:

- the frost blur is a 16 tap disk over `_currentRender` (no mipmapped `_currentRenderBlur`), rotated per
  pixel so temporal AA smooths it;
- glass takes its tangent frame from screen derivatives, and the smudge reflection mask is not used;
- a liquid's own surface is an opaque PBR material, so with `r_vkReflections` it already mirrors the
  room (screen space and ray traced) in the image the overlay reads back: the cube map then only adds a
  sheen (15%).

Cost: one draw per glass or liquid surface with one screen copy, as before; frosted glass reads up to
17 screen texels per pixel on its frosted border.

## Liquids and interactive water (`glprogs/d3remaster_liquid.vfp`, `r_liquidRipples`)

Doom 3's liquids (Hell lava, slime and blood pools, the dirty water, radioactive and teleporter goo,
the washroom water) are flat, scrolling surfaces. The tool (1.2) finds them by name (`--no-liquids`
keeps them as they were) and gives each one:

- wet PBR values (water 0.05, slime 0.12, blood 0.15, lava 0.35 roughness) so SSR and RT reflections
  show on them;
- an overlay material `<name>__d3rliquid` (in `materials/zz_d3remaster_liquids.mtr`), attached with
  the new material keyword `postProcessOverlay`. The original surface stays lit and drawn as before;
  the overlay is drawn after it in the post-process sort and re-samples the scene with refraction,
  two layers of flow from the surface's own normal map, Fresnel reflection and (lava) a crest glow.

Interactive water: `func_liquid` keeps its own `r_liquidSim` solver. For every other liquid surface the
engine runs one shared world-space ripple field (`neo/renderer/LiquidRipples.cpp`): a 256x256 height
field centred on the viewer, disturbed by moving entities (player, monsters, gibs, projectiles) whose
bounds touch a liquid surface, and read by the liquid overlays through `_liquidRipples` (vertex env 26).
It runs only when `r_liquidSim 1` (the launcher's water toggle) and `r_liquidRipples 1`; otherwise the
image is flat and nothing is simulated. Walls (blood running down) get the flow and reflections but no
ripples.

| cvar | default | meaning |
|---|---|---|
| `r_liquidRipples` | 1 | shared ripple field for liquid materials (needs `r_liquidSim 1`) |
| `r_liquidRippleCell` | 6 | world units per field cell (256 cells: 1536 units across) |
| `r_liquidRippleSpeed` | 140 | wave speed, units/s |
| `r_liquidRippleDamping` | 1.2 | how fast ripples fade |
| `r_liquidRippleStrength` | 1 | how hard moving entities push the surface |

Cost: the field is a CPU step of 64K cells at 60 Hz (up to 4 steps a frame) plus a 256 KB texture
upload, only while a liquid surface is in view. Each liquid surface is drawn once more (the overlay)
with one screen copy, like the glass. Base Doom 3 has no `postProcessOverlay` materials, so it is
unaffected.

## Installing and starting (tool 1.14)

Two double-click files in `d3remaster_tool` (next to the game's `base` folder):

* `install_d3remaster.bat` builds everything from the player's own copy: it reads every texture
  from the pk4s of `base` (and of `d3xp`, Resurrection of Evil, when it is installed), upscales them
  4x with the AI upscaler, makes the ORM maps, writes the materials with PBR values from
  physicallybased.info, compresses the textures into the image cache, packs everything into pk4s
  and makes the subtitles of the PDA audio logs and videos. The result is `DOOM 3\d3remaster`
  (pk4s plus the loose cfg, description and subtitle files) and `DOOM 3\d3remaster_roe`.
  `--clean` deletes the earlier results and work folders first, `--no-roe` and `--no-subtitles`
  skip those parts; other options go to `d3remaster.py`. It installs faster-whisper before the AI
  packages and removes the CPU-only `onnxruntime` that faster-whisper brings, because that package
  replaces `onnxruntime-directml` (both are the same Python module) and the upscaler then has no GPU.
* `run_d3remaster.bat` only starts the mod (`run_d3remaster.bat roe` for Resurrection of Evil),
  and only with our dhewm3: it takes the engine named in `d3remaster_tool\engine.txt`, else
  `dhewm3.exe` in the Doom 3 folder, and refuses one without the Vulkan renderer (no
  `r_vkTessellation` in the executable). It passes `fs_basepath`, so the engine may live elsewhere.

Resurrection of Evil replaces some of Doom 3's own files (main menu, PDA, `default.cfg`, a few
material, def and script files), so it can't share one mod folder with Doom 3. It runs as
`+set fs_game_base d3xp +set fs_game d3remaster_roe`, where the engine searches `base`, `d3xp` and
`d3remaster_roe` but not `d3remaster`. The ROE build (`--game base --game d3xp --shared-mod
d3remaster`) makes only what comes from `d3xp` and hard links the Doom 3 mod's pk4s into
`d3remaster_roe` (no extra disk space); their names sort before ROE's own pk4s, so ROE's versions
of shared files win. There is no game library named d3remaster_roe, so the engine loads the one of `fs_game_base`, d3xp's.

## The d3remaster mod folder

The remaster is a mod folder, `d3remaster`, that runs on top of `base`. `mods/d3remaster` in
this repository holds only our own content (new materials, meshes, art, level rework patches,
MegaTexture build lists); `d3remaster.py` merges it with the files it generates from the
player's copy into `<game dir>/d3remaster`. See `mods/d3remaster/README.md` for the layout.

Sharing the mod (tool 1.9): `--release <zip>` packs only the generated images, the tool and our own
content; players extract it into their Doom 3 folder and run `d3remaster_tool\install_d3remaster.bat`
(`--install`: keeps the shipped textures, skips the AI upscaler, builds the material, cfg, gui, map
and subtitle files from their own copy). Licenses: [Licensing.md](Licensing.md).

Packing (tool 1.13, `tools/remaster/d3pack.py` and `d3cache.py`, on by default, `--no-pack` to
skip): the tool writes the engine's compressed image cache itself, without starting the game, in the
format the engine accepts from tools (docs/VulkanRenderer.md, "Image cache files written by tools"):
one DDS file per image name as the materials write it, image programs (heightmap, addnormals, ...)
evaluated like the engine, mipmaps made like `R_MipMap`, DXT1 for opaque and specular images, DXT5
for alpha, RXGB DXT5 for normal maps (Pillow's BC1 / BC3 encoder, Pillow 11.2 or newer). Images the
engine keeps uncompressed (highquality, displacement maps), zero-clamped images, cube maps and
anything it can't evaluate keep their sources. The cache goes into
`zz_d3remaster_imgcache_NN.pk4` (stored), the rest of the mod into `zz_d3remaster_data_NN.pk4`
(deflated), each under 2 GB; mod images whose every use has a cache file are left out. Files at the
top of the mod folder (description, cfgs, tool state) and `subtitles/` stay loose. The packed loose
files are moved, never deleted, to `<game dir>/d3remaster_sources`; every run moves them back first,
so nothing is regenerated, and `--unpack` does only that. The cache itself is kept in
`<game dir>/d3remaster_cache`, so a later run only compresses what changed. The pk4s hold derived
game data: like the rest of the generated folder they are for the player's own PC, not for sharing.

## Texture upscaling and PBR generation (`tools/remaster/d3remaster.py`)

Generates the remaster data from your own installation:

```
py -3 -m pip install numpy pillow onnx onnxruntime-directml
py -3 tools/remaster/d3remaster.py --game "C:/Games/Doom 3/base"
dhewm3 +set fs_game d3remaster        (or pick "Doom 3 Remastered" in the launcher)
```

* Upscales every texture under `textures/`, `models/` and `particles/` (guis and fonts stay
  pixel exact) by 4x by default (tool 1.4; up to `--max-size` 4096): Lanczos, a light unsharp mask and a little synthesized fine
  detail that follows the local contrast of the original, blended 50/50 (`--ai-blend`) with
  **Real-ESRGAN run by the tool itself** (tool 1.5, `tools/remaster/esrgan.py`). On the first run it
  downloads the official BSD-3 weights from the Real-ESRGAN GitHub releases (checksum checked), reads
  the PyTorch checkpoint without PyTorch, writes the network as ONNX into `tools/remaster/models/` and
  runs it with onnxruntime-directml, so any DirectX 12 GPU works and TGA/DDS input is no problem (the
  tool has the pixels in memory). `--ai-model x4plus` (default, best) or `general` (about 10x faster,
  softer); `--ai-jobs` worker processes hold a GPU session each (default 2), `--ai-tile` lowers GPU
  memory use, `--ai-tile` (128 pixels, tool 1.15) keeps each GPU call short; after a GPU failure (Windows resetting the driver, DXGI 887A0006) the tool makes a new session with half the tile size and tries the texture again, and a texture that still fails is listed in `d3remaster_noai.txt` and made again by the next run (tool 1.15). `--ai-device cpu` runs without a GPU (days for the whole game), `--no-ai` turns it off.
  Without onnxruntime-directml the tool says so and upscales without AI. `--ai-upscaler <exe>` still
  takes an external Real-ESRGAN ncnn-vulkan program instead. The network sees each texture with a
  wrapped margin, so tiling textures keep no seam. Normal maps are
  resampled as vectors, get fine detail from the colour map and are renormalized.
* Writes an ORM map next to every lit material's colour map and a copy of every material file
  with `pbrMap` (or `pbrParms` where there is no colour map) added. The material class comes
  from surfaceparms or the path; `d3remaster_report.csv` lists the class chosen for each.
* PBR values (tool 1.14) come from physicallybased.info (measured data, CC0, embedded in
  `PBR_REFERENCE`). Each class runs from a measured glossy substance, used where the specular map
  is bright, to a measured dull one: metal Cast Iron 0.3 (metalness 1) to Rust 1.0, stone Concrete
  0.5 to Brick 1.0, flesh wet Blood to Skin 0.5, liquids Water to Ketchup 0.1, glass Soda-lime glass
  to Salt 0.2, plastic PVC to Tire 0.7, cardboard and wood (no wood entry) Cardboard 0.5 to Toilet
  Paper 1.0, everything else Asphalt 0.5 to Gray Card 0.9. Measured roughness 0 is a perfect
  mirror, so glossy ends stay at or above 0.3 for metal, 0.2 plastic, 0.15 flesh, 0.02 liquids.
* Coverage (tool 1.14): every lit material the game's maps and models use gets PBR data (checked
  against every .proc, .md5mesh, .lwo and .ase of Doom 3 and ROE). Six model surfaces name a texture
  that has no material, so the engine drew them unlit; `materials/zz_d3remaster_implicit.mtr` gives
  them lit materials with their maps. The unlit materials left are glows, decals, eyes, hair and
  effects, which PBR doesn't apply to.
* ORM maps are capped at `--orm-size` 1024 pixels (tool 1.10; larger ones from older runs are redone),
  and `remaster.cfg` sets `image_useCompression 1` and `image_useNormalCompression 2` (tool 1.12) so the 4x textures and normal maps are block compressed.
* Model height maps (tool 1.10): materials of animated meshes (every md5mesh and skin) and flesh
  on models get a depth of 0.75 units, and the empty areas of model UV atlases are made flat
  before the normal map is integrated, so they no longer make lumps; older model height maps are
  made again.
* Writes a displacement height map (`_disp.tga`, at most `--disp-size` 1024 pixels) next to the
  colour map of every opaque lit material, after upscaling: the material's own `_h` height map where its
  bump map has one, mixed with a height field integrated out of the upscaled normal map, or the colour
  map's fine detail where there is neither. The material copies get `displacementMap` and
  `displacementParms <depth> 0.5` (depth in world units by class, stone 4, metal 1.5, `--disp-scale`
  scales them) and `remaster.cfg` sets `r_vkTessellation 1`, so the engine's compute tessellation gives
  walls real depth. `--no-displacement` leaves it out. Details in `docs/VulkanRenderer.md`.
* `remaster.cfg` sets `r_pbr 1`, `g_gore 1`, the shotgun buff and `image_usePrecompressedTextures 0` (otherwise the game's own
  .dds copies would be used instead of the upscaled textures).

Run it again with `--force` to regenerate; `--scale 2` for the gentler upscale of earlier versions,
`--no-upscale` for PBR data only. A run with another scale than the last one makes the images and ORM
maps again (`d3remaster_scale.txt` in the output folder records it, so an interrupted run resumes).
A 4x mod is about four times the size of a 2x one on disk and in video memory.

ORM maps: R ambient occlusion (cavities of the normal map), G roughness (from the specular map and
the material class, rougher where the normal map is bumpy), B metalness (metal classes only, where
the specular map is bright). The PBR model takes a metal's colour from the colour map, and Doom 3
paints metals dark there and keeps their brightness in the specular map, so pixels with a dark colour
map stay a glossy dielectric instead of turning into black mirrors (tool 1.4). For Resurrection of Evil see "Installing and starting" above.

The output folder is derived from copyrighted game data: keep it for yourself.
