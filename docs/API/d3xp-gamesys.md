# d3xp-gamesys

Made by tools/api/api.py, see [README](README.md).

## neo/d3xp/gamesys/Event.cpp

- variable `static idLinkList<idEvent> FastEventQueue`
- method `static void idEvent::ServiceFastEvents( void )`

## neo/d3xp/gamesys/SysCmds.cpp

- function `void Cmd_SetActorState_f( const idCmdArgs &args )`
- command `setActorState = Cmd_SetActorState_f` Manually sets an actors script state

## neo/d3xp/gamesys/SysCvar.h

- variable `idCVar ai_showHealth` Draws the AI's health above its head
- variable `idCVar g_CTFArrows` draw arrows over teammates in CTF
- variable `idCVar g_debugShockwave` Debug the shockwave
- variable `idCVar g_enablePortalSky` enables the portal sky
- variable `idCVar g_enableSlowmo` for testing purposes only
- variable `idCVar g_flagAttachAngleX` X angle of CTF flag when carried
- variable `idCVar g_flagAttachAngleY` Y angle of CTF flag when carried
- variable `idCVar g_flagAttachAngleZ` Z angle of CTF flag when carried
- variable `idCVar g_flagAttachJoint` player joint to attach CTF flag to
- variable `idCVar g_flagAttachOffsetX` X offset of CTF flag when carried
- variable `idCVar g_flagAttachOffsetY` Y offset of CTF flag when carried
- variable `idCVar g_flagAttachOffsetZ` Z offset of CTF flag when carried
- variable `idCVar g_grabberDamping` damping of grabber
- variable `idCVar g_grabberEnableShake` enable the grabber shake
- variable `idCVar g_grabberHardStop` hard stops object if too fast
- variable `idCVar g_grabberHoldSeconds` number of seconds to hold object
- variable `idCVar g_grabberRandomMotion` enable random motion on the grabbed object
- variable `idCVar g_lowresFullscreenFX` enable lores mode for fx
- variable `idCVar g_moveableDamageScale` scales damage wrt mass of object in multiplayer
- variable `idCVar g_slowmoStepRate`
- variable `idCVar g_testBloomIntensity`
- variable `idCVar g_testBloomNumPasses`
- variable `idCVar g_testFullscreenFX` index will activate specific fx, -2 is for all on, -1 is off
- variable `idCVar g_testHelltimeFX` set to 0, 1, 2 to test helltime, -1 is off
- variable `idCVar g_testMultiplayerFX` set to 0, 1, 2 to test multiplayer, -1 is off
- variable `idCVar g_vehicleDebug`
- variable `idCVar g_xp_bind_run_once` Rebind all controls once for D3XP.
- variable `idCVar si_flagDropTimeLimit` seconds before a dropped CTF flag is returned
- variable `idCVar si_midnight` Start the game up in midnight CTF (completely dark)
