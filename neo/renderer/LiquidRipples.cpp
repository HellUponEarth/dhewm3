/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

// Code Modification - Liquid Ripples (whole file) ////////////////////////////////////////////////
//
// The interactive water of r_liquidSim 1 only moves func_liquid models, and Doom 3's lava, slime
// and water are ordinary world brushes. This adds one world space ripple field around the viewer
// that every liquid surface shares:
//
//  - while the main view adds its surfaces, liquid surfaces (a postProcessOverlay material or the
//    "liquid" surface type) leave their bounds here;
//  - render entities that move through those bounds (the player's body, monsters, gibs, barrels,
//    projectiles) push the field down, faster and deeper things harder, so walking makes a wake
//    and a falling body splashes;
//  - a damped wave equation spreads the disturbance (fixed 60 Hz steps), and the field is uploaded
//    as _liquidRipples (RG = slope, B = height) with its world to texture mapping in vertex
//    program env[PP_LIQUID_RIPPLES], for overlay programs such as the d3remaster liquid.
//
// It runs only with r_liquidSim 1 (the interactive water switch) and r_liquidRipples 1, in the
// main view of a map. Everything is renderer side: no game code, savegame or network change.
// Cost: 2 x 256 x 256 floats, up to 4 solver steps and one 256 KB texture upload per frame,
// only while the main view has a liquid surface in it.

#include "sys/platform.h"

#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Model_local.h"

idCVar r_liquidRipples( "r_liquidRipples", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"with r_liquidSim 1, entities moving through lava, slime and water make ripples that liquid overlay "
	"materials (_liquidRipples) show. 0 = the field stays flat" );
idCVar r_liquidRippleCell( "r_liquidRippleCell", "6", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"size of one ripple cell in world units (the field is 256 cells wide around the viewer)", 2.0f, 32.0f );
idCVar r_liquidRippleSpeed( "r_liquidRippleSpeed", "140", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"ripple wave speed in world units per second" );
idCVar r_liquidRippleDamping( "r_liquidRippleDamping", "1.2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"how fast ripples die down, per second" );
idCVar r_liquidRippleStrength( "r_liquidRippleStrength", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_FLOAT,
	"how hard moving entities push the liquid" );

static const int	LR_SIZE = 256;
static const int	LR_BORDER = 8;			// cells faded out towards the edge of the field
static const int	LR_MAX_RECTS = 256;
static const int	LR_MAX_DISTURBERS = 32;
static const float	LR_STEP = 1.0f / 60.0f;
static const int	LR_MAX_STEPS = 4;

typedef struct {
	idBounds	bounds;					// world bounds of a liquid surface of the main view
} liquidRect_t;

typedef struct {
	idVec3		center;
	float		bottom;
	int			stamp;					// update count when it was stored
} liquidTrack_t;

static struct {
	float					height[ LR_SIZE * LR_SIZE ];
	float					velocity[ LR_SIZE * LR_SIZE ];
	byte					texels[ LR_SIZE * LR_SIZE * 4 ];
	int						originX, originY;	// world cell index of the field's corner
	float					cell;
	const idRenderWorld *	world;
	int						lastTime;			// renderView.time of the last update
	float					stepRemainder;
	int						updates;
	int						frameCount;
	bool					active;				// field has data
	bool					flatUploaded;
	liquidRect_t			rects[ LR_MAX_RECTS ];
	int						numRects;
	int						rectsView;			// tr.viewCount the rects belong to
	idList<liquidTrack_t>	tracks;				// by entityDef index
	const idRenderWorld *	previewWorld;		// Code Modification - Studio Editor: editor world that may run the field
	float					env[4];				// world xy -> texture uv: scale x, scale y, offset x, offset y
} lr;

/*
====================
R_LiquidRipplesImage

Flat field: no slope, rest height.
====================
*/
void R_LiquidRipplesImage( idImage *image ) {
	byte data[2][2][4];
	for ( int i = 0; i < 4; i++ ) {
		data[0][i][0] = 128;
		data[0][i][1] = 128;
		data[0][i][2] = 128;
		data[0][i][3] = 255;
	}
	image->GenerateImage( (byte *)data, 2, 2, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

static void LR_Clear( void ) {
	memset( lr.height, 0, sizeof( lr.height ) );
	memset( lr.velocity, 0, sizeof( lr.velocity ) );
	lr.active = false;
	lr.stepRemainder = 0.0f;
	lr.tracks.Clear();
}

static void LR_UploadFlat( void ) {
	idImage *image = globalImages->liquidRipplesImage;
	if ( !image ) {
		return;
	}
	if ( !lr.flatUploaded || lr.active ) {
		R_LiquidRipplesImage( image );
		lr.flatUploaded = true;
	}
	lr.active = false;
	lr.env[0] = lr.env[1] = 0.0f;
	lr.env[2] = lr.env[3] = 0.5f;
}

/*
====================
R_LiquidRipples_NoteSurface

Front end, R_AddAmbientDrawsurfs: a liquid surface of the view being built.
====================
*/
void R_LiquidRipples_NoteSurface( const srfTriangles_t *tri, const viewEntity_t *vEntity ) {
	if ( !tr.viewDef || tr.viewDef->isSubview || !vEntity || !vEntity->entityDef ) {
		return;
	}
	if ( lr.rectsView != tr.viewCount ) {
		lr.rectsView = tr.viewCount;
		lr.numRects = 0;
	}
	if ( lr.numRects >= LR_MAX_RECTS ) {
		return;
	}
	const renderEntity_t &parms = vEntity->entityDef->parms;
	idBounds b;
	b.FromTransformedBounds( tri->bounds, parms.origin, parms.axis );
	// walls of liquid (falls, tanks seen from the side) have no surface to walk through
	const idVec3 size = b[1] - b[0];
	if ( size.z > 64.0f || size.z > Max( size.x, size.y ) ) {
		return;
	}
	lr.rects[ lr.numRects++ ].bounds = b;
}

/*
====================
LR_Recenter

Keeps the field centred on the viewer, moving the data in whole cells.
====================
*/
static void LR_Recenter( const idVec3 &viewOrg ) {
	const int ox = idMath::FtoiFast( floorf( viewOrg.x / lr.cell ) ) - LR_SIZE / 2;
	const int oy = idMath::FtoiFast( floorf( viewOrg.y / lr.cell ) ) - LR_SIZE / 2;
	const int dx = ox - lr.originX;
	const int dy = oy - lr.originY;
	if ( dx == 0 && dy == 0 ) {
		return;
	}
	lr.originX = ox;
	lr.originY = oy;
	if ( abs( dx ) >= LR_SIZE || abs( dy ) >= LR_SIZE ) {
		memset( lr.height, 0, sizeof( lr.height ) );
		memset( lr.velocity, 0, sizeof( lr.velocity ) );
		return;
	}
	static float tmpH[ LR_SIZE * LR_SIZE ];
	static float tmpV[ LR_SIZE * LR_SIZE ];
	for ( int y = 0; y < LR_SIZE; y++ ) {
		const int sy = y + dy;
		for ( int x = 0; x < LR_SIZE; x++ ) {
			const int sx = x + dx;
			const int d = y * LR_SIZE + x;
			if ( sx < 0 || sy < 0 || sx >= LR_SIZE || sy >= LR_SIZE ) {
				tmpH[d] = tmpV[d] = 0.0f;
			} else {
				tmpH[d] = lr.height[ sy * LR_SIZE + sx ];
				tmpV[d] = lr.velocity[ sy * LR_SIZE + sx ];
			}
		}
	}
	memcpy( lr.height, tmpH, sizeof( lr.height ) );
	memcpy( lr.velocity, tmpV, sizeof( lr.velocity ) );
}

/*
====================
LR_Disturb

Pushes the velocity down in a smooth disc around a world position.
====================
*/
static void LR_Disturb( float wx, float wy, float radius, float amount ) {
	const float cx = wx / lr.cell - lr.originX - 0.5f;
	const float cy = wy / lr.cell - lr.originY - 0.5f;
	const float r = Max( radius / lr.cell, 1.0f );
	const int x0 = Max( idMath::FtoiFast( cx - r ), LR_BORDER );
	const int x1 = Min( idMath::FtoiFast( cx + r ) + 1, LR_SIZE - 1 - LR_BORDER );
	const int y0 = Max( idMath::FtoiFast( cy - r ), LR_BORDER );
	const int y1 = Min( idMath::FtoiFast( cy + r ) + 1, LR_SIZE - 1 - LR_BORDER );
	for ( int y = y0; y <= y1; y++ ) {
		for ( int x = x0; x <= x1; x++ ) {
			const float dx = x - cx;
			const float dy = y - cy;
			const float d = idMath::Sqrt( dx * dx + dy * dy ) / r;
			if ( d >= 1.0f ) {
				continue;
			}
			const float falloff = 0.5f + 0.5f * idMath::Cos( d * idMath::PI );
			lr.velocity[ y * LR_SIZE + x ] -= amount * falloff;
		}
	}
}

/*
====================
LR_FindDisturbers

Moving render entities that reach into a liquid surface of this view.
====================
*/
static void LR_FindDisturbers( const idRenderWorldLocal *world, float dt ) {
	int count = 0;
	lr.tracks.AssureSize( world->entityDefs.Num(), liquidTrack_t() );
	for ( int i = 0; i < world->entityDefs.Num() && count < LR_MAX_DISTURBERS; i++ ) {
		const idRenderEntityLocal *def = world->entityDefs[i];
		if ( !def || !def->parms.hModel ) {
			continue;
		}
		const idRenderModel *model = def->parms.hModel;
		// world areas, sprites, beams, particles, view weapons and the liquids themselves don't push water
		if ( model->Name()[0] == '_' || def->parms.weaponDepthHack || model->IsStaticWorldModel()
			|| dynamic_cast<const idRenderModelPrt *>( model ) || dynamic_cast<const idRenderModelLiquid *>( model ) ) {
			continue;
		}
		idBounds gb;
		gb.FromTransformedBounds( def->referenceBounds, def->parms.origin, def->parms.axis );
		const idVec3 center = gb.GetCenter();

		liquidTrack_t &track = lr.tracks[i];
		const bool tracked = ( lr.updates > 0 && track.stamp == lr.updates );
		const idVec3 prevCenter = track.center;
		const float prevBottom = track.bottom;
		track.center = center;
		track.bottom = gb[0].z;
		track.stamp = lr.updates + 1;
		if ( !tracked ) {
			continue;	// needs one earlier position to know how it moves
		}

		for ( int r = 0; r < lr.numRects; r++ ) {
			const idBounds &lb = lr.rects[r].bounds;
			if ( gb[1].x < lb[0].x || gb[0].x > lb[1].x || gb[1].y < lb[0].y || gb[0].y > lb[1].y ) {
				continue;
			}
			const float surfaceZ = lb[1].z;
			if ( gb[0].z > surfaceZ + 2.0f || gb[1].z < lb[0].z - 4.0f ) {
				continue;
			}
			const idVec3 move = center - prevCenter;
			const float speedXY = idMath::Sqrt( move.x * move.x + move.y * move.y ) / dt;
			const float speedZ = idMath::Fabs( move.z ) / dt;
			// crossing the surface from above is a splash
			const float splash = ( prevBottom > surfaceZ && gb[0].z <= surfaceZ + 2.0f ) ? 1.0f : 0.0f;
			float amount = ( Min( speedXY, 400.0f ) * 0.02f + Min( speedZ, 600.0f ) * 0.04f + splash * 12.0f )
				* r_liquidRippleStrength.GetFloat();
			if ( amount <= 0.05f ) {
				break;
			}
			const idVec3 size = gb[1] - gb[0];
			const float radius = idMath::ClampFloat( 8.0f, 64.0f, 0.5f * Max( size.x, size.y ) );
			LR_Disturb( center.x, center.y, radius, Min( amount, 40.0f ) * dt * 60.0f );
			count++;
			break;
		}
	}
}

/*
====================
LR_Step

Damped wave equation, borders held at rest.
====================
*/
static void LR_Step( float dt ) {
	// stay within the stability limit of the explicit scheme if the cells are made small
	const float speed = Min( r_liquidRippleSpeed.GetFloat(), 0.6f * lr.cell / dt );
	const float k = speed * speed / ( lr.cell * lr.cell ) * dt;
	const float damp = Max( 0.0f, 1.0f - r_liquidRippleDamping.GetFloat() * dt );
	for ( int y = 1; y < LR_SIZE - 1; y++ ) {
		float *h = lr.height + y * LR_SIZE;
		float *v = lr.velocity + y * LR_SIZE;
		for ( int x = 1; x < LR_SIZE - 1; x++ ) {
			const float lap = h[x - 1] + h[x + 1] + h[x - LR_SIZE] + h[x + LR_SIZE] - 4.0f * h[x];
			v[x] = ( v[x] + k * lap ) * damp;
		}
	}
	for ( int y = 1; y < LR_SIZE - 1; y++ ) {
		float *h = lr.height + y * LR_SIZE;
		const float *v = lr.velocity + y * LR_SIZE;
		const float fy = Min( y, LR_SIZE - 1 - y ) < LR_BORDER ? (float)Min( y, LR_SIZE - 1 - y ) / LR_BORDER : 1.0f;
		for ( int x = 1; x < LR_SIZE - 1; x++ ) {
			const int ex = Min( x, LR_SIZE - 1 - x );
			const float fade = ( ex < LR_BORDER ) ? fy * ex / LR_BORDER : fy;
			h[x] = ( h[x] + v[x] * dt ) * ( fade < 1.0f ? fade : 1.0f );
		}
	}
}

static void LR_Upload( void ) {
	idImage *image = globalImages->liquidRipplesImage;
	if ( !image ) {
		return;
	}
	const float slopeScale = 127.0f;
	const float heightScale = 16.0f;	// texels per world unit of height
	for ( int y = 0; y < LR_SIZE; y++ ) {
		for ( int x = 0; x < LR_SIZE; x++ ) {
			const int i = y * LR_SIZE + x;
			const float hl = lr.height[ x > 0 ? i - 1 : i ];
			const float hr = lr.height[ x < LR_SIZE - 1 ? i + 1 : i ];
			const float hd = lr.height[ y > 0 ? i - LR_SIZE : i ];
			const float hu = lr.height[ y < LR_SIZE - 1 ? i + LR_SIZE : i ];
			const float gx = ( hr - hl ) / ( 2.0f * lr.cell );
			const float gy = ( hu - hd ) / ( 2.0f * lr.cell );
			byte *out = lr.texels + i * 4;
			out[0] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 128.0f + gx * slopeScale ) );
			out[1] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 128.0f + gy * slopeScale ) );
			out[2] = (byte)idMath::ClampInt( 0, 255, idMath::FtoiFast( 128.0f + lr.height[i] * heightScale ) );
			out[3] = 255;
		}
	}
	if ( image->texnum == idImage::TEXTURE_NOT_LOADED || image->uploadWidth != LR_SIZE || image->uploadHeight != LR_SIZE ) {
		image->GenerateImage( lr.texels, LR_SIZE, LR_SIZE, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
	} else {
		image->Bind();
		qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, LR_SIZE, LR_SIZE, GL_RGBA, GL_UNSIGNED_BYTE, lr.texels );
	}
	lr.flatUploaded = false;

	const float scale = 1.0f / ( LR_SIZE * lr.cell );
	lr.env[0] = scale;
	lr.env[1] = scale;
	lr.env[2] = -lr.originX * lr.cell * scale;
	lr.env[3] = -lr.originY * lr.cell * scale;
}

/*
====================
R_LiquidRipples_Update

Front end, R_RenderView after the surfaces are added: once per frame, in the main view.
====================
*/
void R_LiquidRipples_Update( viewDef_t *viewDef ) {
	if ( !viewDef || viewDef->isSubview || !viewDef->renderWorld ) {
		return;
	}
	const idRenderWorldLocal *world = static_cast<const idRenderWorldLocal *>( viewDef->renderWorld );
	// Code Modification - Studio Editor: the editor's liquid preview runs the field in its own world
	// (no map name) and without the interactive water switch.
	const bool preview = ( lr.previewWorld != NULL && viewDef->renderWorld == lr.previewWorld );
	if ( ( world->mapName.Length() == 0 && !preview ) || lr.frameCount == tr.frameCount ) {
		return;	// gui worlds, and one update per frame from the first map view (the player's)
	}
	lr.frameCount = tr.frameCount;

	if ( ( !preview && cvarSystem->GetCVarInteger( "r_liquidSim" ) != 1 ) || !r_liquidRipples.GetBool() ) {
	// End of Code Modification - Studio Editor
		LR_UploadFlat();
		return;
	}

	const int time = viewDef->renderView.time;
	const float cell = r_liquidRippleCell.GetFloat();
	if ( lr.world != world || time < lr.lastTime || time - lr.lastTime > 1000 || cell != lr.cell ) {
		// new map, loaded game, long pause or other cell size: start calm
		LR_Clear();
		lr.world = world;
		lr.cell = cell;
		lr.originX = idMath::FtoiFast( floorf( viewDef->renderView.vieworg.x / cell ) ) - LR_SIZE / 2;
		lr.originY = idMath::FtoiFast( floorf( viewDef->renderView.vieworg.y / cell ) ) - LR_SIZE / 2;
		lr.lastTime = time;
	}
	const float dt = ( time - lr.lastTime ) * 0.001f;
	lr.lastTime = time;

	const bool haveLiquid = ( lr.rectsView == tr.viewCount && lr.numRects > 0 );
	if ( !haveLiquid && !lr.active ) {
		LR_UploadFlat();
		return;	// no liquid in sight and nothing moving: no work at all
	}
	if ( dt <= 0.0f ) {
		return;	// paused: keep the field as it is
	}

	LR_Recenter( viewDef->renderView.vieworg );
	if ( haveLiquid ) {
		LR_FindDisturbers( world, dt );
	}
	lr.updates++;

	lr.stepRemainder += dt;
	int steps = 0;
	while ( lr.stepRemainder >= LR_STEP && steps < LR_MAX_STEPS ) {
		LR_Step( LR_STEP );
		lr.stepRemainder -= LR_STEP;
		steps++;
	}
	if ( steps == LR_MAX_STEPS ) {
		lr.stepRemainder = 0.0f;	// slow frames: drop time rather than spiral
	}
	lr.active = true;
	LR_Upload();
}

// Code Modification - Studio Editor
/*
====================
R_LiquidRipples_SetPreviewWorld / R_LiquidRipples_Splash

The level editor's liquid preview: its world runs the field like a map's main view, and clicks on a
liquid push it down like a falling body would.
====================
*/
void R_LiquidRipples_SetPreviewWorld( const idRenderWorld *world ) {
	lr.previewWorld = world;
}

void R_LiquidRipples_Splash( const idVec3 &pos, float radius, float amount ) {
	if ( lr.cell <= 0.0f || lr.world == NULL ) {
		return;	// the field hasn't run yet: nothing to disturb
	}
	LR_Disturb( pos.x, pos.y, idMath::ClampFloat( 4.0f, 128.0f, radius ), idMath::ClampFloat( 0.0f, 400.0f, amount ) );
	lr.active = true;
}
// End of Code Modification - Studio Editor

// Code Modification - Vulkan Renderer Stage 12: RB_LiquidRipples_SetProgramEnv set the ARB program
// environment of the deleted GL back end; the world to texture mapping stays in lr.env

// Code Modification - Remaster Glass (Vulkan): the mapping for remaster_liquid.frag
void R_LiquidRipples_GetMapping( float out[4] ) {
	if ( lr.env[0] == 0.0f && lr.env[2] == 0.0f ) {
		// never updated: any point reads the middle of the flat image
		out[0] = out[1] = 0.0f;
		out[2] = out[3] = 0.5f;
		return;
	}
	for ( int i = 0; i < 4; i++ ) {
		out[i] = lr.env[i];
	}
}
// End of Code Modification - Remaster Glass (Vulkan)
// End of Code Modification - Liquid Ripples /////////////////////////////////////////////////////
