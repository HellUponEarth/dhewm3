# Drivable vehicles

Look at a vehicle and press attack to get in. It rolls on the wheels of Jolt Physics: springs, an engine with five
gears, brakes and tires that slip.

| Key | What it does |
| --- | --- |
| Forward, back | Drive; the key for the other direction brakes first |
| Left, right | Steer, less at high speed |
| Mouse | Look around |
| Jump | Hand brake |
| Attack | Change between the view from behind and the one from the seat |
| Crouch | Get out |

| Setting | Default | What it does |
| --- | --- | --- |
| `g_vehicles` | 1 | 0 = vehicles are only scenery, as in the original. The "Original Doom 3" mode sets it |
| `g_vehicleChaseCamera` | 1 | 0 = start with the view from the seat |

`g_physicsJolt` has to be 1, id's own suspensions only make a vehicle stand. There is no driving in multiplayer.

Monsters attack a vehicle with a driver and hurt the driver, though less (`driverDamage`). What gets in the way of a
fast vehicle is run over. Who survives that stops the vehicle, but can't push it away.

## Where to start

* `neo/game_shared/Vehicle.cpp`: the driver, the camera, what is run over, and the engine worked out from the keys below.
* `idAFEntity_Vehicle` and `idAFEntity_VehicleSimple` in `AFEntity.cpp` are id's classes, extended.
* `neo/game_shared/physics/JoltRagdoll.cpp`, last part: `idPhysics_AF` turns its suspensions into the wheels of Jolt.
* `CreateVehicle` in `neo/framework/JoltPhysics.cpp`: the only place that knows Jolt. Any game library can call it, see
  "Stage 11b" in VulkanRenderer.md.

## Another vehicle

It takes a model with four wheel joints, an articulated figure with one body for the hull, and an entityDef. No code.
`python3 tools/d3r/vehicles.py <folder>` writes all of that for the Mars rover of the game, and a test level
(`map test/vehicles`, after `dmap test/vehicles`). The model stays where it is, in the player's own copy of the game.

* x points forward in the model. A pose in which the hull is level and the wheels are straight has to be its first frame.
* The middle of the hull's box is its center of weight. Too high, and the vehicle tips over in curves.
* The density of the hull decides how heavy it is against what it hits. A rover has 0.0018.

Keys of the entityDef, `"spawnclass" "idAFEntity_VehicleSimple"`. Lengths are in units, about 40 to a meter.

| Key | Default | |
| --- | --- | --- |
| `drivable` | 0 | 1 = the player may get in |
| `topSpeed` | 0 | Units per second, a running marine makes 220. 0 = no engine |
| `acceleration` | 300 | Units per second, per second, in first gear |
| `brakes` | 500 | The same for the brakes |
| `fourWheelDrive` | 1 | 0 = only the front wheels pull |
| `steerAngle` | 30 | Degrees, of the front wheels |
| `steerSpeed` | 5 | How fast they turn, degrees per 1/60 second |
| `grip` | 1 | More holds better, less slides |
| `maxTilt` | 50 | Degrees it can lean over at most, so it never ends on its roof |
| `wheelJointFrontLeft`, `...FrontRight`, `...RearLeft`, `...RearRight` | | Joints of the wheels |
| `wheelRadius` | 20 | |
| `wheelWidth` | 0.6 of the radius | |
| `wheelInset` | 0 | From the joint out to the middle of the tire |
| `suspensionUp`, `suspensionDown` | `g_vehicleSuspension...` | How far a wheel moves from its place in the model |
| `springFrequency` | 1.6 | Swings per second. Less is softer |
| `springDamping` | 0.5 | 0 = swings on and on, 1 = not once |
| `eyesJoint`, `eyesOffset` | "eyes", 0 0 64 | Where the driver's eyes are: a joint, or without one a place in the model |
| `chaseDistance`, `chaseHeight`, `chasePitch` | 260, 60, 8 | The camera behind it |
| `exitSize` | the hull | Half its size with the wheels, to get out beside it |
| `driverDamage` | 0.4 | Share of the damage that reaches the driver |
| `def_run_over`, `runOverSpeed` | none, 300 | Damage at this speed to whom it hits |
| `def_headlight1`, `headlight1`, `...2` | | A light and its place in the model, on while somebody drives |
| `smoke_vehicle_dust` | muzzlesmoke | Behind the wheels |
| `snd_engine`, `engineVolumeIdle`, `engineVolume` | none, -10, 0 | A loop, with its volume in decibels standing and at full speed |
