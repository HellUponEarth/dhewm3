# d3xp

Made by tools/api/api.py, see [README](README.md).

## neo/d3xp/AFEntity.cpp

- constant `const idEventDef EV_Harvest_SpawnHarvestEntity` idAFEntity_Harvest
- constant `const idEventDef EV_Harvest_SpawnHarvestTrigger` idHarvestable
- constant `const idEventDef EV_Vehicle_setSteeringSpeed`
- constant `const idEventDef EV_Vehicle_setTorque`
- constant `const idEventDef EV_Vehicle_setVelocity` idAFEntity_VehicleAutomated
- constant `const idEventDef EV_Vehicle_setWaypoint`
- macro `#define HIT_WAYPOINT_THRESHOLD` idAFEntity_VehicleAutomated::Think
- method `virtual bool idAFEntity_Gibbable::Collide( const trace_t &collision, const idVec3 &velocity )`
- method `void idAFEntity_Gibbable::SetThrown( bool isThrown )`
- method `idAFEntity_Harvest::idAFEntity_Harvest( void )`
- method `idAFEntity_Harvest::~idAFEntity_Harvest( void )`
- method `static idClass *idAFEntity_Harvest::CreateInstance( void )`
- method `virtual idTypeInfo *idAFEntity_Harvest::GetType( void ) const`
- method `virtual void idAFEntity_Harvest::Gib( const idVec3 &dir, const char *damageDefName )`
- method `virtual void idAFEntity_Harvest::Think( void )`
- method `void idAFEntity_Harvest::Event_SpawnHarvestEntity( void )`
- method `void idAFEntity_Harvest::Restore( idRestoreGame *savefile )`
- method `void idAFEntity_Harvest::Save( idSaveGame *savefile ) const`
- method `void idAFEntity_Harvest::Spawn( void )`
- method `static idClass *idAFEntity_VehicleAutomated::CreateInstance( void )`
- method `virtual idTypeInfo *idAFEntity_VehicleAutomated::GetType( void ) const`
- method `virtual void idAFEntity_VehicleAutomated::Think( void )`
- method `void idAFEntity_VehicleAutomated::Event_SetSteeringSpeed( float _steeringSpeed )`
- method `void idAFEntity_VehicleAutomated::Event_SetTorque( float _torque )`
- method `void idAFEntity_VehicleAutomated::Event_SetVelocity( float _velocity )`
- method `void idAFEntity_VehicleAutomated::Event_SetWayPoint( idEntity *_waypoint )`
- method `void idAFEntity_VehicleAutomated::PostSpawn( void )`
- method `void idAFEntity_VehicleAutomated::Spawn( void )`
- method `bool idHarvestable::GetFxOrientationAxis( idMat3 &mat )`
- method `idHarvestable::idHarvestable( void )`
- method `idHarvestable::~idHarvestable( void )`
- method `static idClass *idHarvestable::CreateInstance( void )`
- method `virtual idTypeInfo *idHarvestable::GetType( void ) const`
- method `virtual void idHarvestable::Think( void )`
- method `void idHarvestable::BeginBurn( void )`
- method `void idHarvestable::BeginFX( void )`
- method `void idHarvestable::CalcTriggerBounds( float size, idBounds &bounds )`
- method `void idHarvestable::Event_SpawnHarvestTrigger( void )`
- method `void idHarvestable::Event_Touch( idEntity *other, trace_t *trace )`
- method `void idHarvestable::Gib( void )` Called when the parent object has been gibbed.
- method `void idHarvestable::Init( idEntity *parent )`
- method `void idHarvestable::Restore( idRestoreGame *savefile )`
- method `void idHarvestable::Save( idSaveGame *savefile ) const`
- method `void idHarvestable::SetParent( idEntity *parent )`
- method `void idHarvestable::Spawn( void )`

## neo/d3xp/AFEntity.h

- method `bool idAFEntity_Gibbable::IsGibbed( void )`
- member `bool idAFEntity_Gibbable::wasThrown`
- class `class idAFEntity_Harvest : idAFEntity_WithAttachedHead`
- variable `static idEventFunc<idAFEntity_Harvest>[] idAFEntity_Harvest::eventCallbacks`
- variable `static idTypeInfo idAFEntity_Harvest::Type`
- member `idEntityPtr<idHarvestable> idAFEntity_Harvest::harvestEnt`
- class `class idAFEntity_VehicleAutomated : idAFEntity_VehicleSixWheels`
- variable `static idEventFunc<idAFEntity_VehicleAutomated>[] idAFEntity_VehicleAutomated::eventCallbacks`
- variable `static idTypeInfo idAFEntity_VehicleAutomated::Type`
- member `float idAFEntity_VehicleAutomated::currentSteering`
- member `float idAFEntity_VehicleAutomated::idealSteering`
- member `float idAFEntity_VehicleAutomated::originHeight`
- member `float idAFEntity_VehicleAutomated::steeringSpeed`
- member `idEntity *idAFEntity_VehicleAutomated::waypoint`
- member `float idAFEntity_VehicleSixWheels::force`
- member `float idAFEntity_VehicleSixWheels::steerAngle`
- member `float idAFEntity_VehicleSixWheels::velocity`
- class `class idHarvestable : idEntity` contains all of the code required to turn an entity into a harvestable entity. The entity must create an instance of this class and call the appropriate interface methods at the correct time.
- variable `static idEventFunc<idHarvestable>[] idHarvestable::eventCallbacks`
- variable `static idTypeInfo idHarvestable::Type`
- member `bool idHarvestable::fxFollowPlayer`
- member `bool idHarvestable::given`
- member `float idHarvestable::giveDelay`
- member `float idHarvestable::removeDelay`
- member `float idHarvestable::triggersize`
- member `idClipModel *idHarvestable::trigger`
- member `idEntityPtr<idEntity> idHarvestable::parentEnt`
- member `idEntityPtr<idEntityFx> idHarvestable::fx`
- member `idEntityPtr<idPlayer> idHarvestable::player`
- member `idStr idHarvestable::fxOrient`
- member `int idHarvestable::startTime`

## neo/d3xp/Actor.cpp

- constant `const idEventDef EV_GetDamageGroupScale`
- constant `const idEventDef EV_GetWaitState`
- constant `const idEventDef EV_SetDamageCap`
- constant `const idEventDef EV_SetDamageGroupScale`
- constant `const idEventDef EV_SetDamageGroupScaleAll`
- constant `const idEventDef EV_SetWaitState`
- method `void idActor::Event_GetDamageGroupScale( const char *groupName )`
- method `void idActor::Event_GetWaitState( void )`
- method `void idActor::Event_SetDamageCap( float _damageCap )`
- method `void idActor::Event_SetDamageGroupScale( const char *groupName, float scale )`
- method `void idActor::Event_SetDamageGroupScaleAll( float scale )`
- method `void idActor::Event_SetWaitState( const char *waitState )`

## neo/d3xp/Actor.h

- constant `const idEventDef AI_SetState`
- method `idEntity *idActor::GetHeadEntity( void )`
- member `int idActor::damageCap`

## neo/d3xp/BrittleFracture.h

- member `bool idBrittleFracture::isXraySurface`

## neo/d3xp/Entity.cpp

- constant `const idEventDef EV_GetGuiParm`
- constant `const idEventDef EV_GetGuiParmFloat`
- constant `const idEventDef EV_GuiNamedEvent`
- constant `const idEventDef EV_MotionBlurOff`
- constant `const idEventDef EV_MotionBlurOn`
- constant `const idEventDef EV_PrecacheGui`
- constant `const idEventDef EV_SetGui`
- method `bool idEntity::IsGrabbed( void )`
- method `void idEntity::DetermineTimeGroup( bool slowmo )`
- method `void idEntity::Event_GetGuiParm( int guiNum, const char *key )`
- method `void idEntity::Event_GetGuiParmFloat( int guiNum, const char *key )`
- method `void idEntity::Event_GuiNamedEvent( int guiNum, const char *event )`
- method `void idEntity::Event_PrecacheGui( const char *guiName )` BSM Nerve: Forces the engine to initialize a gui even if it is not specified as used in a level. This is useful for preventing load hitches when switching guis during the game using "setGui"
- method `void idEntity::Event_SetGui( int guiNum, const char *guiName )` BSM Nerve: Allows guis to be changed at runtime. Guis that are loaded after the level loads should be precahced using PrecacheGui.
- method `void idEntity::SetGrabbedState( bool grabbed )`

## neo/d3xp/Entity.h

- class `class SetTimeState`
- method `SetTimeState::SetTimeState( int timeGroup )`
- method `SetTimeState::SetTimeState( void )`
- method `SetTimeState::~SetTimeState( void )`
- method `void SetTimeState::PushState( int timeGroup )`
- member `bool SetTimeState::activated`
- member `bool SetTimeState::fast`
- member `bool SetTimeState::previousFast`
- member `bool idEntity::noGrab`
- member `const idDeclSkin *idEntity::xraySkin`
- member `int idEntity::timeGroup`
- member `qhandle_t idEntity::xrayEntityHandle`
- member `renderEntity_t idEntity::xrayEntity`
- member `bool idEntity::entityFlags_s::grabbed` if true object is currently being grabbed

## neo/d3xp/GameBase.h

- macro `#define TIME_GROUP1`
- macro `#define TIME_GROUP2`

## neo/d3xp/Game_local.cpp

- variable `static const char *[31] fastEntityList` List of all defs used by the player that will stay on the fast timeline
- method `bool idGameLocal::IsPortalSkyAcive( void )`
- method `void idGameLocal::ComputeSlowMsec( void )`
- method `void idGameLocal::QuickSlowmoReset( void )`
- method `void idGameLocal::ResetSlowTimeVars( void )`
- method `void idGameLocal::RunTimeGroup2( int msec_fast )` dezo2/DG: added argument for 16 vs 17ms
- method `void idGameLocal::SetPortalSkyEnt( idEntity *ent )`

## neo/d3xp/Game_local.h

- enum `enum slowmoState_t`
- constant `SLOWMO_STATE_OFF = 0`
- constant `SLOWMO_STATE_ON = 2`
- constant `SLOWMO_STATE_RAMPDOWN = 3`
- constant `SLOWMO_STATE_RAMPUP = 1`
- constant `const float USERCMD_MSEC_PRECISE` DG: USERCMD_MSEC is 16, USERCMD_MSEC_PRECISE is a float and 16.6666..
- method `pvsHandle_t idGameLocal::GetPlayerPVS( void )`
- member `bool idGameLocal::portalSkyActive`
- member `bool idGameLocal::quickSlowmoReset`
- member `float idGameLocal::msecPrecise` DG: unlike msec (which is varies by +/-1 each frame, see CalcMSec()), msecPrecise remains constant (unless scaled for slowmo) and is not rounded down to an integer, so it can be used when the correct time for multiple frames must be calculated, or when setting an int-timer for next frame (where it rounds down which is safe for that case)
- member `float idGameLocal::slowmoMsec`
- member `idEntityPtr<idEntity> idGameLocal::portalSkyEnt`
- member `idStaticList<idEntity *, (1 << 12)>[2] idGameLocal::teamInitialSpots`
- member `idStaticList<spawnSpot_t, (1 << 12)>[2] idGameLocal::teamSpawnSpots`
- member `int[2] idGameLocal::teamCurrentInitialSpot`
- member `slowmoState_t idGameLocal::slowmoState`
- member `timeState_t idGameLocal::fast`
- member `timeState_t idGameLocal::slow`
- member `int spawnSpot_t::team`
- struct `struct timeState_t`
- method `void timeState_t::Get( int &t, int &pt, int &ms, int &f, int &rct, float &msp )`
- method `void timeState_t::Increment( int _msec )` dezo2/DG: update msec (sometimes it's 16, sometimes 17)
- method `void timeState_t::Restore( idRestoreGame *savefile )` DG: only functional change to Restore(): setting msecPrecise
- method `void timeState_t::Save( idSaveGame *savefile ) const`
- method `void timeState_t::Set( int t, int pt, int ms, int f, int rct, float msp )`
- member `float timeState_t::msecPrecise` DG: added for smoother timing
- member `int timeState_t::framenum`
- member `int timeState_t::msec`
- member `int timeState_t::previousTime`
- member `int timeState_t::realClientTime`
- member `int timeState_t::time`

## neo/d3xp/Grabber.cpp

- macro `#define DRAG_FAIL_LEN`
- macro `#define FIRING_DELAY`
- macro `#define HOLD_DISTANCE`
- macro `#define MAX_DRAG_TRACE_DISTANCE`
- macro `#define MAX_PICKUP_SIZE`
- macro `#define MAX_PICKUP_VELOCITY`
- macro `#define THROW_SCALE`
- macro `#define TRACE_BOUNDS_SIZE`
- method `bool idGrabber::grabbableAI( const char *aiName )`
- method `idGrabber::idGrabber( void )`
- method `idGrabber::~idGrabber( void )`
- method `int idGrabber::Update( idPlayer *player, bool hide )`
- method `static idClass *idGrabber::CreateInstance( void )` Allows entities to be dragged through the world with physics.
- method `virtual idTypeInfo *idGrabber::GetType( void ) const` Allows entities to be dragged through the world with physics.
- method `void idGrabber::ApplyShake( void )`
- method `void idGrabber::Initialize( void )`
- method `void idGrabber::Restore( idRestoreGame *savefile )`
- method `void idGrabber::Save( idSaveGame *savefile ) const`
- method `void idGrabber::SetDragDistance( float dist )`
- method `void idGrabber::StartDrag( idEntity *grabEnt, int id )`
- method `void idGrabber::StopDrag( bool dropOnly )`
- method `void idGrabber::UpdateBeams( void )`

## neo/d3xp/Grabber.h

- class `class idGrabber : idEntity`
- variable `static idEventFunc<idGrabber>[] idGrabber::eventCallbacks`
- variable `static idTypeInfo idGrabber::Type`
- member `bool idGrabber::holdingAF`
- member `bool idGrabber::shakeForceFlip`
- member `float idGrabber::dragTraceDist`
- member `idBeam *idGrabber::beam`
- member `idBeam *idGrabber::beamTarget`
- member `idEntityPtr<idEntity> idGrabber::dragEnt` entity being dragged
- member `idEntityPtr<idPlayer> idGrabber::owner`
- member `idForce_Grab idGrabber::drag`
- member `idVec3 idGrabber::localPlayerPoint` dragged point in player space
- member `idVec3 idGrabber::saveGravity`
- member `int idGrabber::dragFailTime`
- member `int idGrabber::endTime`
- member `int idGrabber::id` id of body being dragged
- member `int idGrabber::lastFiredTime`
- member `int idGrabber::oldUcmdFlags`
- member `int idGrabber::savedClipmask`
- member `int idGrabber::savedContents`
- member `int idGrabber::startDragTime`
- member `int idGrabber::warpId`

## neo/d3xp/Item.cpp

- constant `const idEventDef EV_DropFlag`
- constant `const idEventDef EV_FlagCapture`
- constant `const idEventDef EV_FlagReturn`
- constant `const idEventDef EV_TakeFlag`
- method `function_t *idItemTeam::LoadScript( const char *script )`
- method `idItemTeam::idItemTeam( void )`
- method `idItemTeam::~idItemTeam( void )`
- method `static idClass *idItemTeam::CreateInstance( void )`
- method `virtual bool idItemTeam::ClientReceiveEvent( int event, int time, const idBitMsg &msg )`
- method `virtual bool idItemTeam::Pickup( idPlayer *player )`
- method `virtual idTypeInfo *idItemTeam::GetType( void ) const`
- method `virtual void idItemTeam::FreeLightDef( void )`
- method `virtual void idItemTeam::Present( void )`
- method `virtual void idItemTeam::ReadFromSnapshot( const idBitMsgDelta &msg )`
- method `virtual void idItemTeam::Think( void )`
- method `virtual void idItemTeam::WriteToSnapshot( idBitMsgDelta &msg ) const` idItemTeam::Event_FlagCapture
- method `void idItemTeam::Capture( void )`
- method `void idItemTeam::Drop( bool death )` was the drop caused by death of carrier?
- method `void idItemTeam::Event_DropFlag( bool death )`
- method `void idItemTeam::Event_FlagCapture( void )`
- method `void idItemTeam::Event_FlagReturn( idPlayer *player )`
- method `void idItemTeam::Event_TakeFlag( idPlayer *player )`
- method `void idItemTeam::PrivateReturn( void )`
- method `void idItemTeam::Return( idPlayer *player )`
- method `void idItemTeam::Spawn( void )`
- method `void idItemTeam::SpawnNugget( idVec3 pos )`
- method `void idItemTeam::UpdateGuis( void )` Update all client's huds wrt the flag status.
- method `virtual bool idMoveableItem::Collide( const trace_t &collision, const idVec3 &velocity )`

## neo/d3xp/Item.h

- constant `idItem::EVENT_DROPFLAG = 6`
- constant `idItem::EVENT_FLAGCAPTURE = 8`
- constant `idItem::EVENT_FLAGRETURN = 7`
- constant `idItem::EVENT_TAKEFLAG = 5`
- class `class idItemTeam : idMoveableItem`
- variable `static idEventFunc<idItemTeam>[] idItemTeam::eventCallbacks`
- variable `static idTypeInfo idItemTeam::Type`
- member `bool idItemTeam::carried` TODO : turn this into a state : is it beeing carried by a player?
- member `bool idItemTeam::dropped` was it dropped?
- member `const char *idItemTeam::nuggetName`
- member `const function_t *idItemTeam::scriptCaptured`
- member `const function_t *idItemTeam::scriptDropped`
- member `const function_t *idItemTeam::scriptReturned`
- member `const function_t *idItemTeam::scriptTaken`
- member `const idDeclSkin *idItemTeam::skinCarried`
- member `const idDeclSkin *idItemTeam::skinDefault`
- member `idMat3 idItemTeam::returnAxis`
- member `idVec3 idItemTeam::returnOrigin`
- member `int idItemTeam::itemGlowHandle`
- member `int idItemTeam::lastDrop`
- member `int idItemTeam::lastNuggetDrop`
- member `int idItemTeam::team`
- member `renderLight_t idItemTeam::itemGlow` Used by flags when they are picked up
- member `bool idMoveableItem::repeatSmoke` never stop updating the particles
- member `int idMoveableItem::nextSoundTime`

## neo/d3xp/Misc.cpp

- constant `const idEventDef EV_GetAnimationLength`
- constant `const idEventDef EV_SetAnimation`
- method `void idAnimated::Event_GetAnimationLength( void )`
- method `void idAnimated::Event_SetAnimation( const char *animName )`
- method `virtual void idDamagable::Hide( void )`
- method `virtual void idDamagable::Show( void )`
- method `idFuncMountedObject::idFuncMountedObject( void )`
- method `idFuncMountedObject::~idFuncMountedObject( void )`
- method `static idClass *idFuncMountedObject::CreateInstance( void )` idFuncMountedObject
- method `virtual idTypeInfo *idFuncMountedObject::GetType( void ) const` idFuncMountedObject
- method `virtual void idFuncMountedObject::Think( void )`
- method `void idFuncMountedObject::Event_Activate( idEntity *activator )`
- method `void idFuncMountedObject::Event_Touch( idEntity *other, trace_t *trace )`
- method `void idFuncMountedObject::GetAngleRestrictions( int &yaw_min, int &yaw_max, int &pitch )` idFuncMountedObject::GetViewInfo
- method `void idFuncMountedObject::Spawn( void )`
- method `idFuncMountedWeapon::idFuncMountedWeapon( void )`
- method `idFuncMountedWeapon::~idFuncMountedWeapon( void )`
- method `static idClass *idFuncMountedWeapon::CreateInstance( void )` idFuncMountedWeapon
- method `virtual idTypeInfo *idFuncMountedWeapon::GetType( void ) const` idFuncMountedWeapon
- method `virtual void idFuncMountedWeapon::Think( void )`
- method `void idFuncMountedWeapon::Event_PostSpawn( void )`
- method `void idFuncMountedWeapon::Spawn( void )`
- method `idPortalSky::idPortalSky( void )`
- method `idPortalSky::~idPortalSky( void )`
- method `static idClass *idPortalSky::CreateInstance( void )` idPortalSky
- method `virtual idTypeInfo *idPortalSky::GetType( void ) const` idPortalSky
- method `void idPortalSky::Event_Activate( idEntity *activator )`
- method `void idPortalSky::Event_PostSpawn( void )`
- method `void idPortalSky::Spawn( void )`
- method `idShockwave::idShockwave( void )`
- method `idShockwave::~idShockwave( void )`
- method `static idClass *idShockwave::CreateInstance( void )` idShockwave
- method `virtual idTypeInfo *idShockwave::GetType( void ) const` idShockwave
- method `virtual void idShockwave::Think( void )`
- method `void idShockwave::Event_Activate( idEntity *activator )`
- method `void idShockwave::Restore( idRestoreGame *savefile )`
- method `void idShockwave::Save( idSaveGame *savefile ) const`
- method `void idShockwave::Spawn( void )`

## neo/d3xp/Misc.h

- class `class idFuncMountedObject : idEntity`
- variable `static idEventFunc<idFuncMountedObject>[] idFuncMountedObject::eventCallbacks`
- variable `static idTypeInfo idFuncMountedObject::Type`
- member `bool idFuncMountedObject::isMounted`
- member `function_t *idFuncMountedObject::scriptFunction`
- member `idPlayer *idFuncMountedObject::mountedPlayer`
- member `int idFuncMountedObject::harc`
- member `int idFuncMountedObject::varc`
- class `class idFuncMountedWeapon : idFuncMountedObject`
- variable `static idEventFunc<idFuncMountedWeapon>[] idFuncMountedWeapon::eventCallbacks`
- variable `static idTypeInfo idFuncMountedWeapon::Type`
- member `const idDict *idFuncMountedWeapon::projectile`
- member `const idSoundShader *idFuncMountedWeapon::soundFireWeapon`
- member `float idFuncMountedWeapon::weaponFireDelay`
- member `float idFuncMountedWeapon::weaponLastFireTime`
- member `idEntity *idFuncMountedWeapon::turret` The actual turret that moves with the player's view
- member `idMat3 idFuncMountedWeapon::muzzleAxis`
- member `idVec3 idFuncMountedWeapon::muzzleOrigin` the muzzle bone's position, used for launching projectiles and trailing smoke
- class `class idPortalSky : idEntity`
- variable `static idEventFunc<idPortalSky>[] idPortalSky::eventCallbacks`
- variable `static idTypeInfo idPortalSky::Type`
- class `class idShockwave : idEntity`
- variable `static idEventFunc<idShockwave>[] idShockwave::eventCallbacks`
- variable `static idTypeInfo idShockwave::Type`
- member `bool idShockwave::isActive`
- member `bool idShockwave::playerDamaged`
- member `float idShockwave::currentSize`
- member `float idShockwave::endSize`
- member `float idShockwave::height`
- member `float idShockwave::magnitude`
- member `float idShockwave::playerDamageSize`
- member `float idShockwave::startSize`
- member `int idShockwave::duration`
- member `int idShockwave::startTime`

## neo/d3xp/Moveable.cpp

- method `bool idExplodingBarrel::IsStable( void )`
- method `void idExplodingBarrel::SetStability( bool stability )`
- method `void idExplodingBarrel::StartBurning( void )`
- method `void idExplodingBarrel::StopBurning( void )` idExplodingBarrel::StartBurning
- method `void idMoveable::SetAttacker( idEntity *ent )`

## neo/d3xp/Moveable.h

- member `bool idExplodingBarrel::isStable`
- member `idEntity *idMoveable::attacker`
- member `idStr idMoveable::monsterDamage`

## neo/d3xp/Mover.cpp

- constant `const idEventDef EV_SetGuiStates`
- method `bool idDoor::AllowPlayerOnly( idEntity *ent )`
- method `void idElevator::Event_SetGuiStates( void )`

## neo/d3xp/Mover.h

- member `bool idMover_Binary::playerOnly`

## neo/d3xp/MultiplayerGame.cpp

- method `bool idMultiplayerGame::IsFlagMsgOn( void )` should flag event messages go through?
- method `bool idMultiplayerGame::IsGametypeFlagBased( void )` #ifdef CTF ... merge the below IsGametypeFlagBased
- method `bool idMultiplayerGame::IsGametypeTeamBased( void )`
- method `bool idMultiplayerGame::PointLimitHit( void )`
- method `flagStatus_t idMultiplayerGame::GetFlagStatus( int team )`
- method `idItemTeam *idMultiplayerGame::GetTeamFlag( int team )`
- method `idStr idMultiplayerGame::GetBestGametype( const char *map, const char *gametype )`
- method `int idMultiplayerGame::GetFlagCarrier( int team )` returns entityNum to team flag carrier, -1 if no flag carrier
- method `int idMultiplayerGame::GetFlagPoints( int team )` Gets number of captures in CTF game. 0 = red team 1 = blue team
- method `int idMultiplayerGame::WinningTeam( void )` return winning team -1 if tied or no players
- method `void idMultiplayerGame::ClearHUDStatus( void )`
- method `void idMultiplayerGame::FindTeamFlags( void )` idMultiplayerGame::GetTeamFlag
- method `void idMultiplayerGame::PlayTeamSound( int toTeam, snd_evt_t evt, const char *shader )` sound that's sent only to member of toTeam team
- method `void idMultiplayerGame::PlayerScoreCTF( int playerIdx, int delta )`
- method `void idMultiplayerGame::ReloadScoreboard( void )`
- method `void idMultiplayerGame::SetFlagMsg( bool b )` allow flag event messages to be sent
- method `void idMultiplayerGame::TeamScoreCTF( int team, int delta )`
- method `void idMultiplayerGame::UpdateCTFScoreboard( idUserInterface *scoreBoard, idPlayer *player )`

## neo/d3xp/MultiplayerGame.h

- enum `enum flagStatus_t` Used by the UI
- typedef `typedef enum flagStatus_t flagStatus_t` Used by the UI
- constant `FLAGSTATUS_INBASE = 0`
- constant `FLAGSTATUS_NONE = 3`
- constant `FLAGSTATUS_STRAY = 2`
- constant `FLAGSTATUS_TAKEN = 1`
- constant `GAME_COUNT = 6`
- constant `GAME_CTF = 5`
- constant `SND_FLAG_CAPTURED_THEIRS = 11`
- constant `SND_FLAG_CAPTURED_YOURS = 10`
- constant `SND_FLAG_DROPPED_THEIRS = 16`
- constant `SND_FLAG_DROPPED_YOURS = 15`
- constant `SND_FLAG_RETURN = 12`
- constant `SND_FLAG_TAKEN_THEIRS = 14`
- constant `SND_FLAG_TAKEN_YOURS = 13`
- constant `const int MP_CTF_MAXPOINTS`
- method `void idMultiplayerGame::UpdateScoreboardFlagStatus( void )`
- member `bool idMultiplayerGame::flagMsgOn`
- member `const char *[6] idMultiplayerGame::gameTypeVoteMap`
- member `idItemTeam *[2] idMultiplayerGame::teamFlags`
- member `int idMultiplayerGame::player_blue_flag` Ent num of blue flag carrier for HUD
- member `int idMultiplayerGame::player_red_flag` Ent num of red flag carrier for HUD
- member `int[2] idMultiplayerGame::teamPoints`
- constant `idMultiplayerGame::MSG_FLAGCAPTURE = 19`
- constant `idMultiplayerGame::MSG_FLAGDROP = 17`
- constant `idMultiplayerGame::MSG_FLAGRETURN = 18`
- constant `idMultiplayerGame::MSG_FLAGTAKEN = 16`
- constant `idMultiplayerGame::MSG_POINTLIMIT = 15`
- constant `idMultiplayerGame::MSG_SCOREUPDATE = 20`

## neo/d3xp/Player.cpp

- constant `const idEventDef EV_Player_GiveInventoryItem`
- constant `const idEventDef EV_Player_IsPowerupActive`
- constant `const idEventDef EV_Player_RemoveInventoryItem`
- constant `const idEventDef EV_Player_SetBloomParms`
- constant `const idEventDef EV_Player_SetPowerupTime`
- constant `const idEventDef EV_Player_StartWarp`
- constant `const idEventDef EV_Player_StopHelltime`
- constant `const idEventDef EV_Player_ToggleBloom`
- constant `const idEventDef EV_Player_WeaponAvailable`
- method `bool idInventory::CanGive( idPlayer *owner, const idDict &spawnArgs, const char *statname, const char *value, int *idealWeapon )`
- method `bool idInventory::HasEmptyClipCannotRefill( const char *weapon_classname, idPlayer *owner )`
- method `int idInventory::HasAmmo( const char *weapon_classname, bool includeClip, idPlayer *owner )` _D3XP
- method `void idInventory::AddPickupName( const char *name, const char *icon, idPlayer *owner )` _D3XP
- method `void idInventory::InitRechargeAmmo( idPlayer *owner )` Loads any recharge ammo definitions from the ammo_types entity definitions.
- method `void idInventory::RechargeAmmo( idPlayer *owner )` Called once per frame to update any ammo amount for ammo types that recharge.
- method `bool idPlayer::CanGive( const char *statname, const char *value )`
- method `bool idPlayer::GiveInventoryItem( const char *name )`
- method `bool idPlayer::WeaponAvailable( const char *name )`
- method `idStr idPlayer::GetCurrentWeapon( void )`
- method `virtual void idPlayer::FreeModelDef( void )`
- method `void idPlayer::DropFlag( void )` drop CTF item
- method `void idPlayer::Event_GiveInventoryItem( const char *name )`
- method `void idPlayer::Event_IsPowerupActive( int powerup )`
- method `void idPlayer::Event_RemoveInventoryItem( const char *name )`
- method `void idPlayer::Event_SetBloomParms( float speed, float intensity )`
- method `void idPlayer::Event_SetPowerupTime( int powerup, int time )`
- method `void idPlayer::Event_StartWarp( void )`
- method `void idPlayer::Event_StopHelltime( int mode )`
- method `void idPlayer::Event_ToggleBloom( int on )`
- method `void idPlayer::Event_WeaponAvailable( const char *name )`
- method `void idPlayer::PlayHelltimeStopSound( void )`
- method `void idPlayer::ReturnFlag( void )`
- method `void idPlayer::StopHealthRecharge( void )`
- method `void idPlayer::StopHelltime( bool quick )` provides a quick non-ramping way of stopping helltime
- method `void idPlayer::UpdatePowerupHud( void )`

## neo/d3xp/Player.h

- typedef `typedef struct RechargeAmmo_t RechargeAmmo_t`
- typedef `typedef struct WeaponToggle_t WeaponToggle_t`
- constant `ENVIROSUIT = 6`
- constant `ENVIROTIME = 7` HASTE,
- constant `HELLTIME = 5`
- constant `INVULNERABILITY = 4`
- struct `struct RechargeAmmo_t`
- member `char[128] RechargeAmmo_t::ammoName`
- member `int RechargeAmmo_t::ammo`
- member `int RechargeAmmo_t::rechargeTime`
- struct `struct WeaponToggle_t`
- member `char[64] WeaponToggle_t::name`
- member `idList<int> WeaponToggle_t::toggleList`
- member `RechargeAmmo_t[16] idInventory::rechargeAmmo`
- member `bool idPlayer::bloomEnabled`
- member `bool idPlayer::carryingFlag` is the player carrying the flag?
- member `bool idPlayer::harvest_lock`
- member `bool idPlayer::healthRecharge`
- member `float idPlayer::bloomIntensity`
- member `float idPlayer::bloomSpeed`
- member `float idPlayer::new_g_damageScale`
- member `idEntityPtr<idLight> idPlayer::enviroSuitLight`
- member `idFuncMountedObject *idPlayer::mountedObject`
- member `idHashTable<WeaponToggle_t> idPlayer::weaponToggles`
- member `int idPlayer::hudPowerup`
- member `int idPlayer::hudPowerupDuration`
- member `int idPlayer::lastHealthRechargeTime`
- member `int idPlayer::lastHudPowerup`
- member `int idPlayer::rechargeSpeed`
- member `int idPlayer::weapon_bloodstone`
- member `int idPlayer::weapon_bloodstone_active1`
- member `int idPlayer::weapon_bloodstone_active2`
- member `int idPlayer::weapon_bloodstone_active3`
- constant `idPlayer::EVENT_PICKUPNAME = 7`

## neo/d3xp/PlayerIcon.h

- constant `ICON_TEAM_BLUE = 3`
- constant `ICON_TEAM_RED = 2`

## neo/d3xp/PlayerView.cpp

- function `static int MakePowerOfTwo( int num )`
- method `virtual void FullscreenFX::Restore( idRestoreGame *savefile )`
- method `virtual void FullscreenFX::Save( idSaveGame *savefile )`
- method `FullscreenFX *FullscreenFXManager::FindFX( idStr name )`
- method `FullscreenFXManager::FullscreenFXManager( void )`
- method `FullscreenFXManager::~FullscreenFXManager( void )`
- method `void FullscreenFXManager::Blendback( float alpha )`
- method `void FullscreenFXManager::CaptureCurrentRender( void )`
- method `void FullscreenFXManager::CreateFX( idStr name, idStr fxtype, int fade )`
- method `void FullscreenFXManager::Initialize( idPlayerView *pv )`
- method `void FullscreenFXManager::Process( const renderView_t *view )`
- method `void FullscreenFXManager::Restore( idRestoreGame *savefile )`
- method `void FullscreenFXManager::Save( idSaveGame *savefile )`
- method `virtual bool FullscreenFX_Bloom::Active( void )`
- method `virtual void FullscreenFX_Bloom::HighQuality( void )`
- method `virtual void FullscreenFX_Bloom::Initialize( void )`
- method `virtual void FullscreenFX_Bloom::Restore( idRestoreGame *savefile )`
- method `virtual void FullscreenFX_Bloom::Save( idSaveGame *savefile )`
- method `virtual bool FullscreenFX_DoubleVision::Active( void )`
- method `virtual void FullscreenFX_DoubleVision::HighQuality( void )`
- method `virtual void FullscreenFX_DoubleVision::Initialize( void )`
- method `virtual bool FullscreenFX_EnviroSuit::Active( void )`
- method `virtual void FullscreenFX_EnviroSuit::HighQuality( void )`
- method `virtual void FullscreenFX_EnviroSuit::Initialize( void )`
- method `int FullscreenFX_Helltime::DetermineLevel( void )`
- method `virtual bool FullscreenFX_Helltime::Active( void )`
- method `virtual void FullscreenFX_Helltime::AccumPass( const renderView_t *view )`
- method `virtual void FullscreenFX_Helltime::HighQuality( void )`
- method `virtual void FullscreenFX_Helltime::Initialize( void )`
- method `virtual void FullscreenFX_Helltime::Restore( idRestoreGame *savefile )`
- method `virtual bool FullscreenFX_InfluenceVision::Active( void )`
- method `virtual void FullscreenFX_InfluenceVision::HighQuality( void )`
- method `virtual void FullscreenFX_InfluenceVision::Initialize( void )`
- method `int FullscreenFX_Multiplayer::DetermineLevel( void )`
- method `virtual bool FullscreenFX_Multiplayer::Active( void )`
- method `virtual void FullscreenFX_Multiplayer::AccumPass( const renderView_t *view )`
- method `virtual void FullscreenFX_Multiplayer::HighQuality( void )`
- method `virtual void FullscreenFX_Multiplayer::Initialize( void )`
- method `virtual void FullscreenFX_Multiplayer::Restore( idRestoreGame *savefile )`
- method `virtual bool FullscreenFX_Warp::Active( void )`
- method `virtual void FullscreenFX_Warp::HighQuality( void )`
- method `virtual void FullscreenFX_Warp::Initialize( void )`
- method `virtual void FullscreenFX_Warp::Restore( idRestoreGame *savefile )`
- method `virtual void FullscreenFX_Warp::Save( idSaveGame *savefile )`
- method `void FullscreenFX_Warp::DrawWarp( WarpPolygon_t wp, float interp )`
- method `FxFader::FxFader( void )`
- method `bool FxFader::SetTriggerState( bool active )` primary functions
- method `virtual void FxFader::Restore( idRestoreGame *savefile )`
- method `virtual void FxFader::Save( idSaveGame *savefile )`
- method `int idPlayerView::AddWarp( idVec3 worldOrigin, float centerx, float centery, float initialRadius, float durationMsec )` idPlayerView::WarpVision
- method `void idPlayerView::FreeWarp( int id )`

## neo/d3xp/PlayerView.h

- class `class FullscreenFX`
- method `FullscreenFX::FullscreenFX( void )`
- method `FullscreenFX::~FullscreenFX( void )`
- method `bool FullscreenFX::SetTriggerState( bool state )`
- method `float FullscreenFX::GetFadeAlpha( void )`
- method `idStr FullscreenFX::GetName( void )`
- method `virtual bool FullscreenFX::Active( void )`
- method `virtual bool FullscreenFX::HasAccum( void )`
- method `virtual void FullscreenFX::AccumPass( const renderView_t *view )`
- method `virtual void FullscreenFX::HighQuality( void )`
- method `virtual void FullscreenFX::Initialize( void )`
- method `virtual void FullscreenFX::LowQuality( void )`
- method `void FullscreenFX::SetFXManager( FullscreenFXManager *fx )`
- method `void FullscreenFX::SetFadeSpeed( int msec )`
- method `void FullscreenFX::SetName( idStr n )`
- member `FullscreenFXManager *FullscreenFX::fxman`
- member `FxFader FullscreenFX::fader`
- member `idStr FullscreenFX::name`
- class `class FullscreenFXManager`
- method `FullscreenFX *FullscreenFXManager::GetFX( int index )`
- method `idPlayer *FullscreenFXManager::GetPlayer( void )`
- method `idPlayerView *FullscreenFXManager::GetPlayerView( void )`
- method `idVec2 FullscreenFXManager::GetShiftScale( void )`
- method `int FullscreenFXManager::GetNum( void )`
- member `bool FullscreenFXManager::highQualityMode`
- member `const idMaterial *FullscreenFXManager::blendBackMaterial`
- member `idList<FullscreenFX *> FullscreenFXManager::fx`
- member `idPlayerView *FullscreenFXManager::playerView`
- member `idVec2 FullscreenFXManager::shiftScale`
- class `class FullscreenFX_Bloom : FullscreenFX`
- member `const idMaterial *FullscreenFX_Bloom::currentMaterial`
- member `const idMaterial *FullscreenFX_Bloom::drawMaterial`
- member `const idMaterial *FullscreenFX_Bloom::initMaterial`
- member `float FullscreenFX_Bloom::currentIntensity`
- member `float FullscreenFX_Bloom::targetIntensity`
- class `class FullscreenFX_DoubleVision : FullscreenFX`
- member `const idMaterial *FullscreenFX_DoubleVision::material`
- class `class FullscreenFX_EnviroSuit : FullscreenFX`
- member `const idMaterial *FullscreenFX_EnviroSuit::material`
- class `class FullscreenFX_Helltime : FullscreenFX`
- method `virtual bool FullscreenFX_Helltime::HasAccum( void )`
- member `bool FullscreenFX_Helltime::clearAccumBuffer`
- member `const idMaterial *[3] FullscreenFX_Helltime::acCaptureMaterials`
- member `const idMaterial *[3] FullscreenFX_Helltime::acDrawMaterials`
- member `const idMaterial *[3] FullscreenFX_Helltime::acInitMaterials`
- member `const idMaterial *[3] FullscreenFX_Helltime::crCaptureMaterials`
- member `const idMaterial *[3] FullscreenFX_Helltime::crDrawMaterials`
- class `class FullscreenFX_InfluenceVision : FullscreenFX`
- class `class FullscreenFX_Multiplayer : FullscreenFX`
- method `virtual bool FullscreenFX_Multiplayer::HasAccum( void )`
- member `bool FullscreenFX_Multiplayer::clearAccumBuffer`
- member `const idMaterial *FullscreenFX_Multiplayer::acCaptureMaterials`
- member `const idMaterial *FullscreenFX_Multiplayer::acDrawMaterials`
- member `const idMaterial *FullscreenFX_Multiplayer::acInitMaterials`
- member `const idMaterial *FullscreenFX_Multiplayer::crCaptureMaterials`
- member `const idMaterial *FullscreenFX_Multiplayer::crDrawMaterials`
- class `class FullscreenFX_Warp : FullscreenFX`
- method `void FullscreenFX_Warp::EnableGrabber( bool active )`
- member `bool FullscreenFX_Warp::grabberEnabled`
- member `const idMaterial *FullscreenFX_Warp::material`
- member `int FullscreenFX_Warp::startWarpTime`
- class `class FxFader`
- method `float FxFader::GetAlpha( void )` misc functions
- method `int FxFader::GetFadeTime( void )`
- method `void FxFader::SetFadeTime( int t )` fader functions
- member `float FxFader::alpha`
- member `int FxFader::msec`
- member `int FxFader::state`
- member `int FxFader::time`
- constant `FxFader::FX_STATE_OFF = 0`
- constant `FxFader::FX_STATE_ON = 3`
- constant `FxFader::FX_STATE_RAMPDOWN = 2`
- constant `FxFader::FX_STATE_RAMPUP = 1`
- class `class WarpPolygon_t`
- member `idVec4 WarpPolygon_t::center`
- member `idVec4 WarpPolygon_t::outer1`
- member `idVec4 WarpPolygon_t::outer2`
- class `class Warp_t`
- member `bool Warp_t::active`
- member `float Warp_t::initialRadius`
- member `idList<WarpPolygon_t> Warp_t::polys`
- member `idVec2 Warp_t::screenOrigin`
- member `idVec3 Warp_t::worldOrigin`
- member `int Warp_t::durationMsec`
- member `int Warp_t::id`
- member `int Warp_t::startTime`
- member `FullscreenFXManager *idPlayerView::fxManager`

## neo/d3xp/Projectile.cpp

- constant `const idEventDef EV_CreateProjectile`
- constant `const idEventDef EV_LaunchProjectile`
- constant `const idEventDef EV_SetEnemy` idGuidedProjectile
- constant `const idEventDef EV_SetGravity`
- method `void idGuidedProjectile::Event_SetEnemy( idEntity *ent )`
- method `void idGuidedProjectile::SetEnemy( idEntity *ent )`
- method `int idProjectile::GetProjectileState( void )`
- method `void idProjectile::CatchProjectile( idEntity *o, const char *reflectName )`
- method `void idProjectile::Event_CreateProjectile( idEntity *owner, const idVec3 &start, const idVec3 &dir )`
- method `void idProjectile::Event_LaunchProjectile( const idVec3 &start, const idVec3 &dir, const idVec3 &pushVelocity )`
- method `void idProjectile::Event_SetGravity( float gravity )`

## neo/d3xp/Projectile.h

- member `int idProjectile::originalTimeGroup`

## neo/d3xp/Pvs.cpp

- method `bool idPVS::CheckAreasForPortalSky( const pvsHandle_t handle, const idVec3 &origin )`

## neo/d3xp/SmokeParticles.cpp

- method `bool idSmokeParticles::EmitSmoke( const idDeclParticle *smoke, const int startTime, const float diversity, const idVec3 &origin, const idMat3 &axis, int timeGroup )` spits out a particle, returning false if the system will not emit any more particles in the future

## neo/d3xp/SmokeParticles.h

- member `int singleSmoke_s::timeGroup`

## neo/d3xp/Target.h

- typedef `typedef struct SavedGui_s SavedGui_t` idTarget_SetInfluence
- struct `struct SavedGui_s` idTarget_SetInfluence
- method `SavedGui_s::SavedGui_s( void )`
- member `idUserInterface *[3] SavedGui_s::gui`
- member `idList<SavedGui_t> idTarget_SetInfluence::savedGuiList`

## neo/d3xp/Trigger.cpp

- method `idTrigger_Flag::idTrigger_Flag( void )`
- method `static idClass *idTrigger_Flag::CreateInstance( void )` idTrigger_Flag
- method `virtual idTypeInfo *idTrigger_Flag::GetType( void ) const` idTrigger_Flag
- method `void idTrigger_Flag::Event_Touch( idEntity *other, trace_t *trace )`
- method `void idTrigger_Flag::Spawn( void )`

## neo/d3xp/Trigger.h

- class `class idTrigger_Flag : idTrigger_Multi` Trigger that responces to CTF flags
- variable `static idEventFunc<idTrigger_Flag>[] idTrigger_Flag::eventCallbacks`
- variable `static idTypeInfo idTrigger_Flag::Type`
- member `bool idTrigger_Flag::player` flag must be attached/carried by player
- member `const idEventDef *idTrigger_Flag::eventFlag`
- member `int idTrigger_Flag::team`

## neo/d3xp/Weapon.cpp

- constant `const idEventDef EV_Weapon_Grabber`
- constant `const idEventDef EV_Weapon_GrabberHasTarget`
- constant `const idEventDef EV_Weapon_Grabber_SetGrabDistance`
- constant `const idEventDef EV_Weapon_LaunchPowerup`
- constant `const idEventDef EV_Weapon_LaunchProjectilesEllipse`
- constant `const idEventDef EV_Weapon_StartWeaponLight`
- constant `const idEventDef EV_Weapon_StartWeaponParticle`
- constant `const idEventDef EV_Weapon_StartWeaponSmoke`
- constant `const idEventDef EV_Weapon_StopWeaponLight`
- constant `const idEventDef EV_Weapon_StopWeaponParticle`
- constant `const idEventDef EV_Weapon_StopWeaponSmoke`
- method `int idWeapon::AmmoCount( void ) const` Returns the total number of rounds regardless of the required ammo
- method `int idWeapon::GetGrabberState( void ) const` Returns the current grabberState
- method `void idWeapon::Event_Grabber( int enable )`
- method `void idWeapon::Event_GrabberHasTarget( void )`
- method `void idWeapon::Event_GrabberSetGrabDistance( float dist )`
- method `void idWeapon::Event_LaunchPowerup( const char *powerup, float duration, int useAmmo )` Gives the player a powerup as if it were a weapon shot. It will use the ammo amount specified as ammoRequired.
- method `void idWeapon::Event_LaunchProjectilesEllipse( int num_projectiles, float spreada, float spreadb, float fuseOffset, float power )`
- method `void idWeapon::Event_StartWeaponLight( const char *name )`
- method `void idWeapon::Event_StartWeaponParticle( const char *name )`
- method `void idWeapon::Event_StartWeaponSmoke( void )`
- method `void idWeapon::Event_StopWeaponLight( const char *name )`
- method `void idWeapon::Event_StopWeaponParticle( const char *name )`
- method `void idWeapon::Event_StopWeaponSmoke( void )`

## neo/d3xp/Weapon.h

- typedef `typedef struct WeaponLight_t WeaponLight_t`
- typedef `typedef struct WeaponParticle_t WeaponParticle_t`
- constant `const idEventDef EV_Weapon_State` Player Weapon
- struct `struct WeaponLight_t`
- member `bool WeaponLight_t::active`
- member `char[64] WeaponLight_t::name`
- member `int WeaponLight_t::lightHandle`
- member `int WeaponLight_t::startTime`
- member `jointHandle_t WeaponLight_t::joint`
- member `renderLight_t WeaponLight_t::light`
- struct `struct WeaponParticle_t`
- member `bool WeaponParticle_t::active`
- member `bool WeaponParticle_t::smoke` Is this a smoke particle
- member `char[128] WeaponParticle_t::particlename`
- member `char[64] WeaponParticle_t::name`
- member `const idDeclParticle *WeaponParticle_t::particle` Used for smoke particles
- member `idFuncEmitter *WeaponParticle_t::emitter` Used for non-smoke particles
- member `int WeaponParticle_t::startTime`
- member `jointHandle_t WeaponParticle_t::joint` The joint on which to attach the particle
- method `weaponStatus_t idWeapon::GetStatus( void )`
- member `idGrabber idWeapon::grabber`
- member `idHashTable<WeaponLight_t> idWeapon::weaponLights`
- member `idHashTable<WeaponParticle_t> idWeapon::weaponParticles`
- member `int idWeapon::grabberState`
- member `jointHandle_t idWeapon::smokeJointView`
