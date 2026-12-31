# Finding your way around the code

Start here if you want to change something and don't know which file to open. Every file begins with a few
lines that say what it does and which function to look at first, so this page only has to get you to the file.

All paths are inside `neo/`.

## Where things live

| Folder | What is in it |
| --- | --- |
| `framework/` | Everything that is not drawing, sound or gameplay: startup, the main loop, files, console, cvars, commands, decls, savegames, jobs |
| `game/` | Doom 3's gameplay, built as its own library (`base`) |
| `d3xp/` | The same for Resurrection of Evil. Most files are twins of `game/`: **a change in one belongs in the other** |
| `game_shared/` | Our additions that are the same for both games (gore, cloth, Jolt, monsters thinking in turns). There is one copy, and each game compiles it against its own headers |
| `renderer/` | The front end: what is visible, materials, models, images |
| `renderer/Vulkan/` | The back end: everything that talks to the graphics card. The shaders are in `shaders/` |
| `sound/` | Sound shaders, mixing, streaming, echo |
| `ui/` | The language of `.gui` files: menus, HUD and the screens in the levels |
| `cm/` | Collision models: what a moving box or line hits |
| `idlib/` | Strings, lists, vectors, matrices, the lexer and parser. Used by all of the above |
| `sys/` | Window, input, network, threads and crash reports, one folder for each operating system |
| `tools/compilers/` | `dmap` (map compiler), `aas` (paths for monsters), `renderbump` (normal maps), `roqvq` (videos) |
| `framework/studio/` | Studio, the level editor in the engine |
| `libs/` | Other people's code. Leave it as it ships |

The engine is one program, the game is a library it loads. They only see each other through the classes in
`framework/Game.h`. If you change one of those, raise `GAME_API_VERSION` and build everything again.

## One frame

```
idCommonLocal::Frame                    framework/Common.cpp
    Sys_GenerateEvents                  sys/events.cpp              mouse and keyboard
    idSessionLocal::Frame               framework/Session.cpp       how many tics are due
        idGameLocal::RunFrame           game/Game_local.cpp         one step of the world, 120 a second (g_gameHz)
            idPlayer::Think             game/Player.cpp
            idAI::Think                 game/ai/AI.cpp
    idSessionLocal::UpdateScreen        framework/Session.cpp
        idPlayerView::RenderPlayerView  game/PlayerView.cpp         camera, HUD, screen effects
        R_RenderView                    renderer/tr_main.cpp        what is visible, list of surfaces
    idRenderSystemLocal::EndFrame       renderer/RenderSystem.cpp   hands the list to renderer/Vulkan/
```

## I want to change...

### Gameplay

Look at the def and script files in the pk4s first. Damage, ammo, health, speed and most of what a monster or
weapon does is text you can edit without building anything.

| What | Where |
| --- | --- |
| Player: walking, damage, inventory, PDA | `game/Player.cpp`; how the body moves: `game/physics/Physics_Player.cpp` |
| Weapons | `game/Weapon.cpp`; what flies out of them: `game/Projectile.cpp` |
| Monsters | `game/ai/AI.cpp`; finding a way: `game/ai/AI_pathing.cpp`; what scripts can call: `game/ai/AI_events.cpp` |
| Loading what the scripts of a level spawn | `game_shared/PrecacheSpawns.cpp` |
| How often monsters think | `game_shared/ecs/AISystems.cpp` |
| Steps of the game a second, and how code that runs in every step has to handle time | `game_shared/GameSteps.cpp` |
| Mouths and expressions of talking characters | the poses: `game_shared/FaceAnim.cpp`; what is heard in a voice: `sound/snd_speech.cpp`. See [TalkingFaces.md](TalkingFaces.md) |
| Skin that folds when a pose presses it together | measured per vertex in `renderer/Vulkan/shaders/skin.comp`, drawn in `shaders/skin_wrinkles.glsl`. See [SkinWrinkles.md](SkinWrinkles.md) |
| Damage by body part, pain, ragdolls | `game/Actor.cpp`, `game/AFEntity.cpp` |
| Doors, lifts, trains | `game/Mover.cpp` |
| Pickups | `game/Item.cpp` |
| Triggers and what they set off | `game/Trigger.cpp`, `game/Target.cpp` |
| Crates, barrels | `game/Moveable.cpp` |
| Lights, small entities | `game/Light.cpp`, `game/Misc.cpp` |
| Physics of ragdolls, boxes | `game/physics/Physics_AF.cpp`, `game/physics/Physics_RigidBody.cpp`; with `g_physicsJolt 1` (default): `game_shared/physics/JoltRagdoll.cpp`, `game_shared/physics/JoltWorld.cpp`, and the engine's side in `framework/JoltPhysics.cpp` |
| Script language | `game/script/Script_Compiler.cpp`, `game/script/Script_Interpreter.cpp`; the calls: `game/script/Script_Thread.cpp` |
| Cheats and test commands | `game/gamesys/SysCmds.cpp` |
| Multiplayer | `game/MultiplayerGame.cpp`, `game/Game_network.cpp` |

A gameplay change to stock Doom 3 also needs a row in `framework/OriginalDoom3.cpp`, which switches ours off
for people who want the original game.

### Gore

| What | Where |
| --- | --- |
| How much blood, where it lands, which monster bleeds red, green or not at all | `game_shared/Gore.cpp` |
| Liquid blood | `game_shared/BloodFluid.cpp`, simulated by `framework/fluid/FluidSim.cpp` or on the card by `renderer/Vulkan/vk_fluid.cpp` |
| Holes in bodies, limbs that burst | `game_shared/Tear.cpp`; the pieces that fly off: `game_shared/Flesh.cpp` |
| Cuts of the chainsaw | `game_shared/Slash.cpp` |
| The mesh of a torn body | `renderer/CarveMesh.cpp`, on a thread of `renderer/ModelCarve.cpp` |
| Bleeding to death | `game_shared/Bleeding.cpp` |
| Guts, organs | `game_shared/Guts.cpp`, `game_shared/Organs.cpp` |
| What each weapon does to a body | `game_shared/Wounds.cpp` |
| The rim and the strands of a wound | `renderer/CarveRim.cpp`, `game_shared/Sinew.cpp` |
| Monsters that hold a wound or crawl | `game_shared/WoundReact.cpp`; slow deaths and twitching bodies: `game_shared/DeathThroes.cpp` |
| Bloody footprints and smears | `game_shared/BloodTracks.cpp` |
| Sounds of all that | `game_shared/GoreSounds.cpp` |
| Heads whose eyes follow you | `game_shared/Watchers.cpp` |

### Horror and atmosphere

| What | Where |
| --- | --- |
| When something scary happens | `game_shared/Horror.cpp` |
| How fights follow the health and ammunition | `game_shared/Horror.cpp`, `MayAttack()` |
| What happens then; a new scare goes here | `game_shared/Scares.cpp` |
| Subtitles and what is drawn over the HUD | `game_shared/RemasterHud.cpp` |
| Supplies on and off the main path | `game_shared/RemasterExplore.cpp` |
| Cloth | `game_shared/Cloth.cpp` |
| Monsters that flinch and breathe on top of their animations | `game_shared/ProcAnim.cpp` |
| Monsters that flow from one animation into the next | `game_shared/PoseInertia.cpp` |

### Graphics

| What | Where |
| --- | --- |
| New word in a material | `renderer/Material.cpp` |
| Loading and compressing textures | `renderer/Image_load.cpp`, `renderer/Image_files.cpp`; the cache of compressed ones: `renderer/ImageCacheFile.cpp`; loading while you play: `renderer/ImageStreaming.cpp` |
| Models | `renderer/Model.cpp`, `renderer/Model_md5.cpp`, `renderer/Model_iqm.cpp`; monsters skinned on the card: `renderer/GpuSkinning.cpp`, `renderer/Vulkan/vk_skin.cpp` |
| Real 3D from flat textures | `renderer/ReliefMesh.cpp`; models in place of wall pictures: `renderer/WallPanels.cpp` |
| Holes and dents in walls | what a shot does: `game_shared/WallDamage.cpp`; how the wall is cut: `renderer/WallHoles.cpp` |
| Spreading fire | what burns and how fast: `Fuel()` in `game_shared/FireSpread.cpp`; what a prop is made of: `game_shared/PropMaterial.cpp`; see [SpreadingFire.md](SpreadingFire.md) |
| Drops, blood, frost on the visor | how drops run and dry: `renderer/Visor.cpp`; the look: `renderer/Vulkan/shaders/post_visor.comp`; what hits the glass: `game_shared/VisorDrops.cpp`; see [Visor.md](Visor.md) |
| What gets drawn at all | `renderer/tr_main.cpp`, `renderer/tr_light.cpp`, `renderer/RenderWorld_portals.cpp` |
| Copying the next rooms to the card before they are seen | `renderer/MeshesAhead.cpp`, `VK_Scene_MeshesAhead` in `renderer/Vulkan/vk_scene.cpp` |
| Order of the passes | `renderer/Vulkan/vk_backend.cpp` |
| A new pass: buffers, images, bindings, loading a shader | the helpers in `renderer/Vulkan/vk_common.cpp`; a short pass to copy: `renderer/Vulkan/vk_sss.cpp` |
| Lights and shadows | `renderer/Vulkan/vk_lighting.cpp`, `renderer/Vulkan/shaders/lighting.comp` |
| Ray tracing | `renderer/Vulkan/vk_raytrace.cpp`; path tracer: `renderer/Vulkan/vk_pathtracer.cpp` |
| Bounce light, reflections | `renderer/Vulkan/vk_gi.cpp`, `renderer/Vulkan/vk_reflections.cpp`; on glass: `renderer/GlassReflections.cpp` |
| Darkness in corners (ambient occlusion) | `renderer/Vulkan/vk_rtao.cpp` |
| How dark the game is | the five values named at `r_vkExposure` in `renderer/Vulkan/vk_post.cpp` |
| Bloom, exposure, blur, film look | `renderer/Vulkan/vk_post.cpp` |
| The colour mood of a level, detail in bright lamps | `renderer/LevelMood.cpp`, `renderer/Vulkan/shaders/post_mood.glsl` |
| Fog | `renderer/Vulkan/vk_gi.cpp`, `renderer/Vulkan/shaders/fog_inject.comp` |
| Sky, sun, dust and storms of Mars | `renderer/MarsSky.cpp` (weather, places), `renderer/Vulkan/shaders/sky_common.glsl` (look), `renderer/Vulkan/vk_sky.cpp` |
| Frost, breath and shimmering air by room | which room is how cold: `TEMP_BUILT_IN` in `renderer/RoomTemperature.cpp`, or `roomTemp` in the game; look: `shaders/frost_surface.glsl`, `shaders/room_shimmer.frag`; breath: `game_shared/Breath.cpp`; see [RoomTemperature.md](RoomTemperature.md) |
| Videos on screens and in cutscenes | `renderer/Cinematic.cpp` (the game's RoQ files), `renderer/CinematicHD.cpp` (remastered ones, [HDVideos.md](HDVideos.md)) |
| Upscaling | `renderer/Vulkan/vk_fsr.cpp` |
| Smoke, fire, particles | `renderer/Vulkan/vk_gas.cpp`, `renderer/Vulkan/vk_particles.cpp`; sparks and their light: `renderer/Vulkan/vk_sparks.cpp`, `renderer/Vulkan/vk_spark_lights.cpp` |
| Blood stains and bullet holes | `renderer/DecalVolumes.cpp` makes them, `renderer/Vulkan/vk_decals.cpp` draws them. How blood looks on a surface: `renderer/Vulkan/shaders/decal_blend.glsl` |
| Dust, grime and rust the engine adds by itself | `renderer/Vulkan/vk_weather.cpp` (which material gets how much), `renderer/Vulkan/shaders/weather.comp` (where it shows and how it looks), `weather_corners.comp` (what counts as a corner) |
| Grime, blood and signs of the level | `renderer/LevelDecals.cpp` (`R_DecalAdds` in `renderer/RenderCommon.cpp` decides which ones only add light), `renderer/Vulkan/vk_level_decals.cpp` |
| Stains cut from triangles (on glass, and everywhere with `r_decalVolumes 0`) | `renderer/ModelDecal.cpp`, `renderer/Vulkan/shaders/decal.frag` |

After changing a shader run `renderer/Vulkan/shaders/compile_shaders.py`. It writes `vk_shaders.cpp`; never
edit that file by hand. More in [VulkanRenderer.md](VulkanRenderer.md).

### Menus, sound, input

| What | Where |
| --- | --- |
| Main menu commands | `framework/Session_menu.cpp`; the menu itself is a `.gui` in the pk4s |
| F10 settings menu | `framework/Dhewm3SettingsMenu.cpp` |
| Launcher | `framework/Launcher.cpp` |
| Graphics presets for each card | `framework/GraphicsPresets.cpp`, [GraphicsPresets.md](GraphicsPresets.md) |
| New kind of GUI window | `ui/Window.cpp`, `AllocWindow` |
| How GUIs are drawn | `ui/DeviceContext.cpp` |
| Sound volume, echo, streaming | `sound/snd_world.cpp`, `sound/snd_system.cpp` |
| Ray traced sound | `sound/snd_raytrace.cpp`; the sound waves of a level, worked out beforehand: `sound/snd_wavebake.cpp`, `sound/snd_waves.cpp` |
| Voice controls | `framework/VoiceControl.cpp`, [VoiceControls.md](VoiceControls.md) |
| Keys and gamepad | `sys/events.cpp`, `framework/KeyInput.cpp`, `framework/UsercmdGen.cpp` |

### Engine

| What | Where |
| --- | --- |
| Startup, shutdown, errors | `framework/Common.cpp` |
| Which folder or pk4 a file comes from | `framework/FileSystem.cpp` |
| Loading a level, savegames | `framework/Session.cpp` |
| Writing savegames and settings, backups | `framework/SafeFile.cpp`, `framework/SettingsBackup.cpp` |
| Work on several processor cores | `framework/JobSystem.h`, [EngineCore.md](EngineCore.md) |
| Quake 4 and Prey | `framework/GameProfile.cpp`, `framework/EngineModule.h`; Quake 4's effects: `renderer/EffectSystem.cpp`, its decls: `framework/DeclQ4Types.cpp` |
| Measuring speed | `framework/Benchmark.cpp`, `framework/FrameTimes.cpp` |
| Building the game arranged for how it is played | `sys/cmake/ProfileGuided.cmake`, [ProfileGuidedOptimization.md](ProfileGuidedOptimization.md) |
| Studio's editors | `framework/studio/Studio.cpp`, `StudioFxEditor.cpp`, `StudioMaterialEditor.cpp` next to it |
| Crash reports | `sys/crash_public.h`, [CrashReports.md](CrashReports.md) |

## Before you write something new

Most of what you need is here already, from id or from us. Search the list of everything the code has:

```
python3 tools/api/api.py find nearest point triangle
```

It looks in names and descriptions, and knows words that mean the same. The whole list is in [API](API/README.md).
If one of id's classes does nearly what you want, extend it. A second system beside it has to be kept working twice.

Shared pieces that are easy to miss:

| What | Where |
| --- | --- |
| Small shader functions: brightness, random numbers, packing of normals | `renderer/Vulkan/shaders/math.glsl` |
| Triangles of the scene, for shaders that trace rays | `renderer/Vulkan/shaders/scene_geometry.glsl` |
| Work on a thread of its own, picked up when it is done | `renderer/Vulkan/vk_workerthread.h` |
| Flesh that slides along walls, or hangs from a wound | `SlidePoint` and `WoundOrigin` of `idTearManager`, `game_shared/Tear.cpp` |
| Bending an arm or a leg | `idIK::SolveTwoBones`, `game/IK.cpp` |

After adding or renaming something, make the list again. [API](API/README.md) says how.

## How to add...

**A cvar.** One static line next to the code that reads it. It registers itself.

```cpp
static idCVar g_example( "g_example", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL, "what it does; 0 = off" );
```

**A console command.** `cmdSystem->AddCommand` in the `Init()` of your system, or in
`idGameLocal::InitConsoleCommands` for the game.

**An entity.** Derive from `idEntity`, add `CLASS_PROTOTYPE` to the class and `CLASS_DECLARATION` to the `.cpp`,
write `Spawn`, `Save` and `Restore`, and an entityDef whose `spawnclass` names the class. `game/Target.cpp` is
full of small ones to copy. Anything `Save` writes, `Restore` must read in the same order. What you add to a
class that is saved already goes into a block of its own, see [SafeSaves.md](SafeSaves.md).

**A script call.** An `idEventDef` and an `EVENT` line in the entity's `CLASS_DECLARATION`, then the line in
`script/doom_events.script` in the pk4.

**A source file.** Its line in `neo/CMakeLists.txt`, in `src_game_shared` if it is
game code of ours. Then run CMake again.

## Style

It is id Software's own, from their Code Style Conventions:

- Real tabs, four spaces wide. Braces around every `if`, `for` and `while`, also around a single line; `} else {`.
- Spaces inside parentheses: `x = ( y * 0.5f );`. Floats end in `f` unless a double is needed.
- `FunctionName`, `variableName`, `someType_t`, `idClassName`, `ENUM_CONSTANT`. A function that calls itself ends in `_r`.
- `const` on everything that doesn't change, before the type: `const int *p`.
- A class shows its public part first, then protected, then private, and in each the variables before the methods.
  Types stand in one column and names in the next.
- Avoid several functions with the same name. `GetAnimByIndex` and `GetAnimByName` say more than two `GetAnim`.
- A box with its name above every function, a wide one above every class:

```cpp
/*
====================
FunctionName

	What it does, or why it is the way it is
====================
*/
```

Say in comments why something is the way it is, not what the next line does. If you must be clever, leave the
simple version in the comment.

Changes in files that came from id are marked `Code Modification - Topic`, so they can be told from the
original. Files that are ours have no marks.
