// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// A stub game library for the shine test room: places three lights, renders one view, writes shot.tga and quits.
// Environment: LIGHTS (bit mask), LIGHT (brightness), CX CY CZ PITCH YAW, FRAMES, SHINELIST (prints listShine).
#include "sys/platform.h"
#include "idlib/LangDict.h"
#include "idlib/Timer.h"
#include "idlib/geometry/JointTransform.h"
#include "framework/async/NetworkSystem.h"
#include "framework/FileSystem.h"
#include "renderer/ModelManager.h"
#include "gamesys/SysCvar.h"
#include "Game_local.h"
idSys *sys; idCommon *common; idCmdSystem *cmdSystem; idCVarSystem *cvarSystem; idFileSystem *fileSystem;
idRenderSystem *renderSystem; idSoundSystem *soundSystem; idRenderModelManager *renderModelManager; idUserInterfaceManager *uiManager;
idDeclManager *declManager; idCollisionModelManager *collisionModelManager; idCVar *idCVar::staticVars = NULL;
static void X( const char *c ) { idStr s( c ); while ( s.Length() ) { int i = s.Find( ";" ); cmdSystem->BufferCommandText( CMD_EXEC_NOW, i < 0 ? s.c_str() : s.Left( i ).c_str() ); if ( i < 0 ) break; s = s.Right( s.Length() - i - 1 ); s.StripLeading( ' ' ); } }
static float F( const char *n, float d ) { const char *e = getenv( n ); return e ? atof( e ) : d; }

static const idVec3 lights[] = { idVec3( 150, -120, 170 ), idVec3( 200, 140, 120 ), idVec3( 420, 0, 190 ) };
class G : public idGame { public:
	idRenderWorld *w; int tic, drawn; renderView_t v;
	void Init( void ) { w = NULL; tic = drawn = 0; }
	void InitFromNewMap( const char *, idRenderWorld *rw, idSoundWorld *, bool, bool, int ) {
		w = rw;
		const int on = (int)F( "LIGHTS", 7 );
		for ( int i = 0; i < 3; i++ ) {
			if ( !( on & ( 1 << i ) ) ) continue;
			renderLight_t l; memset( &l, 0, sizeof( l ) ); l.axis = mat3_identity; l.origin = lights[i];
			l.pointLight = true; l.lightRadius.Set( 400, 400, 400 ); l.shader = declManager->FindMaterial( "lights/test_plain" );
			for ( int k = 0; k < 4; k++ ) l.shaderParms[k] = F( "LIGHT", 0.6f );
			w->AddLightDef( &l );
		}
		memset( &v, 0, sizeof( v ) ); v.width = 640; v.height = 480; v.fov_x = 90; v.fov_y = 58.7f; v.viewID = 1; for ( int k = 0; k < 4; k++ ) v.shaderParms[k] = 1;
		v.vieworg.Set( F( "CX", 60 ), F( "CY", 0 ), F( "CZ", 110 ) ); v.viewaxis = idAngles( F( "PITCH", 14 ), F( "YAW", 0 ), 0 ).ToMat3();
	}
	gameReturn_t RunFrame( const usercmd_t *c ) {
		tic++; v.time = 1600;
		gameReturn_t r; memset( &r, 0, sizeof( r ) ); return r;
	}
	bool Draw( int ) {
		if ( !w ) return false;
		w->RenderScene( &v ); drawn++;
		if ( drawn == (int)F( "FRAMES", 60 ) ) {
			if ( getenv( "SHINELIST" ) ) cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "listShine\n" );
			cmdSystem->BufferCommandText( CMD_EXEC_APPEND, "screenshot shot.tga\nquit\n" );
		}
		return true;
	}
	void Shutdown() {} void SetLocalClient( int ) {} const idDict *SetUserInfo( int, const idDict &, bool, bool ) { return NULL; }
	const idDict *GetUserInfo( int ) { return NULL; } void ThrottleUserInfo() {} void SetServerInfo( const idDict & ) {}
	idDict d; const idDict &GetPersistentPlayerInfo( int ) { return d; } void SetPersistentPlayerInfo( int, const idDict & ) {}
	bool InitFromSaveGame( const char *, idRenderWorld *, idSoundWorld *, idFile * ) { return false; }
	void SaveGame( idFile * ) {} void MapShutdown() {} void CacheDictionaryMedia( const idDict * ) {} void SpawnPlayer( int ) {}
	
	escReply_t HandleESC( idUserInterface ** ) { return ESC_MAIN; } idUserInterface *StartMenu() { return NULL; } const char *HandleGuiCommands( const char * ) { return NULL; }
	void HandleMainMenuCommands( const char *, idUserInterface * ) {} allowReply_t ServerAllowClient( int, const char *, const char *, const char *, char[MAX_STRING_CHARS] ) { return ALLOW_NO; }
	void ServerClientConnect( int, const char * ) {} void ServerClientBegin( int ) {} void ServerClientDisconnect( int ) {} void ServerWriteInitialReliableMessages( int ) {}
	void ServerWriteSnapshot( int, int, idBitMsg &, byte *, int ) {} bool ServerApplySnapshot( int, int ) { return false; } void ServerProcessReliableMessage( int, const idBitMsg & ) {}
	void ClientReadSnapshot( int, int, const int, const int, const int, const int, const idBitMsg & ) {} bool ClientApplySnapshot( int, int ) { return false; }
	void ClientProcessReliableMessage( int, const idBitMsg & ) {} gameReturn_t ClientPrediction( int, const usercmd_t *, bool ) { gameReturn_t r; memset( &r, 0, sizeof( r ) ); return r; }
	void SelectTimeGroup( int ) {} int GetTimeGroupTime( int ) { return 0; } void GetBestGameType( const char *, const char *, char[MAX_STRING_CHARS] ) {}
	void GetClientStats( int, char *, const int ) {} void SwitchTeam( int, int ) {} bool DownloadRequest( const char *, const char *, const char *, char[MAX_STRING_CHARS] ) { return false; }
	void GetMapLoadingGUI( char[MAX_STRING_CHARS] ) {}
};
static G g; static gameExport_t ex;
extern "C" __attribute__((visibility("default"))) gameExport_t *GetGameAPI( gameImport_t *i ) {
	sys = i->sys; common = i->common; cmdSystem = i->cmdSystem; cvarSystem = i->cvarSystem; fileSystem = i->fileSystem; renderSystem = i->renderSystem;
	soundSystem = i->soundSystem; renderModelManager = i->renderModelManager; uiManager = i->uiManager; declManager = i->declManager; collisionModelManager = i->collisionModelManager;
	idLib::sys = sys; idLib::common = common; idLib::cvarSystem = cvarSystem; idLib::fileSystem = fileSystem; idLib::Init(); idCVar::RegisterStaticVars();
	ex.version = GAME_API_VERSION; ex.game = &g; ex.gameEdit = NULL; return &ex;
}
