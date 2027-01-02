# Carrying objects

Look at a crate, a barrel, a box or a chair and press the key to pick it up. The gun is lowered as long as the hands are
full.

| Key | What it does |
| --- | --- |
| Pick Up / Put Down (`_impulse41`) | Picks up what you look at, puts down what you carry |
| Attack | Throws it |
| Any weapon key, the PDA | Puts it down first |

The key is E, or the first free one of G, V, B, X, H, K and J if E is taken. A config gets it once; it is in the key
bindings of the settings menu (F10), "Pick Up / Put Down".

| Setting | Default | What it does |
| --- | --- | --- |
| `g_carry` | 1 | 0 = off, as in the original. The "Original Doom 3" mode sets it |

* Small things fly further, large ones hurt more and make the player a little slower.
* A barrel that explodes does so at the first hard impact after a throw. Put down with the key it stays whole.
* An object stops at walls, and so does the player behind it. Turned towards a wall from close by, he steps back to make
  room. An object that stays out of reach or squeezed for three quarters of a second slips out of the hands.
* Turning round swings it around the player. On stairs it is lifted over the steps.
* The player and the object don't collide while it is carried, and after that until they are apart.
* There is no carrying in multiplayer.

## For level makers

Any `idMoveable` can be carried if it can be pushed, its longest side is no more than 72 units and the box around it holds
no more than 90,000 cubic units (a crate of 44 units).

| Key of the entity | What it does |
| --- | --- |
| `noGrab` | 1 = it stays where it is, as for the Grabber of Resurrection of Evil |
| `def_throwDamage` | Damage of a throw, `damage_fists` if not set. 0.25 to 2.5 times of it, depending on size and speed |

## Where to start

`neo/game_shared/Carry.cpp`, its first comment says which function does what. The state is in id's `idDragEntity`
(`GameEdit.h`), and `idMoveable::Collide` asks it what an impact does. Savegames hold it in the block "carry" of the player.
