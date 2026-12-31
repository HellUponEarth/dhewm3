# game_shared-ecs

Made by tools/api/api.py, see [README](README.md).

## neo/game_shared/ecs/AISystems.cpp (ours)

- typedef `typedef struct steerBatch_t steerBatch_t` AI_SteeringSystem
- function `bool AISystems_BatchSteering( void )`
- function `float AISystems_FullRateDistance( void )` g_aiThinkFullDistance
- function `int AISystems_TurnPeriod( void )` 60 Hz tics from one turn of a monster to the next, 1 = no turns
- function `static void AI_HearingSystem( void )` A noise only counts for one tic, a monster that isn't due in it has to be told later.
- function `static void AI_SteeringJob( void *data, int begin, int end )`
- function `static void AI_SteeringSystem( void )`
- function `void AISystems_Clear( void )`
- function `void AISystems_CountTurn( aiTurnReason_t reason )`
- function `void AISystems_Init( void )`
- function `void AISystems_PrintInfo( int frames )`
- variable `static int numSteerDifferences`
- variable `static int numSteered`
- variable `static int[5] turnCounts`
- variable `static steerBatch_t steerBatch`
- cvar `g_aiBatchSteering "1"` works out how monsters get around each other in one batch on several processor cores, from the positions at the start of a tic. 0 = one after the other, the original behaviour; 2 = also checks that both ways give the same result
- cvar `g_aiThinkFullDistance "192"` with g_aiThinkRate: monsters this close to their enemy decide in every tic
- cvar `g_aiThinkRate "15"` how many times a second a monster looks around and decides what to do; movement and attacks always run at full rate. 0 or 60 = in every tic, the original behaviour
- struct `struct steerBatch_t` AI_SteeringSystem
- member `idList<aiSteer_t *> steerBatch_t::steers`
- member `idList<const idAI *> steerBatch_t::monsters`

## neo/game_shared/ecs/AISystems.h (ours)

- enum `enum aiTurnReason_t` aiTurn_t::reason, why a monster got its turn
- typedef `typedef enum aiTurnReason_t aiTurnReason_t` aiTurn_t::reason, why a monster got its turn
- typedef `typedef struct aiSteer_s aiSteer_t`
- typedef `typedef struct aiTurn_s aiTurn_t`
- variable `idEcsPool<aiSteer_t> aiSteers`
- variable `idEcsPool<aiTurn_t> aiTurns`
- constant `AITURN_ACTION = 2` attacking or another action its script waits for
- constant `AITURN_ALWAYS = 4` bosses, cutscenes, g_aiThinkRate 0
- constant `AITURN_CLOSE = 1` near its enemy
- constant `AITURN_EVENT = 3` hurt, pushed, triggered, arrived, new state, heard something
- constant `AITURN_SCHEDULED = 0`
- constant `NUM_AITURN_REASONS = 5`
- struct `struct aiSteer_s`
- member `bool aiSteer_s::failed` GetPointOutsideObstacles found no valid point, for the warning
- member `bool aiSteer_s::found` what FindPathAroundObstacles returned
- member `bool aiSteer_s::hasGoal` goal is still what the monster wants, until its next turn
- member `bool aiSteer_s::hasPath` written by the steering system
- member `bool aiSteer_s::wanted` written by the monster work out a way to wantedGoal before the next tic
- member `idEntityPtr<idEntity> aiSteer_s::firstObstacle`
- member `idEntityPtr<idEntity> aiSteer_s::seekPosObstacle`
- member `idEntityPtr<idEntity> aiSteer_s::startPosObstacle`
- member `idVec3 aiSteer_s::goal`
- member `idVec3 aiSteer_s::pathGoal`
- member `idVec3 aiSteer_s::seekPos`
- member `idVec3 aiSteer_s::wantedGoal`
- member `int aiSteer_s::goalCommand` moveCommand_t it belongs to
- member `int aiSteer_s::pathCommand`
- member `int aiSteer_s::wantedCommand`
- struct `struct aiTurn_s`
- member `bool aiTurn_s::always` never waits: bosses
- member `bool aiTurn_s::hadMoveDone` AI_MOVE_DONE at the last tic
- member `idEntityPtr<idActor> aiTurn_s::heard` who made a noise since its last turn
- member `int aiTurn_s::everyFrameUntil` gameLocal.time
- member `int aiTurn_s::lastFrame` gameLocal.framenum60 of its last turn

## neo/game_shared/ecs/Ecs.cpp (ours)

- function `static double Ecs_Milliseconds( void )`
- method `idEcs::idEcs( void )`
- method `static void idEcs::Info_f( const idCmdArgs &args )` "ecs_info"
- method `void idEcs::AddSystem( const char *name, ecsSystemFunc_t func )` in the order they run
- method `void idEcs::Clear( void )` new map, map shutdown
- method `void idEcs::ForEach( const char *name, void (*)(void *, int, int) func, void *data, int count, int minBatch )` calls func( data, begin, end ) for parts of [0, count), on several cores if there are any, and waits for all of them
- method `void idEcs::RemoveEntity( int entityNum )` its components
- method `void idEcs::RunFrame( void )` once per game tic, before the entities think
- method `idEcsPoolBase::idEcsPoolBase( const char *poolName )`

## neo/game_shared/ecs/Ecs.h (ours)

- typedef `typedef void (*)() ecsSystemFunc_t` a system runs on the main thread, Run() may hand parts of it to the cores with ForEach()
- variable `idEcs ecs`
- class `class idEcs` All components of all entities, one pool for each kind.
- member `ecsSystem_t[16] idEcs::systems`
- member `int idEcs::numFrames` since the last ecs_info
- member `int idEcs::numSystems`
- constant `idEcs::MAX_SYSTEMS = 16`
- struct `struct idEcs::ecsSystem_t`
- member `const char *idEcs::ecsSystem_t::name`
- member `double idEcs::ecsSystem_t::msec` since the last ecs_info
- member `ecsSystemFunc_t idEcs::ecsSystem_t::func`
- class `class idEcsPool : idEcsPoolBase` The components of one kind. Removing one moves the last one into its place, so an index or a pointer is only good until the next Add() or Remove(); keep entity numbers instead.
- method `idEcsPool::idEcsPool<type>( const char *poolName )`
- method `type &idEcsPool::Add( int entityNum )` all zero; the one it already has is reset
- method `type &idEcsPool::operator[]( int index )`
- method `type *idEcsPool::Get( int entityNum )` NULL if the entity has none
- method `virtual void idEcsPool::Clear( void )`
- method `virtual void idEcsPool::Remove( int entityNum )`
- member `idList<type> idEcsPool::components`
- class `class idEcsPoolBase` Entity Component System Doom 3 keeps everything an entity knows in one large object (an idAI is about 10 KB) and lets every object update itself, one after the other. Work that is the same for many entities can't be spread over the processor cores that way, and can't be planned for the group as a whole. Here such work is moved out of the objects, step by step: - An entity is still its number ...
- method `const char *idEcsPoolBase::GetName( void ) const`
- method `idEcsPoolBase *idEcsPoolBase::Next( void ) const`
- method `idEcsPoolBase::~idEcsPoolBase( void )`
- method `int idEcsPoolBase::EntityNum( int index ) const` number of the entity that component 'index' belongs to
- method `int idEcsPoolBase::Num( void ) const`
- method `static idEcsPoolBase *idEcsPoolBase::First( void )`
- method `virtual void idEcsPoolBase::Clear( void )`
- method `virtual void idEcsPoolBase::Remove( int entityNum )`
- variable `static idEcsPoolBase *idEcsPoolBase::first`
- member `const char *idEcsPoolBase::name`
- member `idEcsPoolBase *idEcsPoolBase::next`
- member `idList<int> idEcsPoolBase::owners` parallel to the components
- member `short[4096] idEcsPoolBase::slots` entity number -> index, NO_COMPONENT
- constant `idEcsPoolBase::NO_COMPONENT = -1`
