# Spreading fire, steam leaks and what props are made of

Written by Claude (AI). Game code only, for Doom 3 and Resurrection of Evil, single player.

## What a prop is made of: `neo/game_shared/PropMaterial`

`PropMaterial( entity )` answers wood, cardboard, cloth, metal, glass, screen, fuel and so on. Fire, breaking and dents all
ask it, so that wood is wood for each of them. It looks at the key `prop_material` of the entity, the words in the name of
its model and then at its largest surface. To correct a single prop, give it that key in its entityDef or in the level.

## Fire: `neo/game_shared/FireSpread`

* Things that burn: cardboard, cloth, wood, fuel barrels and oil on the floor. `Fuel()` says how fast each catches fire and
  how long it burns (10 to 24 seconds).
* What starts a fire: explosions, balls of fire, exploding barrels, and shots into oil (one in three). A fire that the level
  itself has lights oil, and props that were moved to it, but not what the level put beside it.
* A fire warms what is within 30 units, twice as far above it, and not through walls. The heat adds up and is lost again after
  three seconds away from the fire.
* Barrels leak oil where they are shot. Exploding barrels in a fire go off and throw burning oil around.
* It always ends. A thing burns once. Then wood, cardboard and other things that break fall apart in black pieces (docs/BreakingGlass.md), the rest stays there, black. A burning prop that is shot to pieces leaves a few burning pieces. At most `g_fireSpreadMax` things burn together.
* The living are hurt (5 every half second), but nobody is stopped by it. Neither the living nor the dead catch fire, and
  bodies give off no embers.

The flames and the smoke are two particle systems made in `MakeFlames()` from id's pictures. The live gas of the renderer
(`r_vkVolumetricParticles`) takes them over like any other, with its own limit of frame time. The oil uses the outline
of a puddle in the gore pack; without the pack there is no oil.

| Setting | Default | |
|---|---|---|
| `g_fireSpread` | 1 | 0 = things don't burn, as in the original |
| `g_fireSpreadMax` | 10 | things that burn at the same time |
| `g_fireSpreadLights` | 3 | how many of them, the nearest ones, give light and sound |
| `g_fireSpreadDebug` | 0 | prints what catches fire and what ends |

From other code: `fireSpread.Ignite( entity, attacker )`, and `fireSpread.PassOn( from, piece )` for the pieces of something
that breaks while it burns.

## Steam: `neo/game_shared/SteamLeaks`

`steamLeaks.Add( origin, direction, strength, pipe )` lets steam blast out of a pipe for up to 14 seconds and then die down.
`g_steamLeaks` (6) is how many blow at the same time, 0 = none.

## Saved games

Both keep their state in blocks of their own, `fire` and `steamLeaks`, which older builds skip.
