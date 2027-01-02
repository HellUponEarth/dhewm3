/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/ModelManager.h"

#include "idlib/containers/VectorSet.h"
#include "framework/JobSystem.h"
#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Misc.h"
#include "BendDoor.h"

static idCVar g_bendDoors( "g_bendDoors", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"the door a demon beats in is bent by the blows, different every time. 0 = original animation. Costs a few ms of processor time per frame while it bends, shared by all cores, takes effect when the scene starts, single player only" );

static const float	BEND_EDGE_SIZE	= 5.0f;		// the lattice is about 7 wide, finer triangles show nothing more
static const float	RIGID_SIZE		= 32.0f;	// what is smaller than this in every direction doesn't bend
static const float	WELD_DIST		= 0.01f;
static const int	BLOW_RISE_TIME	= 80;
static const int	BLOW_HOLD_TIME	= 200;

typedef struct bendBlow_s {
	int			time;				// after the animation has started, this is where its sounds are
	idVec3		center;				// y = how deep it goes
	idVec3		radius;
} bendBlow_t;

typedef struct bendModel_s {
	const char *	model;
	idBounds		door;
	int				doorCells[3];
	idBounds		frame;
	int				frameCells[3];
	int				numBlows;
	bendBlow_t		blows[4];
} bendModel_t;

static const bendModel_t bendModels[] = {
	{
		// Administration: the demon on the other side pushes along y
		"models/md5/environments/doorframe.md5mesh",
		idBounds( idVec3( -32.0f, -5.9f, 0.0f ), idVec3( 32.0f, -2.1f, 112.0f ) ), { 10, 1, 17 },
		idBounds( idVec3( -48.0f, -10.0f, 0.0f ), idVec3( 64.0f, 2.0f, 128.0f ) ), { 14, 1, 16 },
		4,
		{
			{ 1750, idVec3( 0.0f, 7.0f, 55.0f ), idVec3( 12.0f, 10.0f, 14.0f ) },
			{ 5125, idVec3( -10.0f, 17.0f, 60.0f ), idVec3( 12.0f, 10.0f, 14.0f ) },
			{ 7290, idVec3( 8.0f, 28.0f, 45.0f ), idVec3( 13.0f, 10.0f, 15.0f ) },
			{ 9670, idVec3( 0.0f, 31.0f, 70.0f ), idVec3( 14.0f, 10.0f, 16.0f ) }
		}
	}
};

// chosen on the door of Administration: it buckles, drags the frame along,
// and about a third of its rim comes out of the frame on the last two blows
static const idBendLattice::bendMaterial_t doorMetal = { 1.0e6f, 0.02f, 1.0f };
static const idBendLattice::bendMaterial_t frameMetal = { 3.0e5f, 0.02f, 1.0f };
static const float	DOOR_BREAK_DIST	= 0.65f;

static const char *	bendDoor_SnapshotName = "_BendDoor_Snapshot_";

/*
====================
idBendDoor::idBendDoor
====================
*/
idBendDoor::idBendDoor( void ) {
	type = NULL;
	self = NULL;
	bounds.Zero();
	started = false;
	startTime = 0;
	seed = 0;
	asleep = false;
	changed = true;
	memset( &renderEntity, 0, sizeof( renderEntity ) );
	modelDefHandle = -1;
}

/*
====================
idBendDoor::~idBendDoor
====================
*/
idBendDoor::~idBendDoor( void ) {
	if ( modelDefHandle != -1 ) {
		gameRenderWorld->FreeEntityDef( modelDefHandle );
	}
	if ( renderEntity.hModel != NULL ) {
		renderModelManager->FreeModel( renderEntity.hModel );
	}
}

/*
====================
idBendDoor::Create
====================
*/
idBendDoor *idBendDoor::Create( idAnimatedEntity *owner, const int anim ) {
	idAnimator *animator = owner->GetAnimator();
	const idAnim *firstAnim = animator->GetAnim( anim );
	if ( !g_bendDoors.GetBool() || gameLocal.isMultiplayer || animator->ModelHandle() == NULL || firstAnim == NULL ) {
		return NULL;
	}
	const char *name = animator->ModelHandle()->Name();
	for ( int i = 0; i < (int)( sizeof( bendModels ) / sizeof( bendModels[0] ) ); i++ ) {
		if ( idStr::Icmp( name, bendModels[i].model ) != 0 ) {
			continue;
		}
		idBendDoor *door = new idBendDoor;
		door->self = owner;
		door->type = &bendModels[i];
		door->joints.SetNum( animator->NumJoints() );
		gameEdit->ANIM_CreateAnimFrame( animator->ModelHandle(), firstAnim->MD5Anim( 0 ), door->joints.Num(), door->joints.Ptr(), 0,
			animator->ModelDef()->GetVisualOffset(), animator->RemoveOrigin() );
		if ( !door->Init() ) {
			delete door;
			return NULL;
		}
		return door;
	}
	return NULL;
}

/*
====================
idBendDoor::Start
====================
*/
bool idBendDoor::Start( void ) {
	if ( started ) {
		return true;
	}
	if ( !g_bendDoors.GetBool() ) {
		return false;
	}
	started = true;
	startTime = gameLocal.time;
	seed = gameLocal.time * 31 + self->entityNumber;
	return true;
}

/*
====================
idBendDoor::Init
====================
*/
bool idBendDoor::Init( void ) {
	if ( !LoadSurfaces( type->model ) ) {
		return false;
	}
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		bendSurface_t &surf = surfaces[i];
		idBounds b;
		b.Clear();
		for ( int j = 0; j < surf.verts.Num(); j++ ) {
			b.AddPoint( surf.verts[j].xyz );
		}
		const idVec3 center = b.GetCenter();
		const bool onDoor = center.x > type->door[0].x && center.x < type->door[1].x && b[1].z < type->door[1].z + 1.0f;
		surf.grid = onDoor ? 1 : 0;
		const idVec3 size = b[1] - b[0];
		surf.rigid = Max3( size.x, size.y, size.z ) < RIGID_SIZE;
		SetTangents( surf );
		if ( !surf.rigid ) {
			Subdivide( surf );
		}
	}
	BuildLattice();
	bounds = type->frame.Expand( 40.0f );

	renderEntity.hModel = renderModelManager->AllocModel();
	renderEntity.hModel->InitEmpty( bendDoor_SnapshotName );
	return true;
}

/*
====================
idBendDoor::LoadSurfaces

	The renderer may keep the vertexes on the graphics card only, so read them from the file.
====================
*/
bool idBendDoor::LoadSurfaces( const char *fileName ) {
	idLexer parser( LEXFL_ALLOWPATHNAMES | LEXFL_NOSTRINGESCAPECHARS );
	idToken token;

	if ( !parser.LoadFile( fileName ) ) {
		return false;
	}
	while ( parser.ReadToken( &token ) ) {
		if ( token != "mesh" ) {
			continue;
		}
		// a remade door has 100000 vertexes: lists that grow by 16 would spend their time copying
		static const int GROW = 16384;
		typedef struct meshVert_s {
			idVec2		st;
			int			firstWeight;
			int			numWeights;
		} meshVert_t;
		idList<meshVert_t> meshVerts;
		idList<int> weightJoints;
		idList<idVec4> weights;
		meshVerts.SetGranularity( GROW );
		weightJoints.SetGranularity( GROW );
		weights.SetGranularity( GROW );

		parser.ExpectTokenString( "{" );
		bendSurface_t &surf = surfaces.Alloc();
		surf.material = NULL;
		surf.verts.SetGranularity( GROW );
		surf.indexes.SetGranularity( GROW );
		while ( parser.ReadToken( &token ) && token != "}" ) {
			if ( token == "shader" ) {
				parser.ReadToken( &token );
				surf.material = declManager->FindMaterial( token );
			} else if ( token == "vert" ) {
				meshVert_t v;
				parser.ParseInt();
				parser.Parse1DMatrix( 2, v.st.ToFloatPtr() );
				v.firstWeight = parser.ParseInt();
				v.numWeights = parser.ParseInt();
				meshVerts.Append( v );
			} else if ( token == "tri" ) {
				parser.ParseInt();
				for ( int i = 0; i < 3; i++ ) {
					surf.indexes.Append( parser.ParseInt() );
				}
			} else if ( token == "weight" ) {
				idVec4 w;
				parser.ParseInt();
				weightJoints.Append( parser.ParseInt() );
				w.w = parser.ParseFloat();
				parser.Parse1DMatrix( 3, w.ToFloatPtr() );
				weights.Append( w );
			}
		}

		surf.verts.SetNum( meshVerts.Num() );
		for ( int i = 0; i < meshVerts.Num(); i++ ) {
			bendVert_t &v = surf.verts[i];
			memset( &v, 0, sizeof( v ) );
			v.st = meshVerts[i].st;
			for ( int j = 0; j < meshVerts[i].numWeights; j++ ) {
				const int w = meshVerts[i].firstWeight + j;
				if ( w >= weights.Num() || weightJoints[w] < 0 || weightJoints[w] >= joints.Num() ) {
					return false;
				}
				v.xyz += ( joints[weightJoints[w]] * idVec4( weights[w].x, weights[w].y, weights[w].z, 1.0f ) ) * weights[w].w;
			}
		}
		for ( int i = 0; i < surf.indexes.Num(); i++ ) {
			if ( surf.indexes[i] < 0 || surf.indexes[i] >= surf.verts.Num() ) {
				return false;
			}
		}
		if ( surf.material == NULL || surf.indexes.Num() == 0 ) {
			surfaces.SetNum( surfaces.Num() - 1, false );
		}
	}
	return ( surfaces.Num() > 0 );
}

/*
====================
idBendDoor::SetTangents

	Smooth over all vertexes in the same place, as the renderer does for animated models.
====================
*/
void idBendDoor::SetTangents( bendSurface_t &surf ) const {
	const int num = surf.verts.Num();
	idList<idVec3> places, normals, bitangents;
	idList<int> samePlace;		// the first vertex that is where this one is, it gathers the normals
	idBounds b;
	places.SetNum( num );
	samePlace.SetNum( num );
	normals.AssureSize( num, vec3_origin );
	bitangents.AssureSize( num, vec3_origin );

	b.Clear();
	for ( int i = 0; i < num; i++ ) {
		places[i] = surf.verts[i].xyz;
		b.AddPoint( places[i] );
	}
	b.ExpandSelf( 1.0f );
	idVectorSubset<idVec3, 3> subset( b[0], b[1], 64, num );
	for ( int i = 0; i < num; i++ ) {
		samePlace[i] = subset.FindVector( places.Ptr(), i, WELD_DIST );
	}

	for ( int i = 0; i < surf.indexes.Num(); i += 3 ) {
		const bendVert_t &a = surf.verts[surf.indexes[i]];
		const bendVert_t &b = surf.verts[surf.indexes[i + 1]];
		const bendVert_t &c = surf.verts[surf.indexes[i + 2]];
		const idVec3 d0 = b.xyz - a.xyz, d1 = c.xyz - a.xyz;
		const idVec2 s0 = b.st - a.st, s1 = c.st - a.st;
		idVec3 normal = d1.Cross( d0 );
		normal.Normalize();
		const float sign = ( s0.x * s1.y - s0.y * s1.x < 0.0f ) ? -1.0f : 1.0f;
		idVec3 tangent = ( d0 * s1.y - d1 * s0.y ) * sign;
		idVec3 bitangent = ( d1 * s0.x - d0 * s1.x ) * sign;
		tangent.Normalize();
		bitangent.Normalize();
		for ( int j = 0; j < 3; j++ ) {
			const int v = surf.indexes[i + j];
			normals[samePlace[v]] += normal;
			surf.verts[v].tangent += tangent;
			bitangents[v] += bitangent;
		}
	}
	for ( int i = 0; i < num; i++ ) {
		bendVert_t &v = surf.verts[i];
		v.normal = normals[samePlace[i]];
		v.normal.Normalize();
		v.tangent -= v.normal * ( v.tangent * v.normal );
		v.tangent.Normalize();
		v.bitangentSign = ( v.normal.Cross( v.tangent ) * bitangents[i] < 0.0f ) ? -1.0f : 1.0f;
	}
}

/*
====================
idBendDoor::Subdivide

	Always halves an edge in the middle and stops at the same length everywhere, so triangles
	on both sides of an edge end up with the same corners.
====================
*/
void idBendDoor::Subdivide( bendSurface_t &surf ) const {
	idHashIndex hash;
	idList<int> edges;		// two vertexes and the one between them

	const int hashSize = idMath::CeilPowerOfTwo( Max( 1024, surf.verts.Num() ) );
	hash.Clear( hashSize, hashSize );
	edges.SetGranularity( 16384 );

	for ( int i = 0; i + 2 < surf.indexes.Num(); ) {
		float longest = 0.0f;
		int edge = 0;
		for ( int j = 0; j < 3; j++ ) {
			const float length = ( surf.verts[surf.indexes[i + j]].xyz - surf.verts[surf.indexes[i + ( j + 1 ) % 3]].xyz ).LengthSqr();
			if ( length > longest ) {
				longest = length;
				edge = j;
			}
		}
		if ( longest <= Square( BEND_EDGE_SIZE ) ) {
			i += 3;
			continue;
		}
		const int a = surf.indexes[i + edge];
		const int b = surf.indexes[i + ( edge + 1 ) % 3];
		const int c = surf.indexes[i + ( edge + 2 ) % 3];
		const int key = Min( a, b ) * 31 + Max( a, b );
		int middle = -1;
		for ( int j = hash.First( key ); j != -1; j = hash.Next( j ) ) {
			if ( edges[j * 3] == Min( a, b ) && edges[j * 3 + 1] == Max( a, b ) ) {
				middle = edges[j * 3 + 2];
				break;
			}
		}
		if ( middle < 0 ) {
			const bendVert_t va = surf.verts[a];
			const bendVert_t vb = surf.verts[b];
			bendVert_t v = va;
			v.xyz = ( va.xyz + vb.xyz ) * 0.5f;
			v.st = ( va.st + vb.st ) * 0.5f;
			v.normal = va.normal + vb.normal;
			v.normal.Normalize();
			v.tangent = va.tangent + vb.tangent;
			v.tangent.Normalize();
			middle = surf.verts.Append( v );
			hash.Add( key, edges.Num() / 3 );
			edges.Append( Min( a, b ) );
			edges.Append( Max( a, b ) );
			edges.Append( middle );
		}
		surf.indexes[i] = a;
		surf.indexes[i + 1] = middle;
		surf.indexes[i + 2] = c;
		surf.indexes.Append( middle );
		surf.indexes.Append( b );
		surf.indexes.Append( c );
	}
}

/*
====================
idBendDoor::BuildLattice

	The frame is grid 0, held by the wall around it, the door is grid 1, held by the frame.
====================
*/
void idBendDoor::BuildLattice( void ) {
	const int *cells = type->frameCells;
	idList<byte> filled;
	const idBounds &door = type->door;
	const idBounds &frame = type->frame;

	filled.SetNum( cells[0] * cells[1] * cells[2] );
	for ( int z = 0; z < cells[2]; z++ ) {
		for ( int y = 0; y < cells[1]; y++ ) {
			for ( int x = 0; x < cells[0]; x++ ) {
				const float cx = frame[0].x + ( x + 0.5f ) * ( frame[1].x - frame[0].x ) / cells[0];
				const float cz = frame[0].z + ( z + 0.5f ) * ( frame[1].z - frame[0].z ) / cells[2];
				const bool open = ( cx > door[0].x && cx < door[1].x && cz < door[1].z );
				filled[x + cells[0] * ( y + cells[1] * z )] = !open;
			}
		}
	}

	lattice.Clear();
	const int frameGrid = lattice.AddGrid( frame, cells, filled.Ptr(), frameMetal );
	filled.SetNum( 0, false );
	filled.AssureSize( type->doorCells[0] * type->doorCells[1] * type->doorCells[2], 1 );
	const int doorGrid = lattice.AddGrid( door, type->doorCells, filled.Ptr(), doorMetal );

	for ( int i = 0; i < 3; i++ ) {
		// left, right and top sit in the wall
		idBounds side = frame.Expand( 1.0f );
		if ( i == 0 ) {
			side[1].x = frame[0].x + 1.0f;
		} else if ( i == 1 ) {
			side[0].x = frame[1].x - 1.0f;
		} else {
			side[0].z = frame[1].z - 1.0f;
		}
		lattice.Pin( frameGrid, side );
	}
	idBounds inside = door.Expand( -1.0f );
	inside[0].y = -1000.0f;
	inside[1].y = 1000.0f;
	lattice.Attach( doorGrid, inside, frameGrid, DOOR_BREAK_DIST );
}

/*
====================
idBendDoor::SetPushers

	Returns true as long as there are blows to come.
====================
*/
bool idBendDoor::SetPushers( const int time ) {
	idRandom2 random( seed );
	bool more = false;

	lattice.pushers.SetNum( 0, false );
	for ( int i = 0; i < type->numBlows; i++ ) {
		const bendBlow_t &blow = type->blows[i];
		const float moveX = random.CRandomFloat() * 7.0f;
		const float moveZ = random.CRandomFloat() * 7.0f;
		const float depth = blow.center.y * ( 1.0f + 0.12f * random.CRandomFloat() );

		// the head, and a shoulder or claw that lands beside it
		const float side = ( random.RandomFloat() < 0.5f ) ? -1.0f : 1.0f;
		const float reach = 0.35f + 0.35f * random.RandomFloat();
		const float sideZ = random.CRandomFloat() * 14.0f;

		const int since = time - blow.time;
		if ( since < BLOW_HOLD_TIME ) {
			more = true;
		}
		if ( since < 0 || since >= BLOW_HOLD_TIME ) {
			continue;
		}
		const float rise = ( since < BLOW_RISE_TIME ) ? (float)since / BLOW_RISE_TIME : 1.0f;
		const float back = type->door[0].y;
		idBendLattice::bendPusher_t p;
		p.radius = blow.radius;
		p.center.Set( blow.center.x + moveX, back - p.radius.y + depth * rise, blow.center.z + moveZ );
		lattice.pushers.Append( p );
		p.radius *= 0.6f;
		p.center.x += side * ( blow.radius.x + 3.0f );
		p.center.y = back - p.radius.y + depth * rise * reach;
		p.center.z += sideZ;
		lattice.pushers.Append( p );
	}
	return more;
}

/*
====================
idBendDoor::Think
====================
*/
void idBendDoor::Think( void ) {
	if ( asleep || !gameLocal.newTic60 ) {
		return;
	}
	const bool more = SetPushers( gameLocal.time - startTime );
	if ( lattice.pushers.Num() == 0 && lattice.MaxSpeed() < 0.5f ) {
		asleep = !more;
		return;		// lies still between two blows
	}
	const float deltaTime = idMath::ClampFloat( 0.001f, 0.034f, gameLocal.Tic60Seconds() );
	lattice.Step( deltaTime );
	changed = true;
	self->UpdateVisuals();
}

/*
====================
idBendDoor::Present
====================
*/
void idBendDoor::Present( void ) {
	if ( self->IsHidden() ) {
		if ( modelDefHandle != -1 ) {
			gameRenderWorld->FreeEntityDef( modelDefHandle );
			modelDefHandle = -1;
		}
		return;
	}

	// colours, screens and visibility are those of the entity
	idRenderModel *model = renderEntity.hModel;
	renderEntity = *self->GetRenderEntity();
	renderEntity.hModel = model;
	renderEntity.joints = NULL;
	renderEntity.numJoints = 0;
	renderEntity.callback = ModelCallback;
	renderEntity.callbackData = this;
	renderEntity.bounds = bounds;
	renderEntity.forceUpdate = true;
	if ( modelDefHandle == -1 ) {
		modelDefHandle = gameRenderWorld->AddEntityDef( &renderEntity );
	} else {
		gameRenderWorld->UpdateEntityDef( modelDefHandle, &renderEntity );
	}
}

/*
====================
idBendDoor::ModelCallback
====================
*/
bool idBendDoor::ModelCallback( renderEntity_t *renderEntity, const renderView_t *renderView ) {
	idBendDoor *door = static_cast<idBendDoor *>( renderEntity->callbackData );
	// traces look at the model from no view, they get what is there
	if ( renderView == NULL || !door->changed ) {
		return false;
	}
	door->changed = false;
	door->UpdateModel();
	return true;
}

typedef struct bendJob_s {
	const idBendDoor *				door;
	int								surface;
	idDrawVert *					verts;
	idVec3							center;			// of a rigid surface
	idVec3							centerNow;
	idMat3							turn;
} bendJob_t;

/*
====================
idBendDoor::BendVertsJob

	Any part of the vertexes of a surface, so that all cores can share a door with 100000 of them.
====================
*/
void idBendDoor::BendVertsJob( void *data, int begin, int end ) {
	const bendJob_t &job = *static_cast<const bendJob_t *>( data );
	const bendSurface_t &surf = job.door->surfaces[job.surface];

	for ( int i = begin; i < end; i++ ) {
		const bendVert_t &v = surf.verts[i];
		idDrawVert &dv = job.verts[i];
		idVec3 normal, tangent;
		dv.Clear();
		if ( surf.rigid ) {
			dv.xyz = job.centerNow + job.turn * ( v.xyz - job.center );
			normal = job.turn * v.normal;
			tangent = job.turn * v.tangent;
		} else {
			idMat3 gradient;
			job.door->lattice.Deform( surf.grid, v.xyz, dv.xyz, gradient );
			tangent.Set( gradient[0] * v.tangent, gradient[1] * v.tangent, gradient[2] * v.tangent );
			// normals turn with the inverse transpose, which is made of the cross products of the columns
			const idVec3 x( gradient[0][0], gradient[1][0], gradient[2][0] );
			const idVec3 y( gradient[0][1], gradient[1][1], gradient[2][1] );
			const idVec3 z( gradient[0][2], gradient[1][2], gradient[2][2] );
			normal = y.Cross( z ) * v.normal.x + z.Cross( x ) * v.normal.y + x.Cross( y ) * v.normal.z;
		}
		normal.Normalize();
		tangent -= normal * ( tangent * normal );
		tangent.Normalize();
		dv.st = v.st;
		dv.normal = normal;
		dv.tangents[0] = tangent;
		dv.tangents[1] = normal.Cross( tangent ) * v.bitangentSign;
		dv.SetColor( 0xffffffff );
	}
}

/*
====================
idBendDoor::UpdateModel
====================
*/
void idBendDoor::UpdateModel( void ) {
	idRenderModel *model = renderEntity.hModel;

	model->InitEmpty( bendDoor_SnapshotName );
	for ( int i = 0; i < surfaces.Num(); i++ ) {
		const bendSurface_t &surf = surfaces[i];
		srfTriangles_t *tris = model->AllocSurfaceTriangles( surf.verts.Num(), surf.indexes.Num() );
		tris->numVerts = surf.verts.Num();
		tris->numIndexes = surf.indexes.Num();
		for ( int j = 0; j < surf.indexes.Num(); j++ ) {
			tris->indexes[j] = surf.indexes[j];
		}

		bendJob_t job;
		job.door = this;
		job.surface = i;
		job.verts = tris->verts;
		job.center.Zero();
		job.centerNow.Zero();
		job.turn.Identity();
		if ( surf.rigid ) {
			for ( int j = 0; j < surf.verts.Num(); j++ ) {
				job.center += surf.verts[j].xyz;
			}
			job.center /= surf.verts.Num();
			lattice.Deform( surf.grid, job.center, job.centerNow, job.turn );
			job.turn.OrthoNormalizeSelf();
			job.turn.TransposeSelf();		// the lattice writes matrixes the way books do, idMat3 multiplies the other way
		}
		if ( jobSystem != NULL ) {
			jobSystem->ParallelFor( "bendDoor", BendVertsJob, &job, surf.verts.Num(), 2048 );
		} else {
			BendVertsJob( &job, 0, surf.verts.Num() );
		}
		tris->tangentsCalculated = true;
		SIMDProcessor->MinMax( tris->bounds[0], tris->bounds[1], tris->verts, tris->numVerts );

		modelSurface_t surface;
		memset( &surface, 0, sizeof( surface ) );
		surface.shader = surf.material;
		surface.id = i;
		surface.geometry = tris;
		model->AddSurface( surface );
	}
}

/*
====================
idBendDoor::Save
====================
*/
void idBendDoor::Save( idSaveGame *savefile ) const {
	idSaveBlock block( savefile );
	savefile->WriteString( type->model );
	savefile->WriteInt( joints.Num() );
	for ( int i = 0; i < joints.Num(); i++ ) {
		for ( int j = 0; j < 12; j++ ) {
			savefile->WriteFloat( joints[i].ToFloatPtr()[j] );
		}
	}
	savefile->WriteInt( startTime );
	savefile->WriteInt( seed );
	savefile->WriteBool( asleep );
	lattice.SaveState( savefile );
}

/*
====================
idBendDoor::Restore

	Everything but the bend itself is made again from the model.
====================
*/
idBendDoor *idBendDoor::Restore( idRestoreGame *savefile, idAnimatedEntity *owner ) {
	idRestoreBlock block( savefile );
	idStr model;
	int num;

	idBendDoor *door = new idBendDoor;
	door->self = owner;
	savefile->ReadString( model );
	for ( int i = 0; i < (int)( sizeof( bendModels ) / sizeof( bendModels[0] ) ); i++ ) {
		if ( model.Icmp( bendModels[i].model ) == 0 ) {
			door->type = &bendModels[i];
		}
	}
	savefile->ReadInt( num );
	door->joints.SetNum( num );
	for ( int i = 0; i < num; i++ ) {
		for ( int j = 0; j < 12; j++ ) {
			savefile->ReadFloat( door->joints[i].ToFloatPtr()[j] );
		}
	}
	savefile->ReadInt( door->startTime );
	savefile->ReadInt( door->seed );
	savefile->ReadBool( door->asleep );

	const bool loaded = ( door->type != NULL && door->Init() );
	door->lattice.RestoreState( savefile );
	door->started = true;		// one that waits isn't saved
	if ( !loaded ) {
		delete door;		// the original animation takes over again
		return NULL;
	}
	owner->UpdateVisuals();
	return door;
}
