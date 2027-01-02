<!-- Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt SPDX-License-Identifier: GPL-3.0-or-later -->
# Doom 3 Remaster features

> **2026-12-23: the remaster installer is gone.** At the user's request the generator tool
> (`tools/remaster/d3remaster.py`, `install_d3remaster.bat`, `run_d3remaster.bat`, the AI upscaler,
> texture cache, packer, gore texture and subtitle scripts) and every mod it had installed were deleted.
> The user is remaking the assets themselves; they will be put together into an all-in-one mod later,
> from files and instructions the user provides. The game and engine code described here (gore, limb
> damage, corpses, options, HUD, survival balance) stays; sections about the installer describe the
> removed tool and are kept only for reference.

Every feature here is off by default (the default cvars play and look like the original release),
except the gore: it is on by default at its Standard level (`g_gore` 1, with wall runs, ceiling drips, wounds that tear,
kept corpses, headshots that kill humans). Nothing in this repository contains id Software game data; tools that derive
files from the game work on your own copy and write into a separate folder that is for your
own use only.

## Gore (`g_gore`)

Brutal-style gore built only from the blood the game data already defines for each monster
(`mtr_splat_<surface>` decals and `smoke_wound_<surface>` particles in the entityDefs), so it
looks like the stock blood and never appears on things that don't bleed (bots, metal).

| cvar | default | meaning |
|---|---|---|
| `g_gore` | 1 | Gore Amount slider in the Game options, one setting for all of the gore: 0 = off (original), 1 = Standard, 2 = 2X, 3 = 4X, 4 = 8X, 5 = 16X. The 3D blood grows with the square root of the amount, patches on bodies and pools with its cube root, so Standard is calm and each level adds to it. A higher value saved before the levels existed goes back to 1 once (`com_goreVersion`) |

What a level does to a body is one row of `neo/game_shared/GoreLevel.cpp`. Standard is a calm look of its own, 16X is the
gore as it was before there were levels (every factor 1), and the `g_tear*` settings below still work on top. An Imp, close up:

| | Standard | 2X | 4X | 8X | 16X |
|---|---|---|---|---|---|
| pistol, machine gun, chaingun | holes 0.6 as wide | 0.7 | 0.8 | 0.9 | full size |
| shotgun into the chest | a wound, the body stays whole | hole right through | wider | wider | widest, guts and organs |
| shotgun into an arm, 3 pellets | wound | | | | the arm comes off |
| super shotgun, rocket: parts of a body | 0.35 as many | 0.5 | 0.65 | 0.8 | all |
| speed of the parts | 0.5 | 0.6 | 0.7 | 0.85 | 1 |
| guts when a shot into the body kills | never | 25 % | 50 % | 75 % | always |
| chance of organs in an open chest or belly | 25 % | 45 % | 65 % | 80 % | always |

Cuts land and divide the same at every level, only their ragged edges and strands grow. Only the super shotgun and the
rocket launcher blow bodies apart at any level, spiders bleed green, and flying heads just explode.

The installer also rebuilds the levels' own unlit blood decals (`textures/decals*` named blood or splat, one filter or blend stage) as lit wet decals: `textures/d3remaster/wetdecals/*_d.tga` (dark red, coverage in alpha from the original image), `_n.tga` (thickness), the gore `wet_s.tga` specular and `pbrParms 0.15 0`. `--no-wet-decals` keeps them unlit.

All blood is the 3D blood below. Everything is a client side visual: it uses its own random generator, is not
saved in savegames and is cleared on map change. `g_bloodEffects 0` turns it off as well, and `g_gore 0` or an
older gore pack without the fluid's material brings back the original blood effects.

### 3D blood (`g_bloodFluid`, default 1)

Wounds, spilled guts, torn off parts and gibbed bodies pour real fluid: particles that fly, pool,
run down walls and stairs, hang from ceilings until they drip, and flow over doors, lifts and corpses. Wherever
it touches, it leaves the blood decals above, which stay after the fluid has dried. Wounds follow their
bone, pour in thin streams, and spray in short spurts until the body has run dry, dead or alive. `neo/framework/fluid/FluidSim.*` is the simulation and the surface mesh,
`neo/framework/FluidService.*` its threads and render models, `neo/game_shared/BloodFluid.*` the wounds. It needs
the material `d3remaster/gore/fluid` of the current gore pack; with an older pack it stays off and says so in
the console.

| cvar | default | |
|---|---|---|
| `g_bloodFluid` | 1 | 3D blood on (needs `g_gore`) |
| `g_bloodFluidPour` | 0.5 | how much a wound pours; grows with the square root of the gore amount too |
| `r_bloodDropSize` | 0.5 | size of the drops, so how thick streams are; 1.2 = the thick blood of the first versions. Changing it removes the blood that is there |
| `r_vkLiquidBody` | 0.28 | brightness of the blood's red, on the 3D blood and all stains; lower = darker |
| `r_vkLiquidClear` | 1 | how clearly the floor shows through blood; 0 = covers it |
| `g_bloodFluidMaxDrops` | 8192 | particles at most; when it gets full, the oldest resting blood dries up at once (its decals stay) |
| `r_vkBloodFluid` | 1 | 1 = the graphics card simulates the blood, 0 = the processor. The same look; changing it removes the blood that is there |
| `r_vkBloodFluidMs` | 3 | ms per frame the graphics card may spend on it; above that the particle limit goes down by itself |
| `g_bloodFluidStepTime` | 10 | the same for `r_vkBloodFluid 0`: ms a step may take on the processor's threads |
| `g_bloodFluidJets` | 1 | strength of the pulsing sprays out of wounds; 0 = wounds only pour. Up to 4 per body and 12 in all, the newest wounds first |
| `g_bloodFluidWeaken` | 1 | a wound's spurts start strong and each one is weaker, until it only drips; higher = sooner, 0 = about the same force all the time |
| `g_bloodWoundSpeed` | 0.3 | metres per second at which blood wells out of a wound; it runs down the body, and nothing but arteries and bodies blown apart by explosives throws blood. 0 = every wound spurts, as before |
| `g_bloodArterySpeed` | 1.75 | metres per second of an artery's hardest spurts at `g_gore` 1, in low arcs to both sides; the last ones have six sevenths of it. Doom 3's gravity is almost three times the real one, so from the chest they land about half a metre away. The speed grows with the square root of the amount: at 16x it is 7 metres per second, and they land not quite 3 metres away. 0 = as hard as it can, across the room |
| `g_bloodFluidReach` | 18 | with `g_bloodWoundSpeed 0`: how far a wound spurts, in units (18 = a pair of shoulders); 0 = across the room, as before. Only bodies blown apart by a rocket still throw blood far |
| `g_bloodArteries` | 1 | a hit in the throat, an armpit or the groin opens an artery: it sprays in pulses; the value is how much; 0 = like any other wound (`idBloodFluid::HitsArtery`, found from the joints of the skeleton) |
| `g_bloodExitWounds` | 1 | bullets and shotgun pellets go through a body: the blood, arteries included, comes out where they leave it, and the cloth where they went in is only soaked (`idTearManager::FindExit`); 0 = it comes out where they hit |
| `g_bodyBlood` | 1 | how much blood runs down bodies, living or dead; 0 = only a streak where liquid blood touches a dead one |
| `g_bodySoak` | 1 | how far blood spreads over the body around each wound while it bleeds; 0 = a small stain that doesn't grow |
| `g_bloodPools` | 1 | size of the pools that spread slowly under a bleeding body and then stop; 0 = none |
| `g_bloodScannedStains` | 1 | the marks blood leaves on floors have shapes cut from two scanned blood stains; 0, or without `zz_d3r_blood_stains.pk4` = the drawn ones, which walls and ceilings keep. `tools/gore/scanned_stains.py` makes the pack from the Megascans downloads. They are licensed to whoever got them from Fab: keep them and the pack out of Git |
| `g_bloodFluidStayTime` | 30 | seconds resting blood stays 3D |
| `g_bloodFluidDetail` | 0.8 | cell size of the surface mesh, about a unit |
| `g_bloodFluidDecals` | 24 | decals per frame; more wait in a queue; 0 = the fluid leaves no decals |
| `g_bloodFluidDebug` | 0 | prints particles, vertices and time every second |

The 3D blood is the only blood: every hit on something that bleeds feeds it.

Every wound soaks the cloth around it, in a patch with an uneven outline that grows for as long as the wound bleeds and
stays where it is when the body falls (`ThinkSoak` in `Gore.cpp`). Hit again in the same place, the patch gets larger. What
runs off collects on the floor below in a pool, which grows with the blood it gets and ends at walls and ledges (`FeedPool`,
`ThinkPools`; `idRenderWorld::ProjectPool`). Single drops run down the body from the patch (`BodyBlood`, `StepTrail`). A drop follows the skin, pauses now and then, and falls onto what is below when it comes to the end
of a sleeve or a chin. It leaves a thin trail that has gone into the cloth, so the weave stays visible, with a glossy drop at
its end. These are decal volumes whose shape the shader makes (`DecalShape` in `decals_common.glsl`), so they need
`r_decalVolumes 1` and count towards `r_decalVolumesPerBody`; they stay for as long as the body does.

The simulation runs on the graphics card (`neo/renderer/Vulkan/vk_fluid.cpp`), or with `r_vkBloodFluid 0` on up to six
threads of its own. The game never waits for it: when it can't keep up, the blood gets slower, not the game. `bloodFluidTest [flow] [seconds]` pours blood where the player looks.
Code that opens a wound calls `bloodFluid.AddWound` / `Burst`. Living monsters don't stop the fluid (their clip
model is one box around the whole body), and the fluid casts no shadow.

### Blood of other monsters (`g_bloodKinds`, default 1)

Spiders (trites, ticks and the Vagary) bleed green: 3D blood, stains, torn flesh and guts. It is a second fluid of its own
(at most 2048 drops, always on the processor, only started in levels with spiders), so it never mixes with red blood. Lost
Souls, and the Forgotten Ones of Resurrection of Evil, have no blood, wounds or pieces: they only explode. A monster's def
can say it with `"blood_kind" "red"`, `"green"` or `"none"`. Green needs the gore pack with `d3remaster/gore/green/`; with an
older one spiders bleed red. Code that lets something come out of a body asks `idGoreManager::BloodOf()`.

### Prints, smears and blood on the gun (`g_bloodTracks`, default 2; `g_bloodOnGun`, default 1)

Whoever walks through fresh blood leaves prints: boots, or claws for demons, fainter with every step, about ten per foot.
What drags itself along the floor (a crawling half, guts that hang out) leaves a smear, and close kills splash onto the
player's gun and hands, where the blood dries within a minute. All of it has the colour of the blood it came from.

- `g_bloodTracks`: 0 = off, 1 = prints of the player only, 2 = of monsters too. `g_bloodOnGun`: how much, 0 = none, up to 4.
- Needs `g_gore` and `zz_d3remaster_tracks.pk4` in `base`. Without the pack the console says so once and nothing changes.
  `tools/d3r/tracks.py zz_d3remaster_tracks.pk4` draws the pictures, no game data is used (numpy, scipy, pillow).
- Everything is a decal volume (`r_decalVolumes`), so it costs what other stains cost. With `r_decalVolumes 0` prints and
  smears still work, the gun stays clean.
- Only blood that ran in the game counts. The blood the level designers placed is part of the level and leaves no prints.
- A def can choose its prints with `"footprint"`: `boot`, `claw`, `point` (spiders) or `none`.
- The code is `neo/game/BloodTracks.cpp`. Anything new that crawls calls `bloodTracks.Drag()` once per tic for each part
  that touches the floor. `bloodTracksTest [green]` lays a smear ahead of the player and splashes the gun.

### Flesh tearing (`g_tear`, default 1)

Damage is added up for each area of a body. When an area has taken a good half of what it can take
(`g_tearDamage`), its skin and flesh come loose: that piece becomes a soft body that hangs on strands of flesh,
stretches with the shot and wobbles while the monster moves. At the full amount it rips off, splits into lumps or
strips on the way, falls and stays lying there. More damage on the same spot tears deeper. Once the area took
`g_tearBone` times as much it bursts: the arm, leg, neck or torso is blown out there in its whole thickness, bone and
all, as soft chunks. Nothing comes off at a joint and there are no clean cuts. What is left beyond the gap falls down as
a ragdoll of its own, and a hit twice as strong as the flesh goes on and bursts that part as well. That goes for the
living too; nobody survives losing the head, a leg or half the body. Final bosses keep their limbs, players never tear
(single player only).

The pellets of one shotgun blast count together, and `g_tearShotgun` times as much when at least five of them land in
one place, so close blasts tear far more than distant ones. The health they take off is the same as ever. A hit
that is at least twice as strong as the flesh goes right through the chest or belly along the line of the shot, and the
flesh bursts out of a bigger wound in the back. More hits like that on the same torso burst it. Loose parts fly
in the direction of the shot, the stronger the hit the faster (`g_tearThrow`).

Explosions tear every area that faces them. What they kill, and any body lying close enough, bursts in many
places and is thrown away from the blast. The cutting is spread over several frames, and what is left stays
(`g_keepCorpses`). Each tear and cut pours 3D blood, and a torn belly spills the guts.

The chainsaw cuts instead of tearing (`g_tearCut`). The cut follows the way the blade is moved, or goes on down by itself
when it is held still, all the way through the body, with solid flesh inside. The two halves bend apart, sag and hang by
the flesh that still holds them; a body can go on standing like that. Once the cut is through the bone, or out on the far
side, the body is severed exactly along the line of the cut, wherever that runs: lengthwise, through the hips, across
two legs at once. Both sides become bodies of their own with the ragdoll parts they have skin of. The side with the head
stays the monster itself. Losing the head, a leg or half of the body kills, and so does a deep cut that doesn't go all the
way. Any damage def
with `tear_cut 1` cuts the same way.

Wounds match the weapon (`g_tearWounds`). Plasma, the BFG and fire leave a shallow, charred crater with blisters around
it that hardly bleeds. The shotgun shreds: the hole is ragged, pellet holes surround it, and what comes off falls apart
in strips. Explosions leave soot and cuts of splinters, fists and the flashlight bruise, and the chainsaw sprays blood
along its blade. The kind comes from the name of the damage def; the key `wound` ( `bullet`, `shotgun`, `plasma`,
`explosion`, `blade`, `blunt` ) says it outright. Charred flesh stays where it is, nothing burns away. The marks are a
decal on a copy of the skin around the hole, so they move, split and load with the body. They need the materials
`d3remaster/gore/wound_char` and `rim_*` of the gore pack, painted by `tools/gore/make_wounds.py`; without them
only the shape of the holes differs.

A hit in the face can leave the jaw hanging loose and crooked (`g_tearJaw`): it swings like a pendulum, also on the
living. Some of the torn flesh stays dangling from the edge of its wound by a strand (`g_tearDangle`), at most five
pieces per body. When they hang still they cost nothing but their triangles.

A blade that goes through the neck takes the head off. The eyes of a severed head follow the player (`g_severedEyes`) as
far as they turn, while they can see each other. That works for heads with eyes of their own: all the scientists,
workers, marines and most zombies. The imp, the hell knight, the maintenance zombie and a few others have eyes that are
only painted on.

A shotgun wound has the shape its pellets make: one ragged hole where they bunch up, small ones for the strays, larger the
closer the shot was. A limb or a torso breaks at the place and on the side that was hit, and another blast somewhere else on
the torso opens a new hole before the body gives way. Cuts have ragged edges, but still run exactly where the blade went.
Strands of flesh (`Sinew.cpp`) hang between both sides, get thinner and snap. They hold nothing together: they are
only drawn, and stop being calculated once they hang still.

`g_tearMouse 1` is a test mode: the left mouse button cuts along the crosshair, the right one grabs a body and pulls it
apart. Monsters stay on their feet there until something comes off or a deep cut kills them. `notarget` keeps them from attacking meanwhile.

The idea of small soft blocks with breakable joins follows Tim McGraw's "Mesh Mortal Kombat" (SIGGRAPH Real-Time
Live 2024); the code is our own. That demo makes the whole character of voxels on the GPU. Here only the torn piece
is soft: at most nine blocks per piece, which carry the skin and flesh cut out of the monster's own mesh, so the rest of
a crowd costs nothing extra.

| cvar | default | |
|---|---|---|
| `g_tear` | 1 | tearing on; 0 = the original bodies |
| `g_woundReact` | 1 | monsters hold their wounds, limp, and crawl without legs, see [Procedural animation](WaterClothProceduralAnimation.md) |
| `g_slowDeath`, `g_corpseTwitch`, `g_corpseScare` | 0.5, 0.05, 60 | slow deaths, bodies that twitch, and the one that jerks up about once per hour, see [Slow deaths](WaterClothProceduralAnimation.md#slow-deaths-neogamedeaththroesh) |
| `g_tearDamage` | 0.25 | damage an area takes before its flesh tears off, as a share of the monster's full health; lower = more gore |
| `g_tearBone` | 2 | how many times more than the flesh it takes until that part of the body bursts; 0 = never |
| `g_tearShotgun` | 3 | how much more a close shotgun blast tears than the same damage from other weapons; 1 = the same |
| `g_tearThrow` | 1 | how fast torn off limbs fly; 0 = they just drop |
| `g_tearSize` | 1 | size of the pieces |
| `g_tearTetra` | 0 | 1 = torn off flesh is made of tetrahedra: it peels off the wound, stretches, and rips where it is pulled the hardest. 0 = of up to 3 x 3 soft boxes, about half the cost per piece |
| `g_tearStretch` | 1 | how far flesh stretches before it splits: low = lumps, high = strips and big flaps |
| `g_tearWobble` | 1 | how soft it is: 0.2 = rubber, 3 = jelly |
| `g_tearCut` | 1 | the chainsaw cuts bodies open; 0 = it tears flesh off like other weapons |
| `g_tearSag` | 1 | how far cut halves hang open: 0.3 = stiff, 2 = limp |
| `g_tearRip` | 1 | cuts look ripped: ragged edges, and strands that stretch between both sides until they snap; 0 = clean cuts, 2 = very ragged |
| `g_tearBullets` | 1 | size of the holes that pistol, machine gun and chaingun bullets leave; they tear nothing off. 0 = no small holes, and enough bullets tear out chunks |
| `g_tearExit` | 2.4 | how many times wider the ragged hole is where a bullet or a pellet comes out on the far side; 0 = no exit holes |
| `g_tearPellets` | 4 | smaller holes of single pellets around a shotgun wound, at most 5; -1 = one even hole, and breaks go through the middle of the limb |
| `g_tearMouse` | 0 | test mode: left mouse button cuts, right one pulls (not saved) |
| `g_tearWounds` | 1 | wounds match the weapon; 0 = all the same |
| `g_tearJaw` | 1 | how often a hit in the face leaves the jaw loose; 0 = never |
| `g_tearDangle` | 1 | how much torn flesh stays dangling; 0 = all of it falls off |
| `g_severedEyes` | 1 | the eyes of severed heads follow the player |
| `g_tearPieces` | 128 | torn pieces of flesh that can lie around; the oldest goes first. Bodies and what came off them always stay |
| `g_tearThread` | 1 | mesh work on a thread of its own; 0 = in the frame of the hit, for debugging (not saved) |
| `g_tearDebug` | 0 | prints every tear and cut and the time they take (not saved) |

Defs: a monster can set `dismember 0` (nothing comes off), `carve 0` (no tearing at all) and
`mtr_carve_flesh`. `tearTest [amount] [entity]` hurts the flesh where the player looks: 0.6 = loose, 1 = torn
off, 2 = it bursts, -1 = a close shotgun blast, -2 = one tick of the chainsaw. `tearCut` and `tearPull <x1> <y1>
<x2> <y2> [frames]` do what the mouse does in the test mode, in degrees from the middle of the view. `tearWeapon <kind>` says which
weapon `tearTest` stands for, `jawTest <entity>` loosens a jaw. `goreGibTest <entity>` sets off an explosion next to it.

The monster gets its own copy of the model, so the hole is the same in the image, the shadows, the ray and path
tracer and for the next shot, which can pass through it. The mesh work runs on its own thread, so flesh comes loose a
frame or two after the hit. A monster that isn't torn costs nothing extra to draw; a torn one no longer shares its
model with others and has a few thousand more triangles. Savegames store the list of tears, not meshes, and cut them
again on load. Code: `neo/renderer/CarveMesh.*` (geometry), `ModelCarve.*` (engine side), `neo/game_shared/Tear.*` (damage,
limbs, split bodies), `Slash.*` (long cuts, hanging halves, mouse test mode), `Flesh.*` (the soft pieces),
`Wounds.cpp` (looks of the weapons, jaws, dangling), `Watchers.*` (eyes of severed heads).

This replaces the older gore: sphere and box holes with ribs and blood splatter (`g_carve*`), dismemberment and
limb damage with stump caps (`g_dismember*`, `g_limb*`), red mist (`g_goreExplode*`) and the flat sprays, streaks and
drips (`g_goreOldBlood`, `g_goreSpray*`, ...). Those cvars are gone; values left in a saved config do nothing.
Only a rocket and the super shotgun of Resurrection of Evil blow a whole body apart. Any other weapon does to a body, living
or dead, only what it does where it hits; a grenade, a barrel or the BFG takes off one limb at most and tears flesh. A
damage def can say it outright with `blow_apart` 1 or 0. `tearTest <shots> <entity> <joint> <damage def>` tries a weapon.

Limbs that came off whole at a joint, their bone ends and stump pictures are gone as well. Doom 3's own gibs and the
skeleton inside them only show in multiplayer, for players and with `g_keepCorpses 0` ("Original Doom 3").

The blood pictures the fluid leaves behind are our own (CC BY-NC-SA 4.0), in
`mods/d3remaster/textures/d3remaster/gore`, made by `tools/remaster/make_gore_textures.py`, with materials in
`materials/zz_d3remaster_gore.mtr`. They go into `<Doom 3>/base/zz_d3remaster_gore.pk4`.

## Shotgun (`g_shotgunDamageScale`, `g_shotgunSpreadScale`)

The stock shotgun fires 13 weak pellets in a wide cone. Both cvars default to 1 (original);
the d3remaster mod's `remaster.cfg` sets damage 2.5x and spread 0.65x. They apply to
`weapon_shotgun` and Resurrection of Evil's `weapon_shotgun_double`. Server side in multiplayer.

## Survival tuning

| cvar | default | d3remaster | meaning |
|---|---|---|---|
| `g_magazineScale` | 0.6667 | 0.6667 | (was `g_clipSizeScale`, whose saved 1 would hide the new default) magazine and low ammo warning sizes in single player (pistol 12 -> 8, shotgun 8 -> 5, machinegun 60 -> 40); the double barrel keeps its 2 shells; 1 = original. Slider "Magazine Size" in F10, Game Options |
| `g_flashlightConeScale` | 1 | 0.7 | width of the flashlight beam; range and brightness unchanged |
| `g_ambientLightScale` | 1 | 0.65 | brightness of ambient (fill) lights, so shadows are darker |

Clip and flashlight changes apply when the weapon is selected again; ambient lights when they
change or the map loads.

## Survival balance, pistol and headshots

| cvar | default | d3remaster | meaning |
|---|---|---|---|
| `g_ammoPickupScale` | 1 | 0.5 | ammo from pickups (boxes, clips on the floor, dropped by enemies); at least 1 |
| `g_enemyDamageScale` | 1 | 2 | damage enemies do to the player, on top of the skill level's own scale, so harder skills stay harder |
| `g_playerDamageScale` | 1 | - | damage of all the player's weapons (not on the last boss) |
| `g_monsterHealthScale` | 1 | - | health of monsters that spawn from now on; bosses have `g_bossHealthScale`, friends are left alone |
| `g_healthRegen` | 0 | - | health points per second, from 5 seconds after the last damage |
| `g_unlimitedAmmo` | 0 | - | firing takes no ammo from the stock, reloading stays; not for the Soul Cube and the Artifact |
| `g_unlimitedSprint` | 0 | - | running uses no stamina |
| `g_walkSpeedScale` | 1.07 | - | normal speed, without sprinting (1 = original) |
| `g_sprintSpeedScale` | 1.09 | - | sprinting speed (1 = original); was `g_runSpeedScale`, which old configs keep at 1 |
| `g_moveWeight` | 1 | - | how slowly the player picks up speed (0 = original) |
| `g_jumpScale` | 1 | - | jump height |
| `g_fallDamage` | 1 | - | 0 = no damage from landing |
| `g_pistolDamageScale` | 1 | 1.5 | pistol damage |
| `g_headshotScale` | 1 | 2 | damage of the player's hits on an enemy's `head` damage zone (singleplayer) |
| `g_oneHeadshotKill` | 1 | 1 | (was `g_headshotKill`, which old configs keep off) one head hit by the player kills a human enemy at once: entity defs whose name starts with a prefix in `g_headshotKillClasses` (`monster_zombie monster_zsec`), never imps or demons; a def can set `"headshot_kill" "0"`/`"1"` |
| `g_bleedDamage` | 0.5 | 0.5 | enemies bleed: after a hit that leaves a wound they lose this share of its damage again, until they die or the wound dries up (0 = off). Not friends, bots or final bosses; a def can set `"bleed_damage" "0"` |
| `g_bleedTime` | 14 | 14 | seconds a wound bleeds, fast at first, like the 3D blood that pours out of it |
| `g_bleedLimb` | 0.6 | 0.6 | blood lost with a limb, as a share of the enemy's full health |

## Exploration (`neo/game_shared/RemasterExplore.cpp`)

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

## Gore sounds (`neo/game/GoreSounds.cpp`)

Flesh that tears, bones that break, guts that slip out, pieces that land, blood that drips (it sounds different on
metal), a crawling body that drags itself along, and monsters that gurgle after their death cry until they are gone.
Losing the head ends it. Things with green or no blood don't gurgle; a def can name its own sound with `snd_gurgle`, or
`""` for none.

| cvar | default | meaning |
|---|---|---|
| `g_goreSounds` | 1 | 0 = only the original sounds |
| `g_goreSoundVolume` | 0 | louder or quieter, in decibels |
| `g_gurgleOdds` | 0.05 | how many of the monsters that die with their head on gurgle; one a minute at most |
| `g_goreSoundsDebug` | 0 | prints every sound, its place and length |

They need two packs, which `tools/d3r/goresounds.py` builds: `zz_d3r_gurgle.pk4` (gurgles and drops) and
`zz_d3r_gore_sounds.pk4` (everything else, from a bought sample pack whose terms don't allow passing the samples on,
so it is not for upload). Its `horror_voice_*` and `horror_drag`, and `horror_light_dies` in the other one, are for
the horror director. Each works without the other; what is missing stays silent or keeps the original sound.

## Guts and burn-away (`g_burnAllEnemies`)

### Guts (`g_guts`, default 1)

Intestines pour out of a monster when the flesh of its belly tears off, when a shot into the body kills it, and when
its body is torn in half: three strands at a time, three times per monster at most. They hang in the wound, so a
monster that still walks drags them along, and one of them is a loop with both ends in the wound. Explosions throw
them. At most 24 strands lie in a level. A def can name its own with `def_guts`; `bleed 0` or `dismember 0` means no
guts. `g_guts 0` turns them off.

The strands are ropes with physics of their own (`Guts.cpp`): only the level stops them, not bodies, and shots pass
through. Cost: about 0.04 ms of CPU time per moving strand and frame (software test machine), next to nothing at rest.

### Organs (`g_organs`, default 1)

Eight organs, each modelled in 3D: heart, left and right lung, stomach, liver, kidney (a body has two), spleen and
brain. They come out of the flesh that `g_tear` tears open: heart and lungs out of the chest, the brain out of the head,
the others out of the belly. A bigger hole lets more out, three at a time at most, and every body has each of them only
once, also when it is torn in two. Heart and brain only come out of the dead.

An organ squeezes out of the hole, swings on its blood vessel or windpipe, and slips off sooner or later, or when
something pulls. It is soft, leaks blood for a few seconds and lies there as long as the body does. A lung loses its air,
a heart beats on for nine seconds and squirts. Size follows the monster. Organs of bodies with green blood are green, and
what has no blood (Lost Souls) has no organs. `g_organsMax` (40) is how many can lie in a level, then the oldest goes.

`"organs" "0"` in a monster's def turns them off for it. `organTest [name]` (cheat) throws one of each, or the one named.
Code: `neo/game/Organs.cpp`, the same file in `neo/d3xp`. Models, materials and textures are our own work, made by
`tools/models/organs/build.py` from the shapes in `shapes.py`; without the pack nothing comes out.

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
torn limbs and guts.

## Your own body (`g_ownBody`, default 1)

Look down and you see your chest, legs and boots, in the pose the model has in that moment: walking, running, crouching,
on stairs. Doom 3 drew nothing there but the view weapon.

- It is the player's own model, drawn a second time for the view from the eyes only, with the head and the arms shrunk
  into the chest (the view weapon brings its arms). Mirrors, other players and the shadow keep the whole model.
- The chest hangs `g_ownBodyBack` units (13) behind the eyes, or they would look into it. The whole model moves there,
  so the shadow fits the legs. Less shows more of the chest and the open collar, more shows only the legs.
- Not shown: in cutscenes and other cameras, in the third person, when dead, flying with noclip, or driving.
- Another player model with another skeleton names what to hide in its entityDef: `"bone_hideOwnBody" "*Luparm *Ruparm
  *loneckcontrol"` (a joint list, `*` = with everything below).
- F10 > Game options: "Own Body When Looking Down". The code is `neo/game_shared/OwnBody.cpp`.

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

## Glass (program `d3remaster_glass.vfp`, `r_currentRenderBlur`)

`d3remaster.py` rebuilds every translucent material with the `glass` surface type (44 in Doom 3,
including id's big windows that already used a heat haze stage) as one stage running our own
program (on the Vulkan renderer `neo/renderer/Vulkan/shaders/remaster_glass.frag`):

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

The Vulkan renderer has no ARB programs, so there are no `.vfp` files: it runs the two programs as GLSL shaders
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

## Liquids and interactive water (program `d3remaster_liquid.vfp`, `r_liquidRipples`)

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
  scales them) and `remaster.cfg` sets `r_vkTessellation 1`, a cvar the engine
  no longer has: its texture relief uses the height maps by itself. `--no-displacement` leaves it out. Details in `docs/VulkanRenderer.md`.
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
