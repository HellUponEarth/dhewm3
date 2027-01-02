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
  The door is read and prepared while the level loads and waits for `Start()`. A remade door has 100000 vertexes or more:
  test with one of those, id's has 500 and hides anything that is too slow.

A broken pane never blocks anybody, exactly as in the original, so no level can be left too early or not at all.

## Cost

Only things that are breaking cost anything. The whole level shares four crack steps per tic, a few ms of processor time
for some tics. At most 56 shards per pane fall as rigid bodies at a time. A large window
makes about 5,500 bits: while they fly, for about a second, they cost 1 to 2 ms of processor time per frame, most of it
for sending them to the graphics card (measured on the cloud machine). Lying still they cost no processor time, only
about 10,000 small see-through triangles where they can be seen. An entity keeps at most 12,000 bits.

## Dents and holes in walls and everything else

Shots break the walls of a level the way their material would. `g_wallHoles 0` switches it off, and so does the
"Original Doom 3" mode. Multiplayer and cutscenes never have it.

| `g_gore` | Metal | Rock, brick, concrete |
| --- | --- | --- |
| 5 (16X) | Every gun and explosion bends them, then tears them open | Every gun and explosion breaks pieces out |
| 4 (8X) | They bend | Shotguns and explosions break pieces out |
| 1 to 3 | They bend, less at lower levels | Small chips |
| 0 | The usual marks | The usual marks |

Hardly any material of the game says what it is made of, so a wall is metal unless its type or its name says otherwise:
see `PropMaterial()`.

Where a room lies within 64 units behind the wall a hole goes right through. If not, rock gets a crater, and only the
sheet of a metal wall tears. Floors only get shallow ones. Shots, sight and light pass through a hole; players and
monsters don't, because the collision model of the level stays whole. Nobody can leave a level early or dig through it
either: a dent is never deeper than `MAX_BEND`, or half of a wall that has nothing behind it, however often it is hit.
All of it is saved.

Pipes, curved walls and rough cave rock are not flat, so they are pressed in like clay (`HitSoft()`): dents in metal, chips in
rock. The same goes for doors, lifts, crates, barrels and other props. An entity that is hit gets its own copy of its model,
the others of its kind stay whole, and the dents move with it. It never gets a hole that one can see through, only torn
craters. Left out are models with joints (monsters, animated machines), glass, liquids and screens.

- `neo/game_shared/WallDamage` has the rules: which shot does how much (`BulletBend()`, `BulletRadius()`, `BlastForce()`),
  whether there is enough wall around it, and what passes through. The limits are at the top: 1,000 hits in a level, 120 holes
  between two areas. The shapes of the dents come from the lattice that also bends doors (`BendLattice.h`): when the first
  level starts, `BendPlate()` presses eight plates in, and every hit uses one of them, turned and scaled.
- `neo/renderer/WallHoles` cuts holes into the triangles of the level, adds their inside, joins the two areas with a portal,
  and moves the corners of what bends.

A hit costs about 3 ms of processor time once, on the cloud machine, and at most one is worked on per frame if they take
longer than `r_holeMsec`. Where dozens of shots hit the same place it can take 15 to 25 ms, and a spot that has more than
`MAX_BEND_TRIS` triangles by then takes no more dents. The plates take about 0.3 s of
processor time, spread over the job threads, once per start of the game. `r_showHoles 1` prints the times. Without hits there
is no cost.

## Props that break by what they are made of

Boxes, crates, laptops, monitors and other props break like their material. `g_propBreak 0` switches it off, and so does the
"Original Doom 3" mode. Multiplayer and cutscenes never have it.

| Material | How it breaks |
| --- | --- |
| Wood | splits along the grain into planks, with long splinters |
| Cardboard | the sides come off, tear, crease and bend, with holes where it was shot. No shards |
| Plastic | shards |
| Glass, stone | small pieces, large pieces |
| Screens | the glass falls out except for the rim, and the screen is dark. Laptops break into shards |
| Metal | doesn't break, it dents (see above) |
| Metal pipes | leak steam where they are shot |

`PropMaterial()` says what something is made of. Hardly anything in id's levels does, so the name of the model or the material
decides. An entity in a level or a def overrides it with a key: `"prop_material" "wood"`. There is no wooden crate in the
original game; a crate that is remade in wood only needs that key.

What stays whole, because a level may need it: props that a script names, that something targets or is bound to, that
drop something or that an item lies on; screens with buttons; exploding barrels, which explode; and fixed props that
are higher than a player can jump, or that hold a gap shut (`MustStay()`, `BlocksWay()`). Walls and doors are no props.

- `neo/game_shared/PropBreak` has the rules, and `breakStyles[]` has the numbers for each material: how many pieces, how much
  crumbles, how much damage it takes. Other code breaks a prop with `PropBreak_Break()`.
- `neo/game_shared/PropPiece` is the geometry of a piece. The piece itself is id's `idDebris`, which now can have one instead of a
  model from the disk. The small bits are the `GlassBits` of the windows.
- `neo/game_shared/SteamLeaks` is the steam.

Pieces block nobody. At most `g_propPieces` lie around, then the oldest go. Breaking a prop takes 1 to 3 ms of processor time once
(cloud machine), pieces that lie still cost nothing there. All of it is saved.
