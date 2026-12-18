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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Model_local.h"
// Code Modification - Shallow Water Simulation: Disturber encoding shared with the game code.
#include "renderer/LiquidInteraction.h"
// End of Code Modification - Shallow Water Simulation

#define LIQUID_MAX_SKIP_FRAMES	5
#define LIQUID_MAX_TYPES		3

// Code Modification - Shallow Water Simulation: Runtime switch between the original id solver and
// the shallow water height field solver. 0 keeps the original code path and its cost unchanged.
static idCVar r_liquidSim( "r_liquidSim", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"liquid model (.liquid) simulation: 0 = original id solver, 1 = shallow water height field solver with entity interaction and an optional height field image", 0, 1 );
static idCVar r_liquidSimImage( "r_liquidSimImage", "1", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_BOOL,
	"with r_liquidSim 1, update the 2D height field image of liquid models that declare a heightfield_image" );

// minimum half height of the culling bounds of a shallow water surface; disturbers can push
// the surface much further than the random drops of the original solver
static const float LIQUID_SW_MIN_AMPLITUDE = 32.0f;

/*
====================
R_LiquidHeightFieldImage

Placeholder contents of a liquid height field image until the first simulation step
uploads real data, and after a vid_restart / reloadImages: a flat normal at rest height.
Uses the same red/alpha layout as the engine's normal maps (see R_FlatNormalImage).
====================
*/
static void R_LiquidHeightFieldImage( idImage *image ) {
	byte	data[2][2][4];
	int		red = ( globalImages->image_useNormalCompression.GetInteger() == 1 ) ? 0 : 3;
	int		alpha = ( red == 0 ) ? 3 : 0;

	for ( int i = 0; i < 4; i++ ) {
		data[0][i][red] = 128;
		data[0][i][1] = 128;
		data[0][i][2] = 255;
		data[0][i][alpha] = ( red == 0 ) ? 255 : 128;	// rest height when the free channel holds the height
	}
	image->GenerateImage( (byte *)data, 2, 2, TF_LINEAR, false, TR_REPEAT, TD_HIGH_QUALITY );
}
// End of Code Modification - Shallow Water Simulation

/*
====================
idRenderModelLiquid::idRenderModelLiquid
====================
*/
idRenderModelLiquid::idRenderModelLiquid() {
	verts_x		= 32;
	verts_y		= 32;
	scale_x		= 256.0f;
	scale_y		= 256.0f;
	liquid_type = 0;
	density		= 0.97f;
	drop_height = 4;
	drop_radius = 4;
	drop_delay	= 1000;
	shader		= declManager->FindMaterial( NULL );
	update_tics	= 33;  // ~30 hz
	time		= 0;
	seed		= 0;

	random.SetSeed( 0 );

	// Code Modification - Shallow Water Simulation: Defaults of the height field solver parameters.
	swActive			= false;
	swWaveSpeed			= 200.0f;
	swDamping			= 0.6f;
	swDisturbStrength	= 30.0f;
	swFlatMesh			= false;
	swDisturberFrame	= 0;
	swNumDisturbers		= 0;
	heightImageSize		= 64;
	heightImage			= NULL;
	heightImageDirty	= false;
	// End of Code Modification - Shallow Water Simulation
}

/*
====================
idRenderModelLiquid::GenerateSurface
====================
*/
modelSurface_t idRenderModelLiquid::GenerateSurface( float lerp ) {
	srfTriangles_t	*tri;
	int				i, base;
	idDrawVert		*vert;
	modelSurface_t	surf;
	float			inv_lerp;

	inv_lerp = 1.0f - lerp;
	vert = verts.Ptr();
	for( i = 0; i < verts.Num(); i++, vert++ ) {
		vert->xyz.z = page1[ i ] * lerp + page2[ i ] * inv_lerp;
	}

	tr.pc.c_deformedSurfaces++;
	tr.pc.c_deformedVerts += deformInfo->numOutputVerts;
	tr.pc.c_deformedIndexes += deformInfo->numIndexes;

	tri = R_AllocStaticTriSurf();

	// note that some of the data is references, and should not be freed
	tri->deformedSurface = true;

	tri->numIndexes = deformInfo->numIndexes;
	tri->indexes = deformInfo->indexes;
	tri->silIndexes = deformInfo->silIndexes;
	tri->numMirroredVerts = deformInfo->numMirroredVerts;
	tri->mirroredVerts = deformInfo->mirroredVerts;
	tri->numDupVerts = deformInfo->numDupVerts;
	tri->dupVerts = deformInfo->dupVerts;
	tri->numSilEdges = deformInfo->numSilEdges;
	tri->silEdges = deformInfo->silEdges;
	tri->dominantTris = deformInfo->dominantTris;

	tri->numVerts = deformInfo->numOutputVerts;
	R_AllocStaticTriSurfVerts( tri, tri->numVerts );
	SIMDProcessor->Memcpy( tri->verts, verts.Ptr(), deformInfo->numSourceVerts * sizeof(tri->verts[0]) );

	// replicate the mirror seam vertexes
	base = deformInfo->numOutputVerts - deformInfo->numMirroredVerts;
	for ( i = 0 ; i < deformInfo->numMirroredVerts ; i++ ) {
		tri->verts[base + i] = tri->verts[deformInfo->mirroredVerts[i]];
	}

	R_BoundTriSurf( tri );

	// If a surface is going to be have a lighting interaction generated, it will also have to call
	// R_DeriveTangents() to get normals, tangents, and face planes.  If it only
	// needs shadows generated, it will only have to generate face planes.  If it only
	// has ambient drawing, or is culled, no additional work will be necessary
	if ( !r_useDeferredTangents.GetBool() ) {
		// set face planes, vertex normals, tangents
		R_DeriveTangents( tri );
	}

	surf.geometry	= tri;
	surf.shader		= shader;

	return surf;
}

/*
====================
idRenderModelLiquid::WaterDrop
====================
*/
void idRenderModelLiquid::WaterDrop( int x, int y, float *page ) {
	int		cx, cy;
	int		left,top,right,bottom;
	int		square;
	int		radsquare = drop_radius * drop_radius;
	float	invlength = 1.0f / ( float )radsquare;
	float	dist;

	if ( x < 0 ) {
		x = 1 + drop_radius + random.RandomInt( verts_x - 2 * drop_radius - 1 );
	}
	if ( y < 0 ) {
		y = 1 + drop_radius + random.RandomInt( verts_y - 2 * drop_radius - 1 );
	}

	left=-drop_radius; right = drop_radius;
	top=-drop_radius; bottom = drop_radius;

	// Perform edge clipping...
	if ( x - drop_radius < 1 ) {
		left -= (x-drop_radius-1);
	}
	if ( y - drop_radius < 1 ) {
		top -= (y-drop_radius-1);
	}
	if ( x + drop_radius > verts_x - 1 ) {
		right -= (x+drop_radius-verts_x+1);
	}
	if ( y + drop_radius > verts_y - 1 ) {
		bottom-= (y+drop_radius-verts_y+1);
	}

	for ( cy = top; cy < bottom; cy++ ) {
		for ( cx = left; cx < right; cx++ ) {
			square = cy*cy + cx*cx;
			if ( square < radsquare ) {
				dist = idMath::Sqrt( (float)square * invlength );
				page[verts_x*(cy+y) + cx+x] += idMath::Cos16( dist * idMath::PI * 0.5f ) * drop_height;
			}
		}
	}
}

/*
====================
idRenderModelLiquid::IntersectBounds
====================
*/
void idRenderModelLiquid::IntersectBounds( const idBounds &bounds, float displacement ) {
	int		cx, cy;
	int		left,top,right,bottom;
	//float	up;
	float	down;
	float	*pos;

	left	= ( int )( bounds[ 0 ].x / scale_x );
	right	= ( int )( bounds[ 1 ].x / scale_x );
	top		= ( int )( bounds[ 0 ].y / scale_y );
	bottom	= ( int )( bounds[ 1 ].y / scale_y );
	down	= bounds[ 0 ].z;
	//up		= bounds[ 1 ].z;

	if ( ( right < 1 ) || ( left >= verts_x ) || ( bottom < 1 ) || ( top >= verts_x ) ) {
		return;
	}

	// Perform edge clipping...
	if ( left < 1 ) {
		left = 1;
	}
	if ( right >= verts_x ) {
		right = verts_x - 1;
	}
	if ( top < 1 ) {
		top = 1;
	}
	if ( bottom >= verts_y ) {
		bottom = verts_y - 1;
	}

	for ( cy = top; cy < bottom; cy++ ) {
		for ( cx = left; cx < right; cx++ ) {
			pos = &page1[ verts_x * cy + cx ];
			if ( *pos > down ) {//&& ( *pos < up ) ) {
				*pos = down;
			}
		}
	}
}

/*
====================
idRenderModelLiquid::Update
====================
*/
void idRenderModelLiquid::Update( void ) {
	int		x, y;
	float	*p2;
	float	*p1;
	float	value;

	time += update_tics;

	idSwap( page1, page2 );

	if ( time > nextDropTime ) {
		WaterDrop( -1, -1, page2 );
		nextDropTime = time + drop_delay;
	} else if ( time < nextDropTime - drop_delay ) {
		nextDropTime = time + drop_delay;
	}

	p1 = page1;
	p2 = page2;

	switch( liquid_type ) {
	case 0 :
		for ( y = 1; y < verts_y - 1; y++ ) {
			p2 += verts_x;
			p1 += verts_x;
			for ( x = 1; x < verts_x - 1; x++ ) {
				value =
					( p2[ x + verts_x ] +
					p2[ x - verts_x ] +
					p2[ x + 1 ] +
					p2[ x - 1 ] +
					p2[ x - verts_x - 1 ] +
					p2[ x - verts_x + 1 ] +
					p2[ x + verts_x - 1 ] +
					p2[ x + verts_x + 1 ] +
					p2[ x ] ) * ( 2.0f / 9.0f ) -
					p1[ x ];

				p1[ x ] = value * density;
			}
		}
		break;

	case 1 :
		for ( y = 1; y < verts_y - 1; y++ ) {
			p2 += verts_x;
			p1 += verts_x;
			for ( x = 1; x < verts_x - 1; x++ ) {
				value =
					( p2[ x + verts_x ] +
					p2[ x - verts_x ] +
					p2[ x + 1 ] +
					p2[ x - 1 ] +
					p2[ x - verts_x - 1 ] +
					p2[ x - verts_x + 1 ] +
					p2[ x + verts_x - 1 ] +
					p2[ x + verts_x + 1 ] ) * 0.25f -
					p1[ x ];

				p1[ x ] = value * density;
			}
		}
		break;

	case 2 :
		for ( y = 1; y < verts_y - 1; y++ ) {
			p2 += verts_x;
			p1 += verts_x;
			for ( x = 1; x < verts_x - 1; x++ ) {
				value =
					( p2[ x + verts_x ] +
					p2[ x - verts_x ] +
					p2[ x + 1 ] +
					p2[ x - 1 ] +
					p2[ x - verts_x - 1 ] +
					p2[ x - verts_x + 1 ] +
					p2[ x + verts_x - 1 ] +
					p2[ x + verts_x + 1 ] +
					p2[ x ] ) * ( 1.0f / 9.0f );

				p1[ x ] = value * density;
			}
		}
		break;
	}
}

/*
====================
idRenderModelLiquid::Reset
====================
*/
void idRenderModelLiquid::Reset() {
	int	i, x, y;

	if ( pages.Num() < 2 * verts_x * verts_y ) {
		return;
	}

	nextDropTime = 0;
	time = 0;
	random.SetSeed( seed );

	page1 = pages.Ptr();
	page2 = page1 + verts_x * verts_y;

	for ( i = 0, y = 0; y < verts_y; y++ ) {
		for ( x = 0; x < verts_x; x++, i++ ) {
			page1[ i ] = 0.0f;
			page2[ i ] = 0.0f;
			verts[ i ].xyz.z = 0.0f;
		}
	}

	// Code Modification - Shallow Water Simulation: A reset restarts the height field solver too.
	swActive = false;
	swNumDisturbers = 0;
	// End of Code Modification - Shallow Water Simulation
}

/*
====================
idRenderModelLiquid::InitFromFile
====================
*/
void idRenderModelLiquid::InitFromFile( const char *fileName ) {
	int				i, x, y;
	idToken			token;
	idParser		parser( LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
	idList<int>		tris;
	float			size_x, size_y;
	float			rate;
	// Code Modification - Shallow Water Simulation: The material is looked up after parsing, so that
	// a height field image declared in the same file exists before the material references it.
	idStr			shaderName;
	bool			hasShader = false;
	// End of Code Modification - Shallow Water Simulation

	name = fileName;

	if ( !parser.LoadFile( fileName ) ) {
		MakeDefaultModel();
		return;
	}

	size_x = scale_x * verts_x;
	size_y = scale_y * verts_y;

	while( parser.ReadToken( &token ) ) {
		if ( !token.Icmp( "seed" ) ) {
			seed = parser.ParseInt();
		} else if ( !token.Icmp( "size_x" ) ) {
			size_x = parser.ParseFloat();
		} else if ( !token.Icmp( "size_y" ) ) {
			size_y = parser.ParseFloat();
		} else if ( !token.Icmp( "verts_x" ) ) {
			verts_x = parser.ParseFloat();
			if ( verts_x < 2 ) {
				parser.Warning( "Invalid # of verts.  Using default model." );
				MakeDefaultModel();
				return;
			}
		} else if ( !token.Icmp( "verts_y" ) ) {
			verts_y = parser.ParseFloat();
			if ( verts_y < 2 ) {
				parser.Warning( "Invalid # of verts.  Using default model." );
				MakeDefaultModel();
				return;
			}
		} else if ( !token.Icmp( "liquid_type" ) ) {
			liquid_type = parser.ParseInt() - 1;
			if ( ( liquid_type < 0 ) || ( liquid_type >= LIQUID_MAX_TYPES ) ) {
				parser.Warning( "Invalid liquid_type.  Using default model." );
				MakeDefaultModel();
				return;
			}
		} else if ( !token.Icmp( "density" ) ) {
			density = parser.ParseFloat();
		} else if ( !token.Icmp( "drop_height" ) ) {
			drop_height = parser.ParseFloat();
		} else if ( !token.Icmp( "drop_radius" ) ) {
			drop_radius = parser.ParseInt();
		} else if ( !token.Icmp( "drop_delay" ) ) {
			drop_delay = SEC2MS( parser.ParseFloat() );
		} else if ( !token.Icmp( "shader" ) ) {
			parser.ReadToken( &token );
			// Code Modification - Shallow Water Simulation: Deferred until the end of the file, see above.
			shaderName = token;
			hasShader = true;
			// End of Code Modification - Shallow Water Simulation
		// Code Modification - Shallow Water Simulation: Parameters of the height field solver (r_liquidSim 1).
		} else if ( !token.Icmp( "wave_speed" ) ) {
			swWaveSpeed = parser.ParseFloat();
			if ( swWaveSpeed < 0.0f ) {
				swWaveSpeed = 0.0f;
			}
		} else if ( !token.Icmp( "damping" ) ) {
			swDamping = idMath::ClampFloat( 0.0f, 100.0f, parser.ParseFloat() );
		} else if ( !token.Icmp( "disturb_strength" ) ) {
			swDisturbStrength = idMath::ClampFloat( 0.0f, 1000.0f, parser.ParseFloat() );
		} else if ( !token.Icmp( "flat_mesh" ) ) {
			swFlatMesh = ( parser.ParseInt() != 0 );
		} else if ( !token.Icmp( "heightfield_image" ) ) {
			parser.ReadToken( &token );
			heightImageName = token;
			if ( heightImageName.Length() && heightImageName[0] != '_' ) {
				// only names starting with '_' are matched by name alone in ImageFromFile(),
				// whatever filter / repeat / depth the referencing material asks for
				parser.Warning( "heightfield_image '%s' must start with '_'.  Ignoring it.", heightImageName.c_str() );
				heightImageName.Clear();
			}
		} else if ( !token.Icmp( "heightfield_size" ) ) {
			heightImageSize = parser.ParseInt();
			if ( heightImageSize < 8 || heightImageSize > 1024 || ( heightImageSize & ( heightImageSize - 1 ) ) != 0 ) {
				parser.Warning( "heightfield_size must be a power of two between 8 and 1024.  Using 64." );
				heightImageSize = 64;
			}
		// End of Code Modification - Shallow Water Simulation
		} else if ( !token.Icmp( "update_rate" ) ) {
			rate = parser.ParseFloat();
			if ( ( rate <= 0.0f ) || ( rate > 60.0f ) ) {
				parser.Warning( "Invalid update_rate.  Must be between 0 and 60.  Using default model." );
				MakeDefaultModel();
				return;
			}
			update_tics = 1000 / rate;
		} else {
			parser.Warning( "Unknown parameter '%s'.  Using default model.", token.c_str() );
			MakeDefaultModel();
			return;
		}
	}

	scale_x = size_x / ( verts_x - 1 );
	scale_y = size_y / ( verts_y - 1 );

	// Code Modification - Shallow Water Simulation: Create the height field image before the material
	// is parsed, so a "bumpmap _myLiquidImage" stage in the material binds to this generated image.
	if ( heightImageName.Length() ) {
		heightImage = globalImages->ImageFromFunction( heightImageName, R_LiquidHeightFieldImage );
		heightImageData.SetNum( heightImageSize * heightImageSize * 4 );
	}
	if ( hasShader ) {
		shader = declManager->FindMaterial( shaderName );
	}
	// End of Code Modification - Shallow Water Simulation

	pages.SetNum( 2 * verts_x * verts_y );
	page1 = pages.Ptr();
	page2 = page1 + verts_x * verts_y;

	verts.SetNum( verts_x * verts_y );
	for ( i = 0, y = 0; y < verts_y; y++ ) {
		for ( x = 0; x < verts_x; x++, i++ ) {
			page1[ i ] = 0.0f;
			page2[ i ] = 0.0f;
			verts[ i ].Clear();
			verts[ i ].xyz.Set( x * scale_x, y * scale_y, 0.0f );
			verts[ i ].st.Set( (float) x / (float)( verts_x - 1 ), (float) -y / (float)( verts_y - 1 ) );
		}
	}

	tris.SetNum( ( verts_x - 1 ) * ( verts_y - 1 ) * 6 );
	for( i = 0, y = 0; y < verts_y - 1; y++ ) {
		for( x = 1; x < verts_x; x++, i += 6 ) {
			tris[ i + 0 ] = y * verts_x + x;
			tris[ i + 1 ] = y * verts_x + x - 1;
			tris[ i + 2 ] = ( y + 1 ) * verts_x + x - 1;

			tris[ i + 3 ] = ( y + 1 ) * verts_x + x - 1;
			tris[ i + 4 ] = ( y + 1 ) * verts_x + x;
			tris[ i + 5 ] = y * verts_x + x;
		}
	}

	// build the information that will be common to all animations of this mesh:
	// sil edge connectivity and normal / tangent generation information
	deformInfo = R_BuildDeformInfo( verts.Num(), verts.Ptr(), tris.Num(), tris.Ptr(), true );

	bounds.Clear();
	bounds.AddPoint( idVec3( 0.0f, 0.0f, drop_height * -10.0f ) );
	bounds.AddPoint( idVec3( ( verts_x - 1 ) * scale_x, ( verts_y - 1 ) * scale_y, drop_height * 10.0f ) );

	// set the timestamp for reloadmodels
	fileSystem->ReadFile( name, NULL, &timeStamp );

	Reset();
}

/*
====================
idRenderModelLiquid::InstantiateDynamicModel
====================
*/
idRenderModel *idRenderModelLiquid::InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel ) {
	idRenderModelStatic	*staticModel;
	int		frames;
	int		t;
	float	lerp;

	if ( cachedModel ) {
		delete cachedModel;
		cachedModel = NULL;
	}

	if ( !deformInfo ) {
		return NULL;
	}

	if ( !view ) {
		t = 0;
	} else {
		t = view->renderView.time;
	}

	// Code Modification - Shallow Water Simulation: Height field solver path, only with r_liquidSim 1.
	if ( r_liquidSim.GetInteger() == 1 ) {
		if ( !swActive ) {
			InitShallowWater();
		}

		if ( view ) {
			ReadDisturbers( ent );
		}

		frames = ( t - time ) / update_tics;
		if ( frames > LIQUID_MAX_SKIP_FRAMES ) {
			time += update_tics * ( frames - LIQUID_MAX_SKIP_FRAMES );
			frames = LIQUID_MAX_SKIP_FRAMES;
		} else if ( frames < 0 ) {
			// time went backwards (map restart, demo playback); restart from here
			time = t;
			frames = 0;
		}

		if ( frames > 0 ) {
			while ( frames > 0 ) {
				UpdateShallowWater();
				frames--;
			}
			// the disturbers were applied to every step of this frame, wait for fresh ones
			swNumDisturbers = 0;
		}

		if ( heightImageDirty && view && r_liquidSimImage.GetBool() ) {
			UpdateHeightFieldImage();
		}

		lerp = ( float )( t - time ) / ( float )update_tics;
		modelSurface_t swSurf = GenerateSurfaceFromHeights( swHeight.Ptr(), swPrevHeight.Ptr(), lerp, swFlatMesh );

		staticModel = new idRenderModelStatic;
		staticModel->AddSurface( swSurf );
		staticModel->bounds = swSurf.geometry->bounds;

		return staticModel;
	} else if ( swActive ) {
		// switched back to the original solver: restart it from a calm surface
		Reset();
		swActive = false;
	}
	// End of Code Modification - Shallow Water Simulation

	// update the liquid model
	frames = ( t - time ) / update_tics;
	if ( frames > LIQUID_MAX_SKIP_FRAMES ) {
		// don't let time accumalate when skipping frames
		time += update_tics * ( frames - LIQUID_MAX_SKIP_FRAMES );

		frames = LIQUID_MAX_SKIP_FRAMES;
	}

	while( frames > 0 ) {
		Update();
		frames--;
	}

	// create the surface
	lerp = ( float )( t - time ) / ( float )update_tics;
	modelSurface_t surf = GenerateSurface( lerp );

	staticModel = new idRenderModelStatic;
	staticModel->AddSurface( surf );
	staticModel->bounds = surf.geometry->bounds;

	return staticModel;
}

/*
====================
idRenderModelLiquid::IsDynamicModel
====================
*/
dynamicModel_t idRenderModelLiquid::IsDynamicModel() const {
	return DM_CONTINUOUS;
}

/*
====================
idRenderModelLiquid::Bounds
====================
*/
idBounds idRenderModelLiquid::Bounds(const struct renderEntity_s *ent) const {
	// Code Modification - Shallow Water Simulation: Disturbers can push the surface further than the
	// original random drops, so the culling bounds of the height field solver are taller.
	if ( r_liquidSim.GetInteger() == 1 ) {
		idBounds swBounds = bounds;
		float amplitude = Max( drop_height * 10.0f, LIQUID_SW_MIN_AMPLITUDE );
		swBounds[0].z = Min( swBounds[0].z, -amplitude );
		swBounds[1].z = Max( swBounds[1].z, amplitude );
		return swBounds;
	}
	// End of Code Modification - Shallow Water Simulation

	// FIXME: need to do this better
	return bounds;
}

// Code Modification - Shallow Water Simulation: Height field solver (r_liquidSim 1).
//
// Every grid vertex is a water column with a height and a vertical velocity. The heights follow
// the linearized shallow water (wave) equation, integrated with semi-implicit Euler:
//
//   v += c^2 * laplacian( h ) * dt,  v *= damping,  h += v * dt
//
// which is the height field approach commonly used for interactive water in games. Entities
// in the liquid (see idLiquid in the game code) push the columns under them down, which
// creates wakes behind moving entities. The heights are also written into an optional 2D
// height field image (normal in RGB/A, height in the free channel) that materials can bind,
// so a flat or low resolution mesh can still be lit with detailed ripples.

/*
====================
idRenderModelLiquid::InitShallowWater
====================
*/
void idRenderModelLiquid::InitShallowWater( void ) {
	int numVerts = verts_x * verts_y;

	swHeight.SetNum( numVerts );
	swPrevHeight.SetNum( numVerts );
	swVelocity.SetNum( numVerts );
	for ( int i = 0; i < numVerts; i++ ) {
		swHeight[i] = 0.0f;
		swPrevHeight[i] = 0.0f;
		swVelocity[i] = 0.0f;
	}

	swNumDisturbers = 0;
	swDisturberFrame = 0;
	nextDropTime = 0;
	random.SetSeed( seed );
	heightImageDirty = ( heightImage != NULL );
	swActive = true;
}

/*
====================
idRenderModelLiquid::ReadDisturbers

Collects the disturbers that the game code put into the entity's shader parms.
The model is shared by every entity that uses it, and an entity can be instantiated
several times per frame (subviews), so duplicates are skipped and the list is only
cleared once a simulation step consumed it.
====================
*/
void idRenderModelLiquid::ReadDisturbers( const struct renderEntity_s *ent ) {
	static const int posParms[ LIQUID_MAX_DISTURBERS ] = { SHADERPARM_LIQUID_POS0, SHADERPARM_LIQUID_POS1 };
	static const int shapeParms[ LIQUID_MAX_DISTURBERS ] = { SHADERPARM_LIQUID_SHAPE0, SHADERPARM_LIQUID_SHAPE1 };
	const int maxDisturbers = sizeof( swDisturbers ) / sizeof( swDisturbers[0] );

	if ( !ent ) {
		return;
	}

	for ( int i = 0; i < LIQUID_MAX_DISTURBERS; i++ ) {
		float u, v, radius, depth;

		if ( !Liquid_UnpackPosition( ent->shaderParms[ posParms[i] ], u, v ) ) {
			continue;
		}
		Liquid_UnpackShape( ent->shaderParms[ shapeParms[i] ], radius, depth );
		if ( radius <= 0.0f || depth <= 0.0f ) {
			continue;
		}

		liquidDisturber_t d;
		d.x = u * ( verts_x - 1 );
		d.y = v * ( verts_y - 1 );
		// the radius is relative to the size along x; cells may not be square
		d.radiusX = Max( radius * ( verts_x - 1 ), 1.0f );
		d.radiusY = Max( radius * ( verts_x - 1 ) * scale_x / scale_y, 1.0f );
		d.depth = depth;

		bool duplicate = false;
		for ( int j = 0; j < swNumDisturbers; j++ ) {
			const liquidDisturber_t &o = swDisturbers[j];
			if ( idMath::Fabs( o.x - d.x ) < 0.25f && idMath::Fabs( o.y - d.y ) < 0.25f && idMath::Fabs( o.radiusX - d.radiusX ) < 0.25f ) {
				duplicate = true;
				break;
			}
		}
		if ( !duplicate && swNumDisturbers < maxDisturbers ) {
			swDisturbers[ swNumDisturbers++ ] = d;
		}
	}
}

/*
====================
idRenderModelLiquid::ApplyDisturbers

Pulls the columns under each disturber towards a smooth depression of the disturber's depth.
Only columns above the target are pushed, so the water is displaced, never sucked up.
====================
*/
void idRenderModelLiquid::ApplyDisturbers( float dt ) {
	for ( int i = 0; i < swNumDisturbers; i++ ) {
		const liquidDisturber_t &d = swDisturbers[i];

		int x0 = Max( (int)idMath::Floor( d.x - d.radiusX ), 0 );
		int x1 = Min( (int)idMath::Ceil( d.x + d.radiusX ), verts_x - 1 );
		int y0 = Max( (int)idMath::Floor( d.y - d.radiusY ), 0 );
		int y1 = Min( (int)idMath::Ceil( d.y + d.radiusY ), verts_y - 1 );
		float invRadiusX = 1.0f / d.radiusX;
		float invRadiusY = 1.0f / d.radiusY;

		for ( int y = y0; y <= y1; y++ ) {
			for ( int x = x0; x <= x1; x++ ) {
				float dx = ( x - d.x ) * invRadiusX;
				float dy = ( y - d.y ) * invRadiusY;
				float distSqr = dx * dx + dy * dy;
				if ( distSqr >= 1.0f ) {
					continue;
				}
				// smooth cosine falloff from the center to the edge of the footprint
				float falloff = 0.5f + 0.5f * idMath::Cos16( idMath::Sqrt( distSqr ) * idMath::PI );
				float target = -d.depth * falloff;
				int index = y * verts_x + x;
				if ( swHeight[index] > target ) {
					swVelocity[index] -= ( swHeight[index] - target ) * swDisturbStrength * dt;
				}
			}
		}
	}
}

/*
====================
idRenderModelLiquid::UpdateShallowWater
====================
*/
void idRenderModelLiquid::UpdateShallowWater( void ) {
	int		x, y, index;
	float	dt, c, kx, ky, damp, sum, mean, amplitude;
	float	*h, *v;

	time += update_tics;
	dt = update_tics * 0.001f;

	memcpy( swPrevHeight.Ptr(), swHeight.Ptr(), swHeight.Num() * sizeof( float ) );

	h = swHeight.Ptr();
	v = swVelocity.Ptr();

	// the random drops of the original model still work, as "rain" on the surface
	if ( drop_height > 0.0f && drop_radius > 0 && verts_x > 2 * drop_radius + 2 && verts_y > 2 * drop_radius + 2 ) {
		if ( time > nextDropTime ) {
			WaterDrop( -1, -1, h );
			nextDropTime = time + drop_delay;
		} else if ( time < nextDropTime - drop_delay ) {
			nextDropTime = time + drop_delay;
		}
	}

	ApplyDisturbers( dt );

	// keep the explicit integration stable: c * dt * sqrt( 1/sx^2 + 1/sy^2 ) must stay below 1 (CFL)
	c = swWaveSpeed;
	float cflLimit = 0.9f / ( dt * idMath::Sqrt( 1.0f / ( scale_x * scale_x ) + 1.0f / ( scale_y * scale_y ) ) );
	if ( c > cflLimit ) {
		c = cflLimit;
	}
	kx = c * c / ( scale_x * scale_x ) * dt;
	ky = c * c / ( scale_y * scale_y ) * dt;

	// accelerate the columns; the borders reflect waves (missing neighbours mirror the column itself)
	for ( y = 0; y < verts_y; y++ ) {
		int ym = ( y > 0 ) ? -verts_x : 0;
		int yp = ( y < verts_y - 1 ) ? verts_x : 0;
		for ( x = 0; x < verts_x; x++ ) {
			index = y * verts_x + x;
			int xm = ( x > 0 ) ? -1 : 0;
			int xp = ( x < verts_x - 1 ) ? 1 : 0;
			float center = h[index];
			v[index] += ( h[index + xm] + h[index + xp] - 2.0f * center ) * kx +
						( h[index + ym] + h[index + yp] - 2.0f * center ) * ky;
		}
	}

	// damp and integrate the heights
	damp = 1.0f - swDamping * dt;
	if ( damp < 0.0f ) {
		damp = 0.0f;
	}
	sum = 0.0f;
	for ( index = 0; index < swHeight.Num(); index++ ) {
		v[index] *= damp;
		h[index] += v[index] * dt;
		sum += h[index];
	}

	// displacing columns and the drops change the total volume; remove the drift so the rest
	// level stays at z = 0, and keep the surface inside the culling bounds
	mean = sum / swHeight.Num();
	amplitude = Max( drop_height * 10.0f, LIQUID_SW_MIN_AMPLITUDE );
	for ( index = 0; index < swHeight.Num(); index++ ) {
		h[index] = idMath::ClampFloat( -amplitude, amplitude, h[index] - mean );
	}

	heightImageDirty = ( heightImage != NULL );
}

/*
====================
idRenderModelLiquid::SampleHeight

Bilinear sample of the current heights at grid coordinates, clamped to the grid.
====================
*/
float idRenderModelLiquid::SampleHeight( float fx, float fy ) const {
	fx = idMath::ClampFloat( 0.0f, (float)( verts_x - 1 ), fx );
	fy = idMath::ClampFloat( 0.0f, (float)( verts_y - 1 ), fy );

	int x0 = (int)fx;
	int y0 = (int)fy;
	int x1 = Min( x0 + 1, verts_x - 1 );
	int y1 = Min( y0 + 1, verts_y - 1 );
	float fracX = fx - x0;
	float fracY = fy - y0;

	float top = swHeight[y0 * verts_x + x0] * ( 1.0f - fracX ) + swHeight[y0 * verts_x + x1] * fracX;
	float bottom = swHeight[y1 * verts_x + x0] * ( 1.0f - fracX ) + swHeight[y1 * verts_x + x1] * fracX;
	return top * ( 1.0f - fracY ) + bottom * fracY;
}

/*
====================
idRenderModelLiquid::UpdateHeightFieldImage

Writes the height field into its 2D image: a tangent space normal map laid out like the
engine's own normal maps (x in alpha when the red/alpha swap for RXGB is active), with the
height in the otherwise unused red channel for materials and shaders that want it.

The upload happens here, in the front end, because dhewm3 runs the front end on the thread
that owns the GL context. If the front end is ever moved to a worker thread, this upload
must be deferred to the back end.
====================
*/
void idRenderModelLiquid::UpdateHeightFieldImage( void ) {
	if ( !heightImage || heightImageData.Num() != heightImageSize * heightImageSize * 4 ) {
		heightImageDirty = false;
		return;
	}

	int		red = ( globalImages->image_useNormalCompression.GetInteger() == 1 ) ? 0 : 3;
	int		freeChannel = ( red == 0 ) ? 3 : 0;
	float	amplitude = Max( drop_height * 10.0f, LIQUID_SW_MIN_AMPLITUDE );
	float	gridPerTexelX = (float)( verts_x - 1 ) / heightImageSize;
	float	gridPerTexelY = (float)( verts_y - 1 ) / heightImageSize;
	byte	*out = heightImageData.Ptr();

	for ( int ty = 0; ty < heightImageSize; ty++ ) {
		// the mesh maps t = -y / ( verts_y - 1 ), so with a repeating image texture row t maps to 1 - t on the grid
		float gy = ( 1.0f - ( ty + 0.5f ) / heightImageSize ) * ( verts_y - 1 );
		for ( int tx = 0; tx < heightImageSize; tx++, out += 4 ) {
			float gx = ( ( tx + 0.5f ) / heightImageSize ) * ( verts_x - 1 );

			float height = SampleHeight( gx, gy );
			float dhdx = ( SampleHeight( gx + gridPerTexelX, gy ) - SampleHeight( gx - gridPerTexelX, gy ) ) / ( 2.0f * gridPerTexelX * scale_x );
			float dhdy = ( SampleHeight( gx, gy + gridPerTexelY ) - SampleHeight( gx, gy - gridPerTexelY ) ) / ( 2.0f * gridPerTexelY * scale_y );

			// tangent space: s runs along +x, t runs along -y, the normal is +z
			idVec3 normal( -dhdx, dhdy, 1.0f );
			normal.Normalize();

			out[red]	= (byte)idMath::FtoiFast( ( normal.x * 0.5f + 0.5f ) * 255.0f );
			out[1]		= (byte)idMath::FtoiFast( ( normal.y * 0.5f + 0.5f ) * 255.0f );
			out[2]		= (byte)idMath::FtoiFast( ( normal.z * 0.5f + 0.5f ) * 255.0f );
			if ( freeChannel == 0 ) {
				out[freeChannel] = (byte)idMath::FtoiFast( idMath::ClampFloat( 0.0f, 1.0f, height / amplitude * 0.5f + 0.5f ) * 255.0f );
			} else {
				out[freeChannel] = 255;
			}
		}
	}

	if ( heightImage->texnum == idImage::TEXTURE_NOT_LOADED || heightImage->uploadWidth != heightImageSize || heightImage->uploadHeight != heightImageSize ) {
		// first upload, or the image was purged / reloaded (vid_restart): (re)create the texture
		heightImage->GenerateImage( heightImageData.Ptr(), heightImageSize, heightImageSize, TF_LINEAR, false, TR_REPEAT, TD_HIGH_QUALITY );
	} else {
		// same size: only replace the texels, no mip levels to rebuild with TF_LINEAR
		heightImage->Bind();
		qglTexSubImage2D( GL_TEXTURE_2D, 0, 0, 0, heightImageSize, heightImageSize, GL_RGBA, GL_UNSIGNED_BYTE, heightImageData.Ptr() );
	}

	heightImageDirty = false;
}

/*
====================
idRenderModelLiquid::GenerateSurfaceFromHeights

Same as GenerateSurface(), but takes the heights of the shallow water solver.
With a flat mesh the heights only go into the height field image.
====================
*/
modelSurface_t idRenderModelLiquid::GenerateSurfaceFromHeights( const float *current, const float *previous, float lerp, bool flat ) {
	srfTriangles_t	*tri;
	int				i, base;
	idDrawVert		*vert;
	modelSurface_t	surf;
	float			inv_lerp;

	inv_lerp = 1.0f - lerp;
	vert = verts.Ptr();
	if ( flat ) {
		for ( i = 0; i < verts.Num(); i++, vert++ ) {
			vert->xyz.z = 0.0f;
		}
	} else {
		for ( i = 0; i < verts.Num(); i++, vert++ ) {
			vert->xyz.z = current[ i ] * lerp + previous[ i ] * inv_lerp;
		}
	}

	tr.pc.c_deformedSurfaces++;
	tr.pc.c_deformedVerts += deformInfo->numOutputVerts;
	tr.pc.c_deformedIndexes += deformInfo->numIndexes;

	tri = R_AllocStaticTriSurf();

	// note that some of the data is references, and should not be freed
	tri->deformedSurface = true;

	tri->numIndexes = deformInfo->numIndexes;
	tri->indexes = deformInfo->indexes;
	tri->silIndexes = deformInfo->silIndexes;
	tri->numMirroredVerts = deformInfo->numMirroredVerts;
	tri->mirroredVerts = deformInfo->mirroredVerts;
	tri->numDupVerts = deformInfo->numDupVerts;
	tri->dupVerts = deformInfo->dupVerts;
	tri->numSilEdges = deformInfo->numSilEdges;
	tri->silEdges = deformInfo->silEdges;
	tri->dominantTris = deformInfo->dominantTris;

	tri->numVerts = deformInfo->numOutputVerts;
	R_AllocStaticTriSurfVerts( tri, tri->numVerts );
	SIMDProcessor->Memcpy( tri->verts, verts.Ptr(), deformInfo->numSourceVerts * sizeof(tri->verts[0]) );

	// replicate the mirror seam vertexes
	base = deformInfo->numOutputVerts - deformInfo->numMirroredVerts;
	for ( i = 0 ; i < deformInfo->numMirroredVerts ; i++ ) {
		tri->verts[base + i] = tri->verts[deformInfo->mirroredVerts[i]];
	}

	R_BoundTriSurf( tri );

	if ( !r_useDeferredTangents.GetBool() ) {
		R_DeriveTangents( tri );
	}

	surf.geometry	= tri;
	surf.shader		= shader;

	return surf;
}
// End of Code Modification - Shallow Water Simulation
