# Breaking glass and bending metal

Doom 3 breaks a window into shards that are cut out of a picture, and the door that the Demon rams in Administration
jumps between ready-made dents. Both can be simulated instead. The idea is the one behind Digital Molecular Matter
(O'Brien and Hodgins, "Graphical Modeling and Animation of Brittle Fracture", 1999; Parker and O'Brien, "Real-Time
Deformation and Fracture in a Game Environment", 2009): fill the thing with small elements, work out the stress in each,
and break it where the stress is higher than the material takes. The code is our own.

| Setting | Default | What it does |
| --- | --- | --- |
| `g_glassFracture` | 1 | Windows crack where the glass is overloaded. 0 = id's shards. For panes that aren't broken yet |
| `g_glassBits` | 3000 | About how many bits a whole window ends up as, real numbers are up to twice that. Fewer are cheaper |
| `g_bendDoors` | 1 | The Demon's door is bent by simulated blows. 0 = id's animation. Read when the door starts to move |

The "Original Doom 3" mode of the launcher switches both off. Multiplayer always uses id's shards.

## Where to start

All of it is in `neo/game_shared`, compiled into both game libraries.

- `GlassSheet` is one flat pane as a mesh of bending triangles. `Hit()` refines the mesh around the blow, `Crack()` does
  one step: solve the bending, open the most overloaded spots, repeat until nothing is overloaded.
- `GlassPane` belongs to an `idBrittleFracture` from its first blow on and decides only how the glass cracks: it turns
  bullets, explosions and monsters into blows, spreads the steps over several tics, and says what still stands and what
  has come loose.
- `idBrittleFracture` (id's class) does everything else, as it always did: when glass may break, the sounds, the
  shards with their collision models and bullet marks, how they fall and fade, and saving. `SetStandingShards()` gives
  it new shards for what still stands, `DropGlass()` a loose piece.
- `GlassBits` are the thousands of small pieces. What comes loose is cut up exactly (`Cut()`), so all bits together are
  the glass that was there. Some fall as shards first and burst on the floor. A bit has no rigid body: it is a point that
  flies, bounces and stays lying where it comes to rest.
- `BendLattice` is a coarse grid of tetrahedra with stiffness, yield and toughness, that carries a detailed model.
- `BendDoor` puts the frame and the door into two lattices and strikes them at the times of id's animation. Another
  door needs a line in `bendModels[]`.

A broken pane never blocks anybody, exactly as in the original, so no level can be left too early or not at all.

## Cost

Only things that are breaking cost anything. The whole level shares four crack steps per tic, a few ms of processor time
for some tics. At most 56 shards per pane fall as rigid bodies at a time. A large window
makes about 5,500 bits: while they fly, for about a second, they cost 1 to 2 ms of processor time per frame, most of it
for sending them to the graphics card (measured on the cloud machine). Lying still they cost no processor time, only
about 10,000 small see-through triangles where they can be seen. An entity keeps at most 12,000 bits.

## Holes in walls

At the two highest gore levels shots break the walls of a level. `g_wallHoles 0` switches it off, and so does the
"Original Doom 3" mode. Multiplayer and cutscenes never have holes.

| `g_gore` | What breaks walls |
| --- | --- |
| 5 (16X) | Every gun and every explosion |
| 4 (8X) | Shotguns and explosions |
| 0 to 3 | Nothing, there are the usual marks |

Where a room lies within 64 units behind the wall the hole goes right through, otherwise it is a crater. Floors only get
shallow ones. Shots, sight and light pass through a hole; players and monsters don't, because the collision model of the
level stays whole. So no level can be left early. Holes are saved. Movers, doors and other entities made of brushes don't
get any.

- `neo/game_shared/WallDamage` has the rules: which shot makes how large a hole (`BulletRadius()`, `BlastRadius()`), whether
  there is enough wall around it, and what passes through it. The limits are at the top: 1,000 holes in a level, 120 of them
  between two areas.
- `neo/renderer/WallHoles` cuts the hole into the triangles of the level, adds its inside, and joins the two areas with a
  portal.

A hole costs 0.5 to 3 ms of processor time once, on the cloud machine, and at most one is cut per frame if they take
longer than `r_holeMsec`. Where hundreds of holes lie in one wall a new one can take more than 10 ms. `r_showHoles 1` prints
the times. Without holes there is no cost.
