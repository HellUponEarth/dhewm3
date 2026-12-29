/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
How the model is handed to the renderer is adapted from id Software's game/BrittleFracture.cpp.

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

#include "sys/platform.h"
#include "framework/DeclEntityDef.h"
#include "renderer/ModelManager.h"

#include "Cloth.h"

// Verlet cloth entity (spawn class "idCloth").
//
// Each particle stores its current and previous position; the difference is its velocity
// (position based Verlet integration). After integrating gravity and wind, structural,
// shear and bend distance constraints are relaxed a few times, then particles are pushed
// out of the world and out of nearby moving entities. This is the well known position
// based cloth scheme; it is unconditionally stable, which matters for a game that can
// hitch, and costs O( particles * iterations ) per step.
//
// Spawn args (all optional):
//   "material"        cloth material
//   "width" "height"  size in world units (64 x 64)
//   "segments_x" "segments_y"  grid resolution (10 x 10, clamped to 2 - 32 particles per side minus one)
//   "pin"             "top" (default), "topcorners", "left", "corners", "none"
//   "gravity"         gravity scale (1)
//   "damping"         fraction of velocity lost per step (0.01)
//   "stiffness"       constraint iterations per step (4, 1 - 16)
//   "wind"            world space wind velocity, units per second ("0 0 0")
//   "wind_scale"      how strongly the wind pushes the cloth (0.02)
//   "turbulence"      0 - 1 random gusting of the wind (0.4)
//   "collide_world"   push particles out of the world (1)
//   "collide_actors"  push particles out of moving entities (1)
//   "twosided"        draw both sides of the cloth (1)

static idCVar g_cloth( "g_cloth", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"simulate cloth entities (idCloth); 0 = they hang still in their rest pose. Original maps have no cloth entities, so this has no effect on them." );
static idCVar g_clothCollision( "g_clothCollision", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"let cloth entities collide with the world and with moving entities (one point trace per moving particle and step)" );
static idCVar g_clothMaxSteps( "g_clothMaxSteps", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"maximum cloth simulation steps per game frame, catching up after hitches", 1, 16 );

static const int	CLOTH_STEP_MSEC			= 16;		// fixed simulation step
static const int	CLOTH_MAX_PARTICLES_SIDE	= 33;
static const float	CLOTH_COLLISION_OFFSET	= 0.5f;		// keep particles this far from walls
static const char *	clothSnapshotName		= "_Cloth_Snapshot_";

CLASS_DECLARATION( idEntity, idCloth )
END_CLASS

/*
====================
idCloth::idCloth
====================
*/
idCloth::idCloth( void ) {
	numX = numY = 0;
	width = height = 0.0f;
	gravityScale = 1.0f;
	damping = 0.01f;
	iterations = 4;
	wind.Zero();
	windScale = 0.02f;
	turbulence = 0.4f;
	collideWorld = true;
	collideActors = true;
	twoSided = true;
	material = NULL;
	timeAccumulator = 0;
	localBounds.Zero();
	lastRenderEntityUpdate = -1;
	changed = true;
}

/*
====================
idCloth::~idCloth
====================
*/
idCloth::~idCloth( void ) {
	// make sure the render entity is freed before the model is freed
	FreeModelDef();
	if ( renderEntity.hModel ) {
		renderModelManager->FreeModel( renderEntity.hModel );
		renderEntity.hModel = NULL;
	}
}

/*
====================
idCloth::Spawn
====================
*/
void idCloth::Spawn( void ) {
	InitCloth();
}

/*
====================
idCloth::Save

	The cloth state is purely visual, so only the spawn args (saved by idEntity) are
	needed to rebuild it; the cloth restarts from its rest pose after loading.
====================
*/
void idCloth::Save( idSaveGame *savefile ) const {
}

/*
====================
idCloth::Restore
====================
*/
void idCloth::Restore( idRestoreGame *savefile ) {
	InitCloth();
}

/*
====================
idCloth::InitCloth
====================
*/
void idCloth::InitCloth( void ) {
	int x, y;

	numX = idMath::ClampInt( 2, CLOTH_MAX_PARTICLES_SIDE, spawnArgs.GetInt( "segments_x", "10" ) + 1 );
	numY = idMath::ClampInt( 2, CLOTH_MAX_PARTICLES_SIDE, spawnArgs.GetInt( "segments_y", "10" ) + 1 );
	width = Max( spawnArgs.GetFloat( "width", "64" ), 1.0f );
	height = Max( spawnArgs.GetFloat( "height", "64" ), 1.0f );
	gravityScale = spawnArgs.GetFloat( "gravity", "1" );
	damping = idMath::ClampFloat( 0.0f, 1.0f, spawnArgs.GetFloat( "damping", "0.01" ) );
	iterations = idMath::ClampInt( 1, 16, spawnArgs.GetInt( "stiffness", "4" ) );
	wind = spawnArgs.GetVector( "wind", "0 0 0" );
	windScale = spawnArgs.GetFloat( "wind_scale", "0.02" );
	turbulence = idMath::ClampFloat( 0.0f, 1.0f, spawnArgs.GetFloat( "turbulence", "0.4" ) );
	collideWorld = spawnArgs.GetBool( "collide_world", "1" );
	collideActors = spawnArgs.GetBool( "collide_actors", "1" );
	twoSided = spawnArgs.GetBool( "twosided", "1" );
	material = declManager->FindMaterial( spawnArgs.GetString( "material", "_default" ) );

	const int numParticles = numX * numY;
	restLocal.SetNum( numParticles );
	pos.SetNum( numParticles );
	prevPos.SetNum( numParticles );
	normals.SetNum( numParticles );
	invMass.SetNum( numParticles );

	const idStr pin = spawnArgs.GetString( "pin", "top" );
	const idVec3 &origin = GetPhysics()->GetOrigin();
	const idMat3 &axis = GetPhysics()->GetAxis();

	for ( y = 0; y < numY; y++ ) {
		for ( x = 0; x < numX; x++ ) {
			const int i = Index( x, y );
			const float fx = (float)x / ( numX - 1 );
			const float fy = (float)y / ( numY - 1 );

			// x runs from the cloth's left (+y) edge to its right edge, y runs down
			restLocal[i].Set( 0.0f, ( 0.5f - fx ) * width, -fy * height );
			pos[i] = origin + restLocal[i] * axis;
			prevPos[i] = pos[i];
			normals[i] = axis[0];

			bool pinned = false;
			const bool corner = ( x == 0 || x == numX - 1 );
			if ( !pin.Icmp( "top" ) ) {
				pinned = ( y == 0 );
			} else if ( !pin.Icmp( "topcorners" ) ) {
				pinned = ( y == 0 && corner );
			} else if ( !pin.Icmp( "left" ) ) {
				pinned = ( x == 0 );
			} else if ( !pin.Icmp( "corners" ) ) {
				pinned = corner && ( y == 0 || y == numY - 1 );
			}
			invMass[i] = pinned ? 0.0f : 1.0f;
		}
	}

	// structural, shear and bend constraints
	constraints.Clear();
	for ( y = 0; y < numY; y++ ) {
		for ( x = 0; x < numX; x++ ) {
			if ( x + 1 < numX ) {
				AddConstraint( Index( x, y ), Index( x + 1, y ), 1.0f );
			}
			if ( y + 1 < numY ) {
				AddConstraint( Index( x, y ), Index( x, y + 1 ), 1.0f );
			}
			if ( x + 1 < numX && y + 1 < numY ) {
				AddConstraint( Index( x, y ), Index( x + 1, y + 1 ), 0.5f );
				AddConstraint( Index( x + 1, y ), Index( x, y + 1 ), 0.5f );
			}
			if ( x + 2 < numX ) {
				AddConstraint( Index( x, y ), Index( x + 2, y ), 0.2f );
			}
			if ( y + 2 < numY ) {
				AddConstraint( Index( x, y ), Index( x, y + 2 ), 0.2f );
			}
		}
	}

	timeAccumulator = 0;
	UpdateNormals();
	UpdateBounds();

	// the cloth has no clip model: it never blocks anything
	GetPhysics()->SetContents( 0 );

	// the render model is rebuilt from the particles whenever the cloth is viewed
	if ( renderEntity.hModel ) {
		FreeModelDef();
		renderModelManager->FreeModel( renderEntity.hModel );
	}
	renderEntity.hModel = renderModelManager->AllocModel();
	renderEntity.hModel->InitEmpty( clothSnapshotName );
	renderEntity.callback = idCloth::ModelCallback;
	// a model generated by a callback has no shadow volume information
	renderEntity.noShadow = true;
	renderEntity.noSelfShadow = true;
	renderEntity.noDynamicInteractions = false;

	lastRenderEntityUpdate = -1;
	changed = true;

	BecomeActive( TH_THINK );
	UpdateVisuals();
}

/*
====================
idCloth::AddConstraint
====================
*/
void idCloth::AddConstraint( int a, int b, float stiffness ) {
	clothConstraint_t c;
	c.a = a;
	c.b = b;
	c.restLength = ( restLocal[a] - restLocal[b] ).Length();
	c.stiffness = stiffness;
	constraints.Append( c );
}

/*
====================
idCloth::GatherPushers

	Collects the moving entities near the cloth as vertical cylinders.
====================
*/
void idCloth::GatherPushers( void ) {
	idEntity *touching[ MAX_GENTITIES ];

	pushers.SetNum( 0, false );
	if ( !collideActors || !g_clothCollision.GetBool() ) {
		return;
	}

	idBounds worldBounds;
	worldBounds.FromTransformedBounds( localBounds, GetPhysics()->GetOrigin(), GetPhysics()->GetAxis() );
	worldBounds.ExpandSelf( 16.0f );

	const int num = gameLocal.clip.EntitiesTouchingBounds( worldBounds, -1, touching, MAX_GENTITIES );
	for ( int i = 0; i < num; i++ ) {
		idEntity *ent = touching[i];
		if ( ent == this || ent->IsHidden() || ent->GetPhysics() == NULL ) {
			continue;
		}
		if ( ent->GetPhysics()->IsType( idPhysics_Static::Type ) ) {
			continue;
		}
		const idBounds &b = ent->GetPhysics()->GetAbsBounds();
		clothPusher_t p;
		p.center = b.GetCenter();
		p.radius = 0.5f * Max( b[1].x - b[0].x, b[1].y - b[0].y ) + 1.0f;
		p.minZ = b[0].z;
		p.maxZ = b[1].z;
		pushers.Append( p );
	}
}

/*
====================
idCloth::Step
====================
*/
void idCloth::Step( float dt, float time ) {
	int i, it;
	const int numParticles = pos.Num();
	const idVec3 &origin = GetPhysics()->GetOrigin();
	const idMat3 &axis = GetPhysics()->GetAxis();
	const idVec3 gravity = gameLocal.GetGravity() * gravityScale;
	const float dt2 = dt * dt;
	const float keep = 1.0f - damping;

	// integrate
	for ( i = 0; i < numParticles; i++ ) {
		if ( invMass[i] == 0.0f ) {
			// pinned particles follow the entity, which may be bound to a mover
			prevPos[i] = pos[i];
			pos[i] = origin + restLocal[i] * axis;
			continue;
		}

		const idVec3 velocity = ( pos[i] - prevPos[i] ) * keep;
		idVec3 accel = gravity;

		if ( windScale != 0.0f && wind.LengthSqr() > 0.0f ) {
			// gusting: a slow wave across the cloth so it ripples instead of moving as a sheet
			const float gust = 1.0f + turbulence * idMath::Sin( time * 3.1f + ( i % numX ) * 0.7f + ( i / numX ) * 0.45f );
			const idVec3 relative = wind * gust - velocity / dt;
			// the wind only pushes on the cloth along its normal, like air on a sail
			accel += normals[i] * ( ( relative * normals[i] ) * windScale / dt );
		}

		prevPos[i] = pos[i];
		pos[i] += velocity + accel * dt2;
	}

	// relax the distance constraints
	for ( it = 0; it < iterations; it++ ) {
		for ( i = 0; i < constraints.Num(); i++ ) {
			const clothConstraint_t &c = constraints[i];
			const float wa = invMass[c.a];
			const float wb = invMass[c.b];
			const float wSum = wa + wb;
			if ( wSum == 0.0f ) {
				continue;
			}
			const idVec3 delta = pos[c.b] - pos[c.a];
			const float length = delta.Length();
			if ( length < 1e-4f ) {
				continue;
			}
			const idVec3 correction = delta * ( ( length - c.restLength ) / ( length * wSum ) * c.stiffness );
			pos[c.a] += correction * wa;
			pos[c.b] -= correction * wb;
		}
	}

	if ( !g_clothCollision.GetBool() ) {
		return;
	}

	// push the particles out of moving entities
	for ( int p = 0; p < pushers.Num(); p++ ) {
		const clothPusher_t &pusher = pushers[p];
		for ( i = 0; i < numParticles; i++ ) {
			if ( invMass[i] == 0.0f || pos[i].z < pusher.minZ || pos[i].z > pusher.maxZ ) {
				continue;
			}
			idVec2 d( pos[i].x - pusher.center.x, pos[i].y - pusher.center.y );
			const float distSqr = d.LengthSqr();
			if ( distSqr >= pusher.radius * pusher.radius ) {
				continue;
			}
			if ( distSqr < 1e-4f ) {
				d.Set( normals[i].x, normals[i].y );
				if ( d.LengthSqr() < 1e-4f ) {
					d.Set( 1.0f, 0.0f );
				}
			}
			d.Normalize();
			pos[i].x = pusher.center.x + d.x * pusher.radius;
			pos[i].y = pusher.center.y + d.y * pusher.radius;
		}
	}

	// keep the particles out of the world
	if ( collideWorld ) {
		trace_t trace;
		for ( i = 0; i < numParticles; i++ ) {
			if ( invMass[i] == 0.0f ) {
				continue;
			}
			const idVec3 move = pos[i] - prevPos[i];
			if ( move.LengthSqr() < 0.01f ) {
				continue;
			}
			if ( gameLocal.clip.TracePoint( trace, prevPos[i], pos[i], MASK_SOLID, this ) ) {
				// stop at the wall and lose the velocity into it, so the cloth slides along
				pos[i] = trace.endpos + trace.c.normal * CLOTH_COLLISION_OFFSET;
				idVec3 v = pos[i] - prevPos[i];
				v -= trace.c.normal * ( v * trace.c.normal );
				prevPos[i] = pos[i] - v * 0.5f;
			}
		}
	}
}

/*
====================
idCloth::UpdateNormals
====================
*/
void idCloth::UpdateNormals( void ) {
	for ( int y = 0; y < numY; y++ ) {
		for ( int x = 0; x < numX; x++ ) {
			const idVec3 &left = pos[ Index( Max( x - 1, 0 ), y ) ];
			const idVec3 &right = pos[ Index( Min( x + 1, numX - 1 ), y ) ];
			const idVec3 &up = pos[ Index( x, Max( y - 1, 0 ) ) ];
			const idVec3 &down = pos[ Index( x, Min( y + 1, numY - 1 ) ) ];
			// x runs towards -y and y runs towards -z at rest, so this points along +x (forward),
			// matching the clockwise front faces of side 0 in UpdateRenderEntity()
			idVec3 n = ( up - down ).Cross( right - left );
			if ( n.Normalize() == 0.0f ) {
				n = GetPhysics()->GetAxis()[0];
			}
			normals[ Index( x, y ) ] = n;
		}
	}
}

/*
====================
idCloth::UpdateBounds
====================
*/
void idCloth::UpdateBounds( void ) {
	const idVec3 &origin = GetPhysics()->GetOrigin();
	const idMat3 axisT = GetPhysics()->GetAxis().Transpose();

	localBounds.Clear();
	for ( int i = 0; i < pos.Num(); i++ ) {
		localBounds.AddPoint( ( pos[i] - origin ) * axisT );
	}
	localBounds.ExpandSelf( 1.0f );
}

/*
====================
idCloth::Simulate
====================
*/
void idCloth::Simulate( void ) {
	if ( !g_cloth.GetBool() ) {
		// hang still: follow the entity in the rest pose
		const idVec3 &origin = GetPhysics()->GetOrigin();
		const idMat3 &axis = GetPhysics()->GetAxis();
		for ( int i = 0; i < pos.Num(); i++ ) {
			pos[i] = prevPos[i] = origin + restLocal[i] * axis;
		}
		timeAccumulator = 0;
	} else {
		// nobody can see it: don't spend time on it, and don't catch up later
		if ( !gameLocal.InPlayerPVS( this ) ) {
			timeAccumulator = 0;
			return;
		}

		timeAccumulator += gameLocal.msec;
		int steps = timeAccumulator / CLOTH_STEP_MSEC;
		if ( steps > g_clothMaxSteps.GetInteger() ) {
			steps = g_clothMaxSteps.GetInteger();
			timeAccumulator = steps * CLOTH_STEP_MSEC;
		}
		if ( steps <= 0 ) {
			return;
		}

		GatherPushers();
		for ( int s = 0; s < steps; s++ ) {
			timeAccumulator -= CLOTH_STEP_MSEC;
			Step( CLOTH_STEP_MSEC * 0.001f, MS2SEC( gameLocal.time - timeAccumulator ) );
			UpdateNormals();
		}
	}

	UpdateNormals();
	UpdateBounds();
	UpdateVisuals();
}

/*
====================
idCloth::Think
====================
*/
void idCloth::Think( void ) {
	idEntity::Think();
	Simulate();
	Present();
}

/*
====================
idCloth::ClientPredictionThink

	Clients simulate their own cloth; it is visual only.
====================
*/
void idCloth::ClientPredictionThink( void ) {
	idEntity::ClientPredictionThink();
	Simulate();
	Present();
}

/*
====================
idCloth::Present
====================
*/
void idCloth::Present( void ) {
	// don't present to the renderer if the entity hasn't changed
	if ( !( thinkFlags & TH_UPDATEVISUALS ) ) {
		return;
	}
	BecomeInactive( TH_UPDATEVISUALS );

	renderEntity.bounds = localBounds;
	renderEntity.origin = GetPhysics()->GetOrigin();
	renderEntity.axis = GetPhysics()->GetAxis();

	// force an update because the bounds/origin/axis may stay the same while the model changes
	renderEntity.forceUpdate = true;

	if ( modelDefHandle == -1 ) {
		modelDefHandle = gameRenderWorld->AddEntityDef( &renderEntity );
	} else {
		gameRenderWorld->UpdateEntityDef( modelDefHandle, &renderEntity );
	}

	changed = true;
}

/*
====================
idCloth::UpdateRenderEntity
====================
*/
bool idCloth::UpdateRenderEntity( renderEntity_s *renderEntity, const renderView_t *renderView ) const {
	// this may be triggered by a model trace or other non-view related source
	if ( !renderView ) {
		return false;
	}

	// don't regenerate it if it is current
	if ( lastRenderEntityUpdate == gameLocal.time || !changed ) {
		return false;
	}
	lastRenderEntityUpdate = gameLocal.time;
	changed = false;

	const int numParticles = pos.Num();
	const int numQuads = ( numX - 1 ) * ( numY - 1 );
	const int numSides = twoSided ? 2 : 1;
	const idMat3 axisT = renderEntity->axis.Transpose();
	const dword packedColor = PackColor( idVec4( renderEntity->shaderParms[ SHADERPARM_RED ], renderEntity->shaderParms[ SHADERPARM_GREEN ],
										renderEntity->shaderParms[ SHADERPARM_BLUE ], renderEntity->shaderParms[ SHADERPARM_ALPHA ] ) );

	renderEntity->hModel->InitEmpty( clothSnapshotName );
	srfTriangles_t *tris = renderEntity->hModel->AllocSurfaceTriangles( numParticles * numSides, numQuads * 6 * numSides );

	for ( int side = 0; side < numSides; side++ ) {
		const float sign = ( side == 0 ) ? 1.0f : -1.0f;
		for ( int y = 0; y < numY; y++ ) {
			for ( int x = 0; x < numX; x++ ) {
				const int i = Index( x, y );
				idDrawVert *v = &tris->verts[ tris->numVerts++ ];
				v->Clear();
				v->xyz = ( pos[i] - renderEntity->origin ) * axisT;
				v->st[0] = (float)x / ( numX - 1 );
				v->st[1] = (float)y / ( numY - 1 );

				// tangent space: s runs along the width, t down the cloth
				const idVec3 normal = normals[i] * axisT * sign;
				idVec3 sDir = ( pos[ Index( Min( x + 1, numX - 1 ), y ) ] - pos[ Index( Max( x - 1, 0 ), y ) ] ) * axisT;
				sDir -= normal * ( sDir * normal );
				if ( sDir.Normalize() == 0.0f ) {
					normal.NormalVectors( sDir, v->tangents[1] );
				}
				v->normal = normal;
				v->tangents[0] = sDir;
				v->tangents[1] = normal.Cross( sDir ) * sign;
				v->SetColor( packedColor );
			}
		}
	}

	for ( int side = 0; side < numSides; side++ ) {
		const int base = side * numParticles;
		for ( int y = 0; y < numY - 1; y++ ) {
			for ( int x = 0; x < numX - 1; x++ ) {
				const int i00 = base + Index( x, y );
				const int i10 = base + Index( x + 1, y );
				const int i01 = base + Index( x, y + 1 );
				const int i11 = base + Index( x + 1, y + 1 );
				if ( side == 0 ) {
					tris->indexes[ tris->numIndexes++ ] = i00;
					tris->indexes[ tris->numIndexes++ ] = i01;
					tris->indexes[ tris->numIndexes++ ] = i10;
					tris->indexes[ tris->numIndexes++ ] = i10;
					tris->indexes[ tris->numIndexes++ ] = i01;
					tris->indexes[ tris->numIndexes++ ] = i11;
				} else {
					tris->indexes[ tris->numIndexes++ ] = i00;
					tris->indexes[ tris->numIndexes++ ] = i10;
					tris->indexes[ tris->numIndexes++ ] = i01;
					tris->indexes[ tris->numIndexes++ ] = i10;
					tris->indexes[ tris->numIndexes++ ] = i11;
					tris->indexes[ tris->numIndexes++ ] = i01;
				}
			}
		}
	}

	tris->tangentsCalculated = true;
	SIMDProcessor->MinMax( tris->bounds[0], tris->bounds[1], tris->verts, tris->numVerts );

	modelSurface_t surface;
	memset( &surface, 0, sizeof( surface ) );
	surface.shader = material;
	surface.id = 0;
	surface.geometry = tris;
	renderEntity->hModel->AddSurface( surface );

	return true;
}

/*
====================
idCloth::ModelCallback
====================
*/
bool idCloth::ModelCallback( renderEntity_s *renderEntity, const renderView_t *renderView ) {
	const idCloth *ent = static_cast<idCloth *>( gameLocal.entities[ renderEntity->entityNum ] );
	if ( !ent ) {
		gameLocal.Error( "idCloth::ModelCallback: callback with NULL game entity" );
	}
	return ent->UpdateRenderEntity( renderEntity, renderView );
}

