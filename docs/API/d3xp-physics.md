# d3xp-physics

Made by tools/api/api.py, see [README](README.md).

## neo/d3xp/physics/Force_Grab.cpp

- method `float idForce_Grab::GetDistanceToGoal( void )` Get the distance from object to goal position
- method `idForce_Grab::idForce_Grab( void )`
- method `idForce_Grab::~idForce_Grab( void )`
- method `static idClass *idForce_Grab::CreateInstance( void )`
- method `virtual idTypeInfo *idForce_Grab::GetType( void ) const`
- method `virtual void idForce_Grab::Evaluate( int time )`
- method `virtual void idForce_Grab::RemovePhysics( const idPhysics *phys )`
- method `void idForce_Grab::Init( float damping )` initialize the drag force
- method `void idForce_Grab::Restore( idRestoreGame *savefile )`
- method `void idForce_Grab::Save( idSaveGame *savefile ) const`
- method `void idForce_Grab::SetGoalPosition( const idVec3 &goal )` update the goal position
- method `void idForce_Grab::SetPhysics( idPhysics *physics, int id, const idVec3 &goal )` set physics object being dragged

## neo/d3xp/physics/Force_Grab.h

- class `class idForce_Grab : idForce` Drag force
- variable `static idEventFunc<idForce_Grab>[] idForce_Grab::eventCallbacks`
- variable `static idTypeInfo idForce_Grab::Type`
- member `float idForce_Grab::damping` properties
- member `float idForce_Grab::distanceToGoal`
- member `idPhysics *idForce_Grab::physics` positioning physics object
- member `idVec3 idForce_Grab::goalPosition`
- member `int idForce_Grab::id` clip model id of physics object
