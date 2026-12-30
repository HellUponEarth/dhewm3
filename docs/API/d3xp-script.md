# d3xp-script

Made by tools/api/api.py, see [README](README.md).

## neo/d3xp/script/Script_Thread.cpp

- constant `const idEventDef EV_Thread_ArcCosine`
- constant `const idEventDef EV_Thread_ArcSine`
- constant `const idEventDef EV_Thread_RandomInt`
- constant `const idEventDef EV_Thread_RotateVector`
- constant `const idEventDef EV_Thread_VecToOrthoBasisAngles`
- method `void idThread::Event_GetArcCosine( float a )`
- method `void idThread::Event_GetArcSine( float a )`
- method `void idThread::Event_RandomInt( int range ) const`
- method `void idThread::Event_RotateVector( idVec3 &vec, idVec3 &ang )`
- method `void idThread::Event_VecToOrthoBasisAngles( idVec3 &vec )`
