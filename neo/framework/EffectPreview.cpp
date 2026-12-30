// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	The effect preview, see EffectPreview.h. The way of a picture:

	Request:	EffectPreview_Draw > ParseRequest
	Effect:		SetEffect gives the decl the editor's text, PlaceEffect puts it into the world
	Room:		BuildRoom, large enough for the effect. Smoke needs walls and a light to look like anything
	Picture:	DrawPicture, an ordinary frame of the renderer that is read back

	The editor owns the clock. Every request says which moment it wants, so pausing, stepping and starting
	over need little here: a time that stands still stops the smoke, and one that goes back starts it over.

===============================================================================
*/

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/DeclManager.h"
#include "framework/DeclParticle.h"
#include "renderer/ModelManager.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Vulkan/vk_particles.h"

#include "framework/EffectPreview.h"

// CVAR_INIT: turns the whole program into something else, so only the command line can do it
static idCVar com_effectPreview( "com_effectPreview", "0", CVAR_SYSTEM | CVAR_INTEGER | CVAR_INIT,
	"draw particle effects for the level editor DarkRadiant, which connects to this local TCP port (command line only, 0 = off)", 0, 65535 );

static const char *	EFFECT_NAME = "_effectPreview";
static const char *	ROOM_MATERIAL = "_effectPreviewRoom";
static const char *	ROOM_IMAGE = "_effectPreviewTiles";
static const int	START_TIME = 1000;			// msec. Some effects look at the time before their start, which must not be negative
static const int	MAX_SIZE = 2048;			// pixels
static const int	WAIT_FOR_EDITOR = 60000;	// msec
static const int	WAIT_AFTER_EDITOR = 3000;
static const int	CATCH_UP_STEP = 50;			// msec
static const int	CATCH_UP = 3000;			// how much of the smoke's past is worth it after a jump in time
static const int	CATCH_UP_EDITED = 1000;		// shorter, because every step of a slider in the editor waits for it

typedef struct {
	int				width;
	int				height;
	int				time;		// msec since the effect started
	idVec3			origin;		// of the view
	idVec3			forward;
	idVec3			up;
	float			fov;		// horizontal, degrees
	idMat3			axis;		// of the effect
	idStr			text;		// the effect's block, with its braces
} previewRequest_t;

static struct {
	idRenderWorldLocal *	world;
	idRenderModel *			room;
	qhandle_t				roomDef;
	qhandle_t				effectDef;
	qhandle_t				lightDef;
	idBounds				roomBounds;
	idStr					text;
	idMat3					axis;
	int						time;
	int						lastConnected;
	bool					wasConnected;
} preview = { NULL, NULL, -1, -1, -1 };

/*
====================
EffectPreview_Port
====================
*/
int EffectPreview_Port( void ) {
	return com_effectPreview.GetInteger();
}

/*
====================
EffectPreview_SetCvars
====================
*/
void EffectPreview_SetCvars( void ) {
	cvarSystem->SetCVarBool( "r_fullscreen", false );
	cvarSystem->SetCVarInteger( "r_mode", -1 );
	cvarSystem->SetCVarInteger( "r_customWidth", 640 );
	cvarSystem->SetCVarInteger( "r_customHeight", 480 );
	cvarSystem->SetCVarInteger( "r_swapInterval", 0 );
	cvarSystem->SetCVarBool( "r_vkHDROutput", false );
	cvarSystem->SetCVarBool( "r_vkDynamicResolution", false );
	cvarSystem->SetCVarFloat( "r_vkLevelTint", 0.0f );	// the preview is no level, and each has its own
	cvarSystem->SetCVarBool( "s_noSound", true );
	cvarSystem->SetCVarBool( "in_nograb", true );
}

/*
====================
EffectPreview_Frame
====================
*/
void EffectPreview_Frame( bool connected ) {
	const int now = Sys_Milliseconds();
	if ( connected || !preview.lastConnected ) {
		preview.lastConnected = now;
		preview.wasConnected |= connected;
	}
	if ( now - preview.lastConnected > ( preview.wasConnected ? WAIT_AFTER_EDITOR : WAIT_FOR_EDITOR ) ) {
		common->Printf( "effect preview: the editor is gone\n" );
		cmdSystem->BufferCommandText( CMD_EXEC_NOW, "quit\n" );
	}
}

/*
====================
SetDecl

	The decl is of no file, and is parsed when it is looked for the next time
====================
*/
static void SetDecl( declType_t type, const char *name, const char *text ) {
	idDecl *decl = declManager->CreateNewDecl( type, name, "effectpreview" );
	decl->SetText( text );
	decl->Invalidate();
}

/*
====================
RoomImage

	Large tiles with dark joints: without them nobody could tell how far away a wall is
====================
*/
static void RoomImage( idImage *image ) {
	const int SIZE = 128;
	static byte data[SIZE][SIZE][4];
	for ( int y = 0; y < SIZE; y++ ) {
		for ( int x = 0; x < SIZE; x++ ) {
			const byte c = ( x < 2 || y < 2 ) ? 60 : 180;
			data[y][x][0] = data[y][x][1] = data[y][x][2] = c;
			data[y][x][3] = 255;
		}
	}
	image->GenerateImage( (byte *)data, SIZE, SIZE, TF_DEFAULT, false, TR_REPEAT, TD_HIGH_QUALITY );
}

/*
====================
BuildRoom

	A box that is seen from inside only, so the camera can stand outside and look in
====================
*/
static void BuildRoom( const idBounds &bounds ) {
	const float TILE = 32.0f;	// units

	if ( preview.roomDef >= 0 ) {
		preview.world->FreeEntityDef( preview.roomDef );
		preview.roomDef = -1;
	}
	if ( preview.room ) {
		renderModelManager->FreeModel( preview.room );
	}
	preview.room = renderModelManager->AllocModel();
	preview.room->InitEmpty( "effectPreviewRoom" );
	preview.roomBounds = bounds;

	srfTriangles_t *tri = preview.room->AllocSurfaceTriangles( 24, 36 );
	for ( int side = 0; side < 6; side++ ) {
		const int axis = side >> 1;
		const int u = ( axis + 1 ) % 3;
		const int v = ( axis + 2 ) % 3;
		for ( int i = 0; i < 4; i++ ) {
			idDrawVert &vert = tri->verts[side * 4 + i];
			vert.Clear();
			vert.xyz[axis] = bounds[side & 1][axis];
			vert.xyz[u] = bounds[( i == 1 || i == 2 ) ? 1 : 0][u];
			vert.xyz[v] = bounds[i >= 2 ? 1 : 0][v];
			vert.st[0] = vert.xyz[u] / TILE;
			vert.st[1] = vert.xyz[v] / TILE;
			vert.normal.Zero();
			vert.normal[axis] = ( side & 1 ) ? -1.0f : 1.0f;
			vert.color[0] = vert.color[1] = vert.color[2] = vert.color[3] = 255;
		}
		// clockwise seen from inside
		static const int order[2][6] = { { 0, 2, 1, 0, 3, 2 }, { 0, 1, 2, 0, 2, 3 } };
		for ( int i = 0; i < 6; i++ ) {
			tri->indexes[side * 6 + i] = side * 4 + order[side & 1][i];
		}
	}
	tri->numVerts = 24;
	tri->numIndexes = 36;
	tri->bounds = bounds;
	tri->generateNormals = false;	// the exact ones: created ones would round the corners

	modelSurface_t surface;
	surface.id = 0;
	surface.geometry = tri;
	surface.shader = declManager->FindMaterial( ROOM_MATERIAL );
	preview.room->AddSurface( surface );
	preview.room->FinishSurfaces();

	renderEntity_t ent;
	memset( &ent, 0, sizeof( ent ) );
	ent.hModel = preview.room;
	ent.axis.Identity();
	ent.bounds = bounds;
	for ( int i = 0; i < 4; i++ ) {
		ent.shaderParms[i] = 1.0f;
	}
	preview.roomDef = preview.world->AddEntityDef( &ent );

	// a lamp high in the middle
	const idVec3 size = bounds[1] - bounds[0];
	renderLight_t light;
	memset( &light, 0, sizeof( light ) );
	light.origin = bounds.GetCenter();
	light.origin.z = bounds[0].z + size.z * 0.75f;
	light.axis.Identity();
	light.pointLight = true;
	light.lightRadius = size * 1.25f;
	for ( int i = 0; i < 4; i++ ) {
		light.shaderParms[i] = 1.0f;
	}
	if ( preview.lightDef < 0 ) {
		preview.lightDef = preview.world->AddLightDef( &light );
	} else {
		preview.world->UpdateLightDef( preview.lightDef, &light );
	}
}

/*
====================
OpenWorld
====================
*/
static void OpenWorld( void ) {
	globalImages->ImageFromFunction( ROOM_IMAGE, RoomImage );
	SetDecl( DECL_MATERIAL, ROOM_MATERIAL, va( "material %s\n{\n\tnoshadows\n\tdiffusemap %s\n}\n", ROOM_MATERIAL, ROOM_IMAGE ) );

	preview.world = static_cast<idRenderWorldLocal *>( renderSystem->AllocRenderWorld() );
	preview.world->InitFromMap( NULL );
	// the renderer treats a world without a map as a model in a menu: no gas, no fog, no grading
	preview.world->mapName = "maps/effectpreview";
}

/*
====================
PlaceEffect

	A new entity every time, because dynamic models keep the surfaces they made for one
====================
*/
static void PlaceEffect( const idMat3 &axis ) {
	if ( preview.effectDef >= 0 ) {
		preview.world->FreeEntityDef( preview.effectDef );
	}
	renderEntity_t ent;
	memset( &ent, 0, sizeof( ent ) );
	ent.hModel = renderModelManager->FindModel( va( "%s.prt", EFFECT_NAME ) );
	ent.axis = axis;
	ent.bounds = ent.hModel->Bounds( &ent );
	for ( int i = 0; i < 4; i++ ) {
		ent.shaderParms[i] = 1.0f;
	}
	ent.shaderParms[SHADERPARM_TIMEOFFSET] = -MS2SEC( START_TIME );
	preview.effectDef = preview.world->AddEntityDef( &ent );
	preview.axis = axis;
}

/*
====================
SetEffect

	Returns false when the text can't be understood
====================
*/
static bool SetEffect( const idStr &text ) {
	// what is drawn from the old stages has to go before they do
	R_RenderThread_Sync();
	if ( preview.effectDef >= 0 ) {
		preview.world->FreeEntityDef( preview.effectDef );
		preview.effectDef = -1;
	}
	SetDecl( DECL_PARTICLE, EFFECT_NAME, va( "particle %s\n", EFFECT_NAME ) + text );
	const idDeclParticle *particle = static_cast<const idDeclParticle *>( declManager->FindType( DECL_PARTICLE, EFFECT_NAME ) );
	preview.text = text;
	VK_Gas_LevelChanged();	// it remembers the stages by their address

	// generous, so that smoke has a way to go before it meets the ceiling; and in steps, or every little
	// change of the effect would move the walls
	const idBounds &effect = particle->bounds;
	const float radius = Max( 80.0f, effect.IsCleared() ? 0.0f : effect.GetRadius() );
	const float half = idMath::Ceil( radius * 1.5f / 64.0f ) * 64.0f;
	idBounds room;
	room[0].Set( -half, -half, idMath::Floor( Min( 0.0f, effect.IsCleared() ? 0.0f : effect[0].z ) / 16.0f ) * 16.0f );
	room[1].Set( half, half, room[0].z + half * 2.0f );
	if ( !preview.room || room != preview.roomBounds ) {
		BuildRoom( room );
	}
	return particle->GetState() == DS_PARSED;
}

/*
====================
ParseRequest

	size <width> <height>
	time <msec>
	origin <x> <y> <z>
	forward <x> <y> <z>
	up <x> <y> <z>
	fov <degrees>
	axis <nine numbers>
	text
	{ the particle's block, up to the end }
====================
*/
static bool ParseRequest( const char *text, previewRequest_t &r ) {
	idLexer src( text, idStr::Length( text ), "effect preview", LEXFL_NOFATALERRORS | LEXFL_NOERRORS | LEXFL_NOWARNINGS );
	idToken token;
	const char *body = strstr( text, "\ntext\n" );

	r.width = r.height = 0;
	r.time = 0;
	r.origin.Zero();
	r.forward.Set( 1.0f, 0.0f, 0.0f );
	r.up.Set( 0.0f, 0.0f, 1.0f );
	r.fov = 60.0f;
	r.axis.Identity();
	if ( !body ) {
		return false;
	}
	r.text = body + 6;
	while ( src.ReadToken( &token ) && token != "text" ) {
		if ( token == "size" ) {
			r.width = src.ParseInt();
			r.height = src.ParseInt();
		} else if ( token == "time" ) {
			r.time = src.ParseInt();
		} else {
			float *values;
			int count = 3;
			if ( token == "origin" ) {
				values = r.origin.ToFloatPtr();
			} else if ( token == "forward" ) {
				values = r.forward.ToFloatPtr();
			} else if ( token == "up" ) {
				values = r.up.ToFloatPtr();
			} else if ( token == "fov" ) {
				values = &r.fov;
				count = 1;
			} else if ( token == "axis" ) {
				values = r.axis.ToFloatPtr();
				count = 9;
			} else {
				src.SkipRestOfLine();	// of a newer editor
				continue;
			}
			for ( int i = 0; i < count; i++ ) {
				values[i] = src.ParseFloat();
			}
		}
	}
	r.time = Max( 0, r.time );
	r.fov = idMath::ClampFloat( 1.0f, 170.0f, r.fov );
	return r.width >= 16 && r.height >= 16 && r.width <= MAX_SIZE && r.height <= MAX_SIZE
		&& r.forward.Normalize() > 0.0f && r.up.Normalize() > 0.0f;
}

/*
====================
DrawFrame
====================
*/
static void DrawFrame( const previewRequest_t &r, int time ) {
	renderView_t view;
	memset( &view, 0, sizeof( view ) );
	view.width = SCREEN_WIDTH;
	view.height = SCREEN_HEIGHT;
	view.fov_x = r.fov;
	view.fov_y = RAD2DEG( 2.0f * idMath::ATan( idMath::Tan( DEG2RAD( r.fov * 0.5f ) ) * r.height / r.width ) );
	view.vieworg = r.origin;
	view.viewaxis[0] = r.forward;
	view.viewaxis[1] = r.up.Cross( r.forward );
	view.viewaxis[1].Normalize();
	view.viewaxis[2] = r.forward.Cross( view.viewaxis[1] );
	view.time = START_TIME + time;
	for ( int i = 0; i < 4; i++ ) {
		view.shaderParms[i] = 1.0f;
	}

	renderSystem->BeginFrame( glConfig.vidWidth, glConfig.vidHeight );
	preview.world->RenderScene( &view );
	renderSystem->EndFrame( NULL, NULL );
}

/*
====================
DrawPicture

	Smoke is a simulation that only knows the way forward: after a jump in time the frames up to the wanted
	one are drawn too, but not sent
====================
*/
static void DrawPicture( const previewRequest_t &r, int simulatedTo, idList<char> &reply ) {
	if ( glConfig.vidWidth != r.width || glConfig.vidHeight != r.height ) {
		// the window has the size of the picture: the renderer does its full work, upscaling and
		// post-processing included, for the whole window only
		R_RenderThread_Sync();
		glimpParms_t parms = GLimp_GetCurState();
		parms.width = r.width;
		parms.height = r.height;
		GLimp_SetScreenParms( parms );
		GLimp_UpdateWindowSize();
	}

	for ( int time = simulatedTo + CATCH_UP_STEP; time < r.time; time += CATCH_UP_STEP ) {
		DrawFrame( r, time );
	}
	DrawFrame( r, r.time );
	R_RenderThread_Sync();

	// the high DPI modes of some systems make a window larger than asked for
	const int width = glConfig.vidWidth;
	const int height = glConfig.vidHeight;
	const idStr header = va( "picture %d %d\n", width, height );
	reply.SetNum( header.Length() + width * height * 3, false );
	memcpy( reply.Ptr(), header.c_str(), header.Length() );
	byte *pixels = (byte *)reply.Ptr() + header.Length();
	qglPixelStorei( GL_PACK_ALIGNMENT, 1 );
	qglReadPixels( 0, 0, width, height, GL_RGB, GL_UNSIGNED_BYTE, pixels );
	qglPixelStorei( GL_PACK_ALIGNMENT, 4 );

	// the player's brightness and gamma are applied on the way to the screen, after what is read here
	const float brightness = r_brightness.GetFloat();
	const float gamma = r_gamma.GetFloat() > 0.1f ? r_gamma.GetFloat() : 1.0f;
	if ( brightness != 1.0f || gamma != 1.0f ) {
		byte table[256];
		for ( int i = 0; i < 256; i++ ) {
			table[i] = (byte)idMath::ClampInt( 0, 255, idMath::Ftoi( idMath::Pow( i / 255.0f * brightness, 1.0f / gamma ) * 255.0f + 0.5f ) );
		}
		for ( int i = 0; i < width * height * 3; i++ ) {
			pixels[i] = table[pixels[i]];
		}
	}
}

/*
====================
EffectPreview_Draw
====================
*/
void EffectPreview_Draw( const char *request, idList<char> &reply ) {
	const auto fail = [&reply]( const char *error ) {
		reply.SetNum( idStr::Length( error ), false );
		memcpy( reply.Ptr(), error, reply.Num() );
	};
	previewRequest_t r;

	if ( !ParseRequest( request, r ) ) {
		fail( "ERROR: the request is not complete\n" );
		return;
	}
	if ( !glConfig.isInitialized ) {
		fail( "ERROR: the renderer didn't start\n" );
		return;
	}
	if ( !preview.world ) {
		OpenWorld();
	}
	int simulatedTo = Max( preview.time, r.time - CATCH_UP );
	if ( r.text != preview.text || preview.effectDef < 0 ) {
		if ( !SetEffect( r.text ) ) {
			fail( "ERROR: the engine can't read this effect\n" );
			return;
		}
		PlaceEffect( r.axis );
		simulatedTo = Max( 0, r.time - CATCH_UP_EDITED );
	} else if ( r.time < preview.time ) {
		VK_Gas_LevelChanged();	// the smoke of what comes later
		PlaceEffect( r.axis );
		simulatedTo = Max( 0, r.time - CATCH_UP );
	} else if ( r.axis != preview.axis ) {
		PlaceEffect( r.axis );
	}
	preview.time = r.time;
	DrawPicture( r, simulatedTo, reply );
}

/*
====================
EffectPreview_Shutdown
====================
*/
void EffectPreview_Shutdown( void ) {
	if ( preview.world ) {
		R_RenderThread_Sync();
		renderSystem->FreeRenderWorld( preview.world );
		preview.world = NULL;
	}
	if ( preview.room ) {
		renderModelManager->FreeModel( preview.room );
		preview.room = NULL;
	}
	preview.roomDef = preview.effectDef = preview.lightDef = -1;
}
