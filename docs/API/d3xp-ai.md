# d3xp-ai

Made by tools/api/api.py, see [README](README.md).

## neo/d3xp/ai/AI.cpp

- method `idEntity *idAI::GetEmitter( const char *name )`
- method `idEntity *idAI::StartEmitter( const char *name, const char *joint, const char *particle )`
- method `virtual void idAI::Gib( const idVec3 &dir, const char *damageDefName )`
- method `void idAI::StopEmitter( const char *name )`
- method `void idAI::TriggerFX( const char *joint, const char *fx )`

## neo/d3xp/ai/AI.h

- typedef `typedef struct funcEmitter_s funcEmitter_t`
- constant `const idEventDef AI_LaunchProjectile`
- constant `const idEventDef AI_StartEmitter`
- constant `const idEventDef AI_StopEmitter`
- constant `const idEventDef AI_TriggerFX`
- struct `struct funcEmitter_s`
- member `char[64] funcEmitter_s::name`
- member `idFuncEmitter *funcEmitter_s::particle`
- member `jointHandle_t funcEmitter_s::joint`
- member `bool idAI::spawnClearMoveables`
- member `idEntityPtr<idHarvestable> idAI::harvestEnt`
- member `idHashTable<funcEmitter_t> idAI::funcEmitters`

## neo/d3xp/ai/AI_events.cpp

- constant `const idEventDef AI_AvoidObstacles`
- constant `const idEventDef AI_GetEmitter`
- constant `const idEventDef AI_MoveToPositionDirect`
- method `void idAI::Event_AvoidObstacles( int ignore )`
- method `void idAI::Event_GetEmitter( const char *name )`
- method `void idAI::Event_LaunchProjectile( const char *entityDefName )`
- method `void idAI::Event_MoveToPositionDirect( const idVec3 &pos )`
- method `void idAI::Event_StartEmitter( const char *name, const char *joint, const char *particle )`
- method `void idAI::Event_StopEmitter( const char *name )`
- method `void idAI::Event_TriggerFX( const char *joint, const char *fx )`
