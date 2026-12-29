/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// see RemasterHud.h. This file is shared word for word by the
// base game (game/) and Resurrection of Evil (d3xp/).

#include "sys/platform.h"
#include "idlib/LangDict.h"
#include "framework/FileSystem.h"
#include "framework/CmdSystem.h"
#include "renderer/RenderSystem.h"
#include "ui/UserInterface.h"

#include "gamesys/SysCvar.h"
#include "ai/AAS_local.h"
#include "ai/AI.h"
#include "Item.h"
#include "Trigger.h"
#include "Player.h"
#include "Game_local.h"
#include "RemasterHud.h"

static idCVar g_subtitles( "g_subtitles", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"show subtitles for PDA audio logs and videos (needs subtitles/*.subs, written by the d3remaster tool)" );
static idCVar g_subtitleScale( "g_subtitleScale", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"size of the subtitles", 0.5f, 2.0f );
static idCVar g_hitmarker( "g_hitmarker", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"show a hit marker around the crosshair when a shot damages an enemy" );
static idCVar g_mapZoom( "g_mapZoom", "2048", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"level map: world units shown across the height of the screen", 256.0f, 16384.0f );
static idCVar g_mapOpacity( "g_mapOpacity", "0.85", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"level map: opacity of its background over the game", 0.0f, 1.0f );
static idCVar g_aimAssist( "g_aimAssist", "0", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"gamepad aim assist strength (0 = off, 1 = normal); single player only, never for the mouse", 0.0f, 2.0f );

// ---------------------------------------------------------------------------------------------
// shared drawing helpers
// ---------------------------------------------------------------------------------------------

/*
====================
WhiteMaterial
====================
*/
static const idMaterial *WhiteMaterial( void ) {
	return declManager->FindMaterial( "_white" );
}

/*
===============================================================================

	idHudTris

	A batch of coloured triangles in 640x480 virtual coordinates

===============================================================================
*/

class idHudTris {
public:
	// gui surfaces take their colour only from SetColor
	// (idGuiModel ignores vertex colours and _white has no vertexColor stage), so a batch holds
	// one colour: a new colour draws what is queued first. Batches can be clipped to a rect.
						idHudTris( void ) : curColor( 1.0f, 1.0f, 1.0f, 1.0f ), clip( false ), clipX0( 0.0f ), clipY0( 0.0f ), clipX1( 640.0f ), clipY1( 480.0f ) {}
	void				SetClip( float x0, float y0, float x1, float y1 ) {
		Flush();
		clip = true; clipX0 = x0; clipY0 = y0; clipX1 = x1; clipY1 = y1;
	}
	void				ClearClip( void ) {
		Flush();
		clip = false;
	}
	void				Clear( void ) { verts.SetNum( 0, false ); indexes.SetNum( 0, false ); }
	void				Tri( const idVec2 &a, const idVec2 &b, const idVec2 &c, const idVec4 &color ) {
		// one colour per batch
		if ( indexes.Num() && !curColor.Compare( color ) ) {
			Flush();
		}
		curColor = color;
		const int base = verts.Num();
		AddVert( a ); AddVert( b ); AddVert( c );
		indexes.Append( base ); indexes.Append( base + 1 ); indexes.Append( base + 2 );
		if ( verts.Num() > 6000 ) {
			Flush();
		}
	}
	void				Quad( const idVec2 &a, const idVec2 &b, const idVec2 &c, const idVec2 &d, const idVec4 &color ) {
		Tri( a, b, c, color );
		Tri( a, c, d, color );
	}
	// a line of the given width in screen pixels (pxW / pxH: screen pixels per virtual unit)
	void				Line( const idVec2 &a, const idVec2 &b, float width, float pxW, float pxH, const idVec4 &color ) {
		const idVec2 d( ( b.x - a.x ) * pxW, ( b.y - a.y ) * pxH );
		const float len = d.Length();
		if ( len < 0.01f ) {
			return;
		}
		const idVec2 n( -d.y / len * width * 0.5f / pxW, d.x / len * width * 0.5f / pxH );
		Quad( a + n, b + n, b - n, a - n, color );
	}
	void				Flush( void ) {
		if ( indexes.Num() ) {
			// the batch colour and clip rect
			renderSystem->SetColor( curColor );
			renderSystem->DrawStretchPic( verts.Ptr(), indexes.Ptr(), verts.Num(), indexes.Num(), WhiteMaterial(), clip, clipX0, clipY0, clipX1, clipY1 );
			renderSystem->SetColor4( 1.0f, 1.0f, 1.0f, 1.0f );
		}
		Clear();
	}

private:
	idList<idDrawVert>	verts;
	idList<glIndex_t>	indexes;
	idVec4				curColor;
	bool				clip;
	float				clipX0, clipY0, clipX1, clipY1;

	void				AddVert( const idVec2 &p ) {	// white, the colour comes from SetColor
		idDrawVert &v = verts.Alloc();
		v.Clear();
		v.xyz.Set( p.x, p.y, 0.0f );
		v.st.Set( 0.5f, 0.5f );
		v.normal.Set( 0.0f, 0.0f, 1.0f );
		v.tangents[0].Set( 1.0f, 0.0f, 0.0f );
		v.tangents[1].Set( 0.0f, 1.0f, 0.0f );
		v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
	}
};

static idHudTris hudTris;

/*
====================
PixelScale

	Screen pixels per 640x480 virtual unit
====================
*/
static void PixelScale( float &pxW, float &pxH ) {
	pxW = Max( 1, renderSystem->GetScreenWidth() ) / 640.0f;
	pxH = Max( 1, renderSystem->GetScreenHeight() ) / 480.0f;
}

// the overlay gui of the d3remaster mod (subtitles, map labels); NULL without the mod, then the
// console font is used
static idUserInterface *overlayGui = NULL;
static bool overlayGuiChecked = false;

/*
====================
OverlayGui
====================
*/
static idUserInterface *OverlayGui( void ) {
	if ( !overlayGuiChecked ) {
		overlayGuiChecked = true;
		const char *path = "guis/remaster_overlay.gui";
		if ( fileSystem->ReadFile( path, NULL, NULL ) > 0 ) {
			overlayGui = uiManager->FindGui( path, true, false, true );
		}
	}
	return overlayGui;
}

/*
====================
DrawTextCentered

	Text in the console font, centered on x; returns the height used
====================
*/
static float DrawTextCentered( float x, float y, const char *text, const idVec4 &color, float scale ) {
	// the console font is 8x16 screen pixels at 640x480; scale it with the screen height
	float pxW, pxH;
	PixelScale( pxW, pxH );
	const float charW = SMALLCHAR_WIDTH * scale;
	const int len = idStr::LengthWithoutColors( text );
	const int sx = idMath::FtoiFast( x - len * charW * 0.5f );
	renderSystem->DrawSmallStringExt( sx, idMath::FtoiFast( y ), text, color, true, declManager->FindMaterial( "textures/bigchars" ) );
	return SMALLCHAR_HEIGHT * scale;
}

// ---------------------------------------------------------------------------------------------
// subtitles
// ---------------------------------------------------------------------------------------------

typedef struct {
	float		start;		// seconds from the start of the sound
	float		end;
	idStr		text;
} subtitleCue_t;

typedef struct {
	idStr					sound;		// sound shader name, lower case
	idList<subtitleCue_t>	cues;
} subtitleTrack_t;

static idList<subtitleTrack_t>	subtitleTracks;
static bool						subtitlesLoaded = false;
static const subtitleTrack_t *	activeTrack = NULL;
static int						activeTrackStart = 0;

/*
====================
LoadSubtitles

	subtitles/<anything>.subs:
	    "sound shader name" {
	        <start seconds> <end seconds> "text"
	        ...
	    }
====================
*/
static void LoadSubtitles( void ) {
	subtitlesLoaded = true;
	subtitleTracks.Clear();
	idFileList *files = fileSystem->ListFiles( "subtitles", ".subs", true );
	for ( int f = 0; f < files->GetNumFiles(); f++ ) {
		idStr path = idStr( "subtitles/" ) + files->GetFile( f );
		idLexer src( LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS | LEXFL_NOSTRINGESCAPECHARS );
		if ( !src.LoadFile( path ) ) {
			continue;
		}
		idToken token;
		while ( src.ReadToken( &token ) ) {
			subtitleTrack_t &track = subtitleTracks.Alloc();
			track.sound = token;
			track.sound.ToLower();
			if ( !src.ExpectTokenString( "{" ) ) {
				subtitleTracks.RemoveIndex( subtitleTracks.Num() - 1 );
				break;
			}
			while ( src.ReadToken( &token ) && token != "}" ) {
				subtitleCue_t cue;
				src.UnreadToken( &token );
				cue.start = src.ParseFloat();
				cue.end = src.ParseFloat();
				if ( !src.ReadToken( &token ) ) {
					break;
				}
				cue.text = common->GetLanguageDict()->GetString( token );
				track.cues.Append( cue );
			}
		}
	}
	fileSystem->FreeFileList( files );
	if ( subtitleTracks.Num() ) {
		gameLocal.Printf( "%d subtitle tracks\n", subtitleTracks.Num() );
	}
}

/*
====================
idRemasterHud::StartSubtitles
====================
*/
void idRemasterHud::StartSubtitles( const char *soundShader ) {
	activeTrack = NULL;
	if ( !g_subtitles.GetBool() || soundShader == NULL || !soundShader[0] ) {
		return;
	}
	if ( !subtitlesLoaded ) {
		LoadSubtitles();
	}
	for ( int i = 0; i < subtitleTracks.Num(); i++ ) {
		if ( subtitleTracks[i].sound.Icmp( soundShader ) == 0 ) {
			activeTrack = &subtitleTracks[i];
			activeTrackStart = gameLocal.realClientTime;
			return;
		}
	}
}

/*
====================
idRemasterHud::StopSubtitles
====================
*/
void idRemasterHud::StopSubtitles( void ) {
	activeTrack = NULL;
}

/*
====================
DrawSubtitles
====================
*/
static void DrawSubtitles( void ) {
	if ( activeTrack == NULL || !g_subtitles.GetBool() ) {
		return;
	}
	const float t = ( gameLocal.realClientTime - activeTrackStart ) * 0.001f;
	const char *text = NULL;
	bool more = false;
	for ( int i = 0; i < activeTrack->cues.Num(); i++ ) {
		const subtitleCue_t &cue = activeTrack->cues[i];
		if ( t >= cue.start && t <= cue.end ) {
			text = cue.text.c_str();
		}
		if ( cue.end > t ) {
			more = true;
		}
	}
	if ( !more ) {
		activeTrack = NULL;
	}
	idUserInterface *gui = OverlayGui();
	if ( gui ) {
		gui->SetStateString( "subtitle", text ? text : "" );
		gui->SetStateBool( "subtitleOn", text != NULL );
		gui->SetStateFloat( "subtitleScale", 0.3f * g_subtitleScale.GetFloat() );
		return;	// drawn with the rest of the overlay gui
	}
	if ( text ) {
		// console font fallback: one line per 70 characters
		idStr s = text;
		float y = 400.0f;
		while ( s.Length() ) {
			int cut = s.Length();
			if ( cut > 70 ) {
				cut = 70;
				while ( cut > 30 && s[cut] != ' ' ) {
					cut--;
				}
			}
			idStr line = s.Left( cut );
			s = s.Mid( cut, s.Length() - cut );
			s.StripLeading( ' ' );
			y += DrawTextCentered( 320.0f, y, line, idVec4( 1, 1, 1, 1 ), 1.0f );
		}
	}
}

// ---------------------------------------------------------------------------------------------
// hit marker
// ---------------------------------------------------------------------------------------------

static int hitTime = -100000;
static bool hitKill = false;

/*
====================
idRemasterHud::Hit
====================
*/
void idRemasterHud::Hit( bool kill ) {
	if ( !g_hitmarker.GetBool() ) {
		return;
	}
	hitTime = gameLocal.realClientTime;
	hitKill = kill;
}

/*
====================
DrawHitmarker
====================
*/
static void DrawHitmarker( void ) {
	if ( !g_hitmarker.GetBool() ) {
		return;
	}
	const int duration = hitKill ? 450 : 250;
	const int age = gameLocal.realClientTime - hitTime;
	if ( age < 0 || age >= duration ) {
		return;
	}
	const float fade = 1.0f - (float)age / duration;
	float pxW, pxH;
	PixelScale( pxW, pxH );
	// four short diagonal strokes around the crosshair, a little wider for a kill; sizes in screen
	// pixels of a 1080p screen, scaled with the screen height
	const float unit = renderSystem->GetScreenHeight() / 1080.0f;
	const float inner = ( hitKill ? 14.0f : 10.0f ) * unit;
	const float outer = ( hitKill ? 30.0f : 22.0f ) * unit;
	const float width = ( hitKill ? 3.5f : 2.5f ) * unit;
	const idVec4 color = hitKill ? idVec4( 1.0f, 0.25f, 0.2f, fade ) : idVec4( 1.0f, 1.0f, 1.0f, fade * 0.9f );
	const idVec2 c( 320.0f, 240.0f );
	for ( int i = 0; i < 4; i++ ) {
		const float sx = ( i & 1 ) ? 1.0f : -1.0f;
		const float sy = ( i & 2 ) ? 1.0f : -1.0f;
		const idVec2 a( c.x + sx * inner * 0.7071f / pxW, c.y + sy * inner * 0.7071f / pxH );
		const idVec2 b( c.x + sx * outer * 0.7071f / pxW, c.y + sy * outer * 0.7071f / pxH );
		hudTris.Line( a, b, width, pxW, pxH, color );
	}
	hudTris.Flush();
}

// ---------------------------------------------------------------------------------------------
// level map
// ---------------------------------------------------------------------------------------------

typedef struct {
	idVec3		a, b;
} mapEdge_t;

typedef struct {
	int			firstVert;
	int			numVerts;
	float		z;			// average floor height
} mapPoly_t;

typedef struct {
	idVec3		origin;
	idStr		label;
	bool		exit;
} mapMarker_t;

static bool					mapOpen = false;
static idStr				mapBuiltFor;
static idList<idVec3>		mapVerts;
static idList<mapPoly_t>	mapPolys;
static idList<mapEdge_t>	mapWalls;
static idList<mapMarker_t>	mapMarkers;
static int					mapMarkersTime = -100000;
static float				mapZoomFactor = 1.0f;

/*
====================
idRemasterHud::ToggleMap
====================
*/
void idRemasterHud::ToggleMap( bool inPda ) {
	// the map only exists inside the PDA (user request: never over
	// gameplay); toggleMap opens the PDA first (SysCmds), the PDA's Map button calls this directly
	mapOpen = inPda && !mapOpen;
	mapMarkersTime = -100000;
}

/*
====================
idRemasterHud::MapOpen
====================
*/
bool idRemasterHud::MapOpen( void ) {
	return mapOpen;
}

/*
====================
idRemasterHud::ZoomMap
====================
*/
void idRemasterHud::ZoomMap( float factor ) {
	mapZoomFactor = idMath::ClampFloat( 0.125f, 8.0f, mapZoomFactor * factor );
}

/*
====================
BuildMap

	Floor polygons and their outline (walls and ledges) from the player sized AAS of the level
====================
*/
static void BuildMap( void ) {
	mapBuiltFor = gameLocal.GetMapName();
	mapVerts.Clear();
	mapPolys.Clear();
	mapWalls.Clear();

	idAAS *aas = gameLocal.GetAAS( "aas48" );
	if ( aas == NULL ) {
		aas = gameLocal.GetAAS( 0 );
	}
	if ( aas == NULL ) {
		return;
	}
	const idAASFile *file = static_cast<idAASLocal *>( aas )->GetFile();
	if ( file == NULL ) {
		return;
	}
	idAASFile *f = const_cast<idAASFile *>( file );

	// an edge used by exactly one walkable floor face is on the outline
	idList<int> edgeUse;
	edgeUse.SetNum( f->GetNumEdges() );
	memset( edgeUse.Ptr(), 0, edgeUse.Num() * sizeof( int ) );

	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int a = 1; a < f->GetNumAreas(); a++ ) {
			const aasArea_t &area = f->GetArea( a );
			if ( !( area.flags & AREA_REACHABLE_WALK ) ) {
				continue;
			}
			for ( int i = 0; i < area.numFaces; i++ ) {
				const int faceNum = f->GetFaceIndex( area.firstFace + i );
				const aasFace_t &face = f->GetFace( abs( faceNum ) );
				if ( !( face.flags & FACE_FLOOR ) ) {
					continue;
				}
				if ( pass == 0 ) {
					mapPoly_t poly;
					poly.firstVert = mapVerts.Num();
					poly.numVerts = 0;
					float z = 0.0f;
					for ( int e = 0; e < face.numEdges; e++ ) {
						const int edgeNum = f->GetEdgeIndex( face.firstEdge + e );
						const aasEdge_t &edge = f->GetEdge( abs( edgeNum ) );
						const idVec3 &v = f->GetVertex( edge.vertexNum[ edgeNum < 0 ? 1 : 0 ] );
						mapVerts.Append( v );
						z += v.z;
						poly.numVerts++;
						edgeUse[ abs( edgeNum ) ]++;
					}
					if ( poly.numVerts >= 3 ) {
						poly.z = z / poly.numVerts;
						mapPolys.Append( poly );
					} else {
						mapVerts.SetNum( poly.firstVert, false );
					}
				} else {
					for ( int e = 0; e < face.numEdges; e++ ) {
						const int edgeNum = abs( f->GetEdgeIndex( face.firstEdge + e ) );
						if ( edgeUse[ edgeNum ] == 1 ) {
							const aasEdge_t &edge = f->GetEdge( edgeNum );
							mapEdge_t w;
							w.a = f->GetVertex( edge.vertexNum[0] );
							w.b = f->GetVertex( edge.vertexNum[1] );
							mapWalls.Append( w );
						}
					}
				}
			}
		}
	}
}

/*
====================
EntityPoint

	A point where something can be found: the centre of its bounds (triggers sit at the world origin
	with their brush somewhere else)
====================
*/
static bool EntityPoint( idEntity *ent, idVec3 &point ) {
	if ( ent == NULL || ent->GetPhysics() == NULL ) {
		return false;
	}
	const idBounds &b = ent->GetPhysics()->GetAbsBounds();
	if ( !b.IsCleared() && b.GetVolume() > 0.0f ) {
		point = b.GetCenter();
		return true;
	}
	point = ent->GetPhysics()->GetOrigin();
	return point.LengthSqr() > 1.0f;
}

/*
====================
FindTriggerPoint

	What the player has to reach to trigger target: entities that target it, up to three steps back
	(trigger -> relay -> objective complete). Prefers triggers and the places with real bounds.
====================
*/
static bool FindTriggerPoint( idEntity *target, idVec3 &point ) {
	idList<idEntity *> frontier;
	frontier.Append( target );
	for ( int depth = 0; depth < 3 && frontier.Num(); depth++ ) {
		idList<idEntity *> next;
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			for ( int t = 0; t < ent->targets.Num(); t++ ) {
				idEntity *tgt = ent->targets[t].GetEntity();
				if ( tgt == NULL || frontier.FindIndex( tgt ) < 0 ) {
					continue;
				}
				if ( ent->IsType( idTrigger::Type ) && EntityPoint( ent, point ) ) {
					return true;
				}
				next.AddUnique( ent );
			}
		}
		for ( int i = 0; i < next.Num(); i++ ) {
			if ( !next[i]->IsType( idTrigger::Type ) && EntityPoint( next[i], point ) && next[i]->GetPhysics()->GetAbsBounds().GetVolume() > 0.0f ) {
				return true;
			}
		}
		frontier = next;
	}
	return EntityPoint( target, point );
}

/*
====================
UpdateMarkers
====================
*/
static void UpdateMarkers( idPlayer *player ) {
	mapMarkersTime = gameLocal.realClientTime;
	mapMarkers.Clear();
	// current objectives: their idObjectiveComplete entity tells where they're done
	for ( int i = 0; i < player->inventory.objectiveNames.Num(); i++ ) {
		const idObjectiveInfo &info = player->inventory.objectiveNames[i];
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			if ( !ent->IsType( idObjectiveComplete::Type ) ) {
				continue;
			}
			if ( idStr::Icmp( info.title, ent->spawnArgs.GetString( "objectivetitle" ) ) != 0 ) {
				continue;
			}
			mapMarker_t m;
			if ( FindTriggerPoint( ent, m.origin ) ) {
				m.label = common->GetLanguageDict()->GetString( info.title );
				m.exit = false;
				mapMarkers.Append( m );
			}
			break;
		}
	}
	// the level exit
	for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
		if ( ent->spawnArgs.GetString( "nextMap", "" )[0] == '\0' && ent->spawnArgs.GetString( "newLevel", "" )[0] == '\0' ) {
			continue;
		}
		mapMarker_t m;
		if ( FindTriggerPoint( ent, m.origin ) ) {
			m.label = "EXIT";
			m.exit = true;
			mapMarkers.Append( m );
		}
	}
}

/*
====================
DrawMap
====================
*/
static void DrawMap( idPlayer *player ) {
	if ( mapBuiltFor.Icmp( gameLocal.GetMapName() ) != 0 ) {
		BuildMap();
	}
	if ( gameLocal.realClientTime - mapMarkersTime > 1000 ) {
		UpdateMarkers( player );
	}

	float pxW, pxH;
	PixelScale( pxW, pxH );
	const idMaterial *white = WhiteMaterial();

	// the PDA is drawn 4:3 in the middle of a wide screen
	// (r_scaleMenusTo43), while this overlay uses the whole 640x480 virtual screen: keep the map
	// inside the PDA's area, below its top bar where the MAP button is.
	float areaW = 640.0f;
	if ( cvarSystem->GetCVarBool( "r_scaleMenusTo43" ) ) {
		const float aspect = (float)Max( 1, renderSystem->GetScreenWidth() ) / (float)Max( 1, renderSystem->GetScreenHeight() );
		if ( aspect > 4.0f / 3.0f ) {
			areaW = 640.0f * ( 4.0f / 3.0f ) / aspect;
		}
	}
	const float areaX0 = 320.0f - areaW * 0.5f + areaW * ( 8.0f / 640.0f );
	const float areaX1 = 320.0f + areaW * 0.5f - areaW * ( 8.0f / 640.0f );
	const float areaY0 = 30.0f, areaY1 = 472.0f;
	hudTris.SetClip( areaX0, areaY0, areaX1, areaY1 );

	// background
	renderSystem->SetColor4( 0.0f, 0.03f, 0.09f, g_mapOpacity.GetFloat() );	// blue PDA theme
	renderSystem->DrawStretchPic( areaX0, areaY0, areaX1 - areaX0, areaY1 - areaY0, 0, 0, 1, 1, white );
	renderSystem->SetColor4( 1, 1, 1, 1 );

	const idVec3 origin = player->GetPhysics()->GetOrigin();
	const float feet = origin.z;
	// world units to virtual units: g_mapZoom world units across the screen height
	const float worldToPx = renderSystem->GetScreenHeight() / ( g_mapZoom.GetFloat() / mapZoomFactor );
	const idVec2 center( ( areaX0 + areaX1 ) * 0.5f, ( areaY0 + areaY1 ) * 0.5f );
	// north up: world +y is up on the screen, world +x to the right
	#define MAP_POINT( v ) idVec2( center.x + ( (v).x - origin.x ) * worldToPx / pxW, center.y - ( (v).y - origin.y ) * worldToPx / pxH )

	// floors: the player's floor bright, the ones above and below faint, far away ones hidden
	// faint floors first, then the bright ones, one colour each
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( int i = 0; i < mapPolys.Num(); i++ ) {
			const mapPoly_t &poly = mapPolys[i];
			const float dz = poly.z - feet;
			float alpha;
			if ( dz > -96.0f && dz < 128.0f ) {
				alpha = 0.55f;
			} else if ( dz > -600.0f && dz < 600.0f ) {
				alpha = 0.12f;
			} else {
				continue;
			}
			if ( ( alpha > 0.3f ) != ( pass == 1 ) ) {
				continue;
			}
			const idVec4 color( 0.08f, 0.26f, 0.58f, alpha );	// blue PDA theme
			// only floors on screen are sent; a whole level
			// at once (delta1: ~40k verts) overflowed the renderer's 1 MB frame memory blocks.
			idBounds screenBounds;
			screenBounds.Clear();
			for ( int v = 0; v < poly.numVerts; v++ ) {
				const idVec2 sp = MAP_POINT( mapVerts[ poly.firstVert + v ] );
				screenBounds.AddPoint( idVec3( sp.x, sp.y, 0.0f ) );
			}
			if ( screenBounds[1].x < areaX0 || screenBounds[0].x > areaX1 || screenBounds[1].y < areaY0 || screenBounds[0].y > areaY1 ) {
				continue;
			}
			const idVec2 p0 = MAP_POINT( mapVerts[ poly.firstVert ] );
			for ( int v = 1; v + 1 < poly.numVerts; v++ ) {
				hudTris.Tri( p0, MAP_POINT( mapVerts[ poly.firstVert + v ] ), MAP_POINT( mapVerts[ poly.firstVert + v + 1 ] ), color );
			}
		}
	}
	hudTris.Flush();

	// outlines
	const float lineWidth = Max( 1.0f, renderSystem->GetScreenHeight() / 720.0f );
	for ( int pass = 0; pass < 2; pass++ ) {	// faint outlines first
		for ( int i = 0; i < mapWalls.Num(); i++ ) {
			const mapEdge_t &w = mapWalls[i];
			const float dz = ( w.a.z + w.b.z ) * 0.5f - feet;
			float alpha;
			if ( dz > -96.0f && dz < 128.0f ) {
				alpha = 0.95f;
			} else if ( dz > -600.0f && dz < 600.0f ) {
				alpha = 0.2f;
			} else {
				continue;
			}
			if ( ( alpha > 0.5f ) != ( pass == 1 ) ) {
				continue;
			}
			// skip outlines that are entirely off screen.
			const idVec2 la = MAP_POINT( w.a ), lb = MAP_POINT( w.b );
			if ( ( la.x < areaX0 && lb.x < areaX0 ) || ( la.x > areaX1 && lb.x > areaX1 ) ||
				 ( la.y < areaY0 && lb.y < areaY0 ) || ( la.y > areaY1 && lb.y > areaY1 ) ) {
				continue;
			}
			hudTris.Line( la, lb, lineWidth, pxW, pxH, idVec4( 0.55f, 0.85f, 1.0f, alpha ) );	// blue PDA theme
		}
	}
	hudTris.Flush();

	// objective markers: diamonds, pinned to the screen edge when off screen
	idUserInterface *gui = OverlayGui();
	const float unit = renderSystem->GetScreenHeight() / 1080.0f;
	int labelNum = 0;
	idVec2 labelPos[8];
	for ( int i = 0; i < mapMarkers.Num(); i++ ) {
		const mapMarker_t &m = mapMarkers[i];
		idVec2 p = MAP_POINT( m.origin );
		p.x = idMath::ClampFloat( areaX0 + 12.0f, areaX1 - 12.0f, p.x );
		p.y = idMath::ClampFloat( areaY0 + 12.0f, areaY1 - 12.0f, p.y );
		const float r = 11.0f * unit;
		const idVec4 color = m.exit ? idVec4( 0.85f, 1.0f, 1.0f, 1.0f ) : idVec4( 1.0f, 0.82f, 0.2f, 1.0f );	// exit stands out on blue
		const float pulse = 0.75f + 0.25f * idMath::Sin( gameLocal.realClientTime * 0.006f );
		const idVec2 up( 0.0f, -r * pulse / pxH ), right( r * pulse / pxW, 0.0f );
		hudTris.Quad( p + up, p + right, p - up, p - right, color );
		// height hint: a small arrow when the marker is on another floor
		const float dz = m.origin.z - feet;
		if ( idMath::Fabs( dz ) > 128.0f ) {
			const float s = dz > 0.0f ? -1.0f : 1.0f;
			const idVec2 tip( p.x, p.y + s * 2.2f * r / pxH );
			hudTris.Tri( tip, idVec2( p.x - r * 0.6f / pxW, p.y + s * 1.4f * r / pxH ), idVec2( p.x + r * 0.6f / pxW, p.y + s * 1.4f * r / pxH ), color );
		}
		if ( labelNum < 8 ) {
			labelPos[labelNum] = p;
		}
		if ( gui && labelNum < 8 ) {
			gui->SetStateString( va( "mapLabel%d", labelNum ), m.label );
			gui->SetStateFloat( va( "mapLabel%dX", labelNum ), p.x + 10.0f );
			gui->SetStateFloat( va( "mapLabel%dY", labelNum ), p.y - 8.0f );
		}
		labelNum++;
	}
	hudTris.Flush();

	// the player: an arrow pointing where they look
	const float yaw = DEG2RAD( player->viewAngles.yaw );
	const idVec2 fwd( idMath::Cos( yaw ), -idMath::Sin( yaw ) );		// screen space, y down
	const idVec2 side( -fwd.y, fwd.x );
	const float size = 14.0f * unit;
	const idVec2 tip( center.x + fwd.x * size / pxW, center.y + fwd.y * size / pxH );
	const idVec2 left( center.x + ( -fwd.x * 0.7f + side.x * 0.6f ) * size / pxW, center.y + ( -fwd.y * 0.7f + side.y * 0.6f ) * size / pxH );
	const idVec2 rightPt( center.x + ( -fwd.x * 0.7f - side.x * 0.6f ) * size / pxW, center.y + ( -fwd.y * 0.7f - side.y * 0.6f ) * size / pxH );
	const idVec2 back( center.x - fwd.x * 0.35f * size / pxW, center.y - fwd.y * 0.35f * size / pxH );
	hudTris.Tri( tip, left, back, idVec4( 1.0f, 0.3f, 0.25f, 1.0f ) );
	hudTris.Tri( tip, back, rightPt, idVec4( 1.0f, 0.3f, 0.25f, 1.0f ) );
	hudTris.ClearClip();	// flushes the last batch
	#undef MAP_POINT

	if ( gui ) {
		for ( int i = Min( labelNum, 8 ); i < 8; i++ ) {
			gui->SetStateString( va( "mapLabel%d", i ), "" );
		}
		gui->SetStateBool( "mapOn", true );
		gui->SetStateString( "mapTitle", player->hud ? player->hud->State().GetString( "location" ) : "" );
	} else {
		// console font fallback without the d3remaster overlay gui
		for ( int i = 0; i < mapMarkers.Num() && i < 8; i++ ) {
			renderSystem->DrawSmallStringExt( idMath::FtoiFast( labelPos[i].x + 10.0f ), idMath::FtoiFast( labelPos[i].y - 8.0f ),
				mapMarkers[i].label, idVec4( 1, 1, 1, 1 ), true, declManager->FindMaterial( "textures/bigchars" ) );
		}
	}
}

// ---------------------------------------------------------------------------------------------
// drawing entry
// ---------------------------------------------------------------------------------------------

/*
====================
idRemasterHud::Draw
====================
*/
void idRemasterHud::Draw( idPlayer *player, bool pdaOpen ) {
	idUserInterface *gui = OverlayGui();
	if ( gui ) {
		gui->SetStateBool( "mapOn", false );
		gui->SetStateBool( "subtitleOn", false );
	}
	// the map is drawn over the PDA only and closes with it
	if ( !pdaOpen ) {
		mapOpen = false;
	} else if ( mapOpen && player != NULL ) {
		DrawMap( player );
	}
	DrawSubtitles();
	if ( !pdaOpen && !mapOpen ) {
		DrawHitmarker();
	}
	if ( gui && ( gui->State().GetBool( "mapOn" ) || gui->State().GetBool( "subtitleOn" ) ) ) {
		gui->Redraw( gameLocal.realClientTime );
	}
}

/*
====================
idRemasterHud::Clear
====================
*/
void idRemasterHud::Clear( void ) {
	activeTrack = NULL;
	mapOpen = false;
	mapBuiltFor.Clear();
	mapVerts.Clear();
	mapPolys.Clear();
	mapWalls.Clear();
	mapMarkers.Clear();
	hitTime = -100000;
	// the overlay gui belongs to the ui manager, which reloads guis between levels
	overlayGui = NULL;
	overlayGuiChecked = false;
}

// ---------------------------------------------------------------------------------------------
// gamepad aim assist
// ---------------------------------------------------------------------------------------------

/*
====================
idRemasterHud::AimAssist
====================
*/
void idRemasterHud::AimAssist( idPlayer *player, idAngles &viewAngles ) {
	const float strength = g_aimAssist.GetFloat();
	const bool stick = cvarSystem->GetCVarBool( "in_joyLookActive" );
	float slowdown = 1.0f;

	if ( strength > 0.0f && !gameLocal.isMultiplayer && player->health > 0 && stick ) {
		const idVec3 eye = player->GetEyePosition();
		const idVec3 forward = viewAngles.ToForward();
		idAI *best = NULL;
		idVec3 bestPoint;
		float bestScore = 0.0f;
		float bestRadius = 0.0f;
		for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
			if ( !ent->IsType( idAI::Type ) || ent->IsHidden() || ent->health <= 0 ) {
				continue;
			}
			idAI *ai = static_cast<idAI *>( ent );
			if ( ai->team == player->team || ai->fl.notarget ) {
				continue;
			}
			const idBounds &b = ai->GetPhysics()->GetAbsBounds();
			// a little above the middle: the chest of a standing monster
			idVec3 point = b.GetCenter();
			point.z += ( b[1].z - b[0].z ) * 0.15f;
			idVec3 dir = point - eye;
			const float dist = dir.Normalize();
			if ( dist < 32.0f || dist > 3000.0f ) {
				continue;
			}
			const float cosAngle = dir * forward;
			const float radius = idMath::ATan( ( b[1].x - b[0].x ) * 0.5f, dist );	// angular radius
			const float cone = Max( DEG2RAD( 6.0f ), radius * 2.0f );
			if ( cosAngle < idMath::Cos( cone ) ) {
				continue;
			}
			const float score = cosAngle - dist * 0.00002f;
			if ( score <= bestScore ) {
				continue;
			}
			trace_t tr;
			gameLocal.clip.TracePoint( tr, eye, point, MASK_SHOT_RENDERMODEL, player );
			if ( tr.fraction < 1.0f && gameLocal.GetTraceEntity( tr ) != ai ) {
				continue;
			}
			best = ai;
			bestPoint = point;
			bestScore = score;
			bestRadius = radius;
		}
		if ( best ) {
			idAngles want = ( bestPoint - eye ).ToAngles();
			want.Normalize180();
			idAngles delta = want - viewAngles;
			delta.Normalize180();
			delta.roll = 0.0f;
			const float error = idMath::Sqrt( delta.yaw * delta.yaw + delta.pitch * delta.pitch );
			// friction: slower turning while the crosshair is on or close to the target
			if ( error < RAD2DEG( bestRadius ) * 1.5f + 1.0f ) {
				slowdown = 1.0f - 0.45f * idMath::ClampFloat( 0.0f, 1.0f, strength );
			}
			// magnetism: a gentle pull, at most 6 degrees per second, that never overshoots
			const float step = Min( error, 6.0f * strength * MS2SEC( gameLocal.msec ) );
			if ( error > 0.01f ) {
				viewAngles.yaw += delta.yaw / error * step;
				viewAngles.pitch += delta.pitch / error * step;
			}
		}
	}
	if ( cvarSystem->GetCVarFloat( "in_aimAssistScale" ) != slowdown ) {
		cvarSystem->SetCVarFloat( "in_aimAssistScale", slowdown );
	}
}

// ---------------------------------------------------------------------------------------------
// gamepad rumble
// ---------------------------------------------------------------------------------------------

/*
====================
idRemasterHud::Rumble
====================
*/
void idRemasterHud::Rumble( float low, float high, int ms ) {
	if ( cvarSystem->GetCVarFloat( "joy_rumble" ) <= 0.0f || gameLocal.isMultiplayer ) {
		return;
	}
	cmdSystem->BufferCommandText( CMD_EXEC_APPEND, va( "in_rumble %.2f %.2f %d\n", low, high, ms ) );
}

/*
====================
idRemasterHud::WeaponRumble
====================
*/
void idRemasterHud::WeaponRumble( const char *weaponDefName, int numProjectiles ) {
	if ( weaponDefName == NULL ) {
		return;
	}
	// heavier guns shake harder; the shotgun's pellets count as one heavy shot
	float low = 0.25f, high = 0.35f;
	int ms = 90;
	if ( idStr::FindText( weaponDefName, "shotgun", false ) >= 0 ) {
		low = 0.85f; high = 0.6f; ms = 180;
	} else if ( idStr::FindText( weaponDefName, "pistol", false ) >= 0 ) {
		low = 0.2f; high = 0.45f; ms = 70;
	} else if ( idStr::FindText( weaponDefName, "machinegun", false ) >= 0 ) {
		low = 0.25f; high = 0.4f; ms = 60;
	} else if ( idStr::FindText( weaponDefName, "chaingun", false ) >= 0 ) {
		low = 0.45f; high = 0.5f; ms = 60;
	} else if ( idStr::FindText( weaponDefName, "rocket", false ) >= 0 ) {
		low = 0.8f; high = 0.3f; ms = 220;
	} else if ( idStr::FindText( weaponDefName, "bfg", false ) >= 0 ) {
		low = 1.0f; high = 0.8f; ms = 400;
	} else if ( idStr::FindText( weaponDefName, "plasma", false ) >= 0 ) {
		low = 0.2f; high = 0.5f; ms = 60;
	} else if ( idStr::FindText( weaponDefName, "fists", false ) >= 0 || idStr::FindText( weaponDefName, "chainsaw", false ) >= 0
				|| idStr::FindText( weaponDefName, "flashlight", false ) >= 0 ) {
		low = 0.3f; high = 0.2f; ms = 80;
	}
	Rumble( low, high, ms );
}

