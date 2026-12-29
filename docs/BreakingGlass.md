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
