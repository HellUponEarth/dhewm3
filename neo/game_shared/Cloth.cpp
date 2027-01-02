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

#include "Player.h"
#include "Game_local.h"
#include "gamesys/SysCvar.h"
#include "Cloth.h"

// Verlet cloth entity (spawn class "idCloth").
//
// Each particle stores its current and previous position; the difference is its velocity
// (position based Verlet integration). After integrating gravity and wind, structural,
// shear and bend distance constraints are relaxed a few times, then particles are pushed
// out of bodies, props, movers and the world ( TouchShapes.h ). This is the well known
// position based cloth scheme; it is unconditionally stable, which matters for a game that
// can hitch, and costs O( particles * iterations ) per step. Cloth that hangs still sleeps
// until something near it moves.
//
// Spawn args (all optional):
//   "material"        cloth material
//   "width" "height"  size in world units (64 x 64)
//   "segments_x" "segments_y"  grid resolution (10 x 10, clamped to 2 - 32 particles per side minus one)
//   "pin"             "top" (default), "topcorners", "left", "corners", "hook" (top middle, a coat), "none"
//   "gravity"         gravity scale (1)
//   "damping"         fraction of velocity lost per step (0.01)
//   "stiffness"       parts that a step is divided into, more = stretches less (4, 1 - 16)
//   "wind"            world space wind velocity, units per second ("0 0 0")
//   "wind_scale"      how strongly the wind pushes the cloth (0.02)
//   "turbulence"      0 - 1 random gusting of the wind (0.4)
//   "collide"         lie against bodies, props and the world (1)
//   "friction"        how well it holds on to what it lies on (0.5)
//   "torn"            how much of its free edges is missing (0, up to 1), "seed" gives every cloth other rips (0)
//   "texture_rect"    part of the material that is on it: left top right bottom ("0 0 1 1")
//   "twosided"        draw both sides of the cloth (1)

static idCVar g_cloth( "g_cloth", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"simulate cloth entities (idCloth); 0 = they hang still in their rest pose. Original maps have no cloth entities, so this has no effect on them." );
static idCVar g_clothCollision( "g_clothCollision", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"let cloth entities lie against bodies, furniture, doors and the world, 0 = they hang through everything" );
static idCVar g_clothMaxSteps( "g_clothMaxSteps", "4", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"maximum cloth simulation steps per game frame, catching up after hitches", 1, 16 );

static const int	CLOTH_STEP_MSEC			= 16;		// fixed simulation step
static const int	CLOTH_MAX_PARTICLES_SIDE	= 33;
static const float	CLOTH_THICKNESS			= 0.75f;	// keep particles this far from everything
static const float	CLOTH_STILL				= 0.5f;		// a particle that stays this close to one place stands still
static const int	CLOTH_SLEEP_STEPS		= 30;
static const int	CLOTH_SETTLE_MSEC		= 10000;	// a new cloth moves unseen for so long, or until it lies still
static const float	CLOTH_REACH				= 16.0f;	// look for things this far around the cloth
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
	collide = true;
	friction = 0.5f;
	twoSided = true;
	material = NULL;
	textureRect.Set( 0.0f, 0.0f, 1.0f, 1.0f );
	settleTime = 0;
	timeAccumulator = 0;
	stillSteps = 0;
	lastOrigin.Zero();
	lastAxis.Identity();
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

	What the cloth is made of comes from the spawn args (saved by idEntity), only its folds are written
====================
*/
void idCloth::Save( idSaveGame *savefile ) const {
	idSaveBlock block( savefile, "cloth" );
	savefile->WriteInt( numX );
	savefile->WriteInt( numY );
	for ( int i = 0; i < pos.Num(); i++ ) {
		savefile->WriteVec3( pos[i] );
		savefile->WriteVec3( prevPos[i] );
		savefile->WriteVec3( lean[i] );
	}
	savefile->WriteInt( timeAccumulator );
	savefile->WriteInt( stillSteps );
	savefile->WriteInt( settleTime );
}

/*
====================
idCloth::Restore
====================
*/
void idCloth::Restore( idRestoreGame *savefile ) {
	renderEntity.hModel = NULL;		// idEntity found some model by the name of ours
	InitCloth();

	idRestoreBlock block( savefile, "cloth" );
	if ( !block.Found() ) {
		return;
	}
	int savedX, savedY;
	savefile->ReadInt( savedX );
	savefile->ReadInt( savedY );
	if ( savedX != numX || savedY != numY ) {
		return;						// its entityDef was changed since, hang it up anew
	}
	for ( int i = 0; i < pos.Num(); i++ ) {
		savefile->ReadVec3( pos[i] );
		savefile->ReadVec3( prevPos[i] );
		savefile->ReadVec3( lean[i] );
	}
	savefile->ReadInt( timeAccumulator );
	savefile->ReadInt( stillSteps );
	savefile->ReadInt( settleTime );
	stillPos = pos;
	UpdateNormals();
	UpdateBounds();
}

/*
====================
idCloth::TearEdges

	Takes triangles away from the lower edge, a few from the sides and some out of the middle. What is left
	hangs in strips by itself, because only what shares a triangle holds together.
====================
*/
void idCloth::TearEdges( float amount, int seed ) {
	torn.SetNum( ( numX - 1 ) * ( numY - 1 ) );
	memset( torn.Ptr(), 0, torn.Num() * sizeof( torn[0] ) );
	if ( amount <= 0.0f ) {
		return;
	}

	idRandom random( seed );
	float length = random.RandomFloat();
	for ( int x = 0; x < numX - 1; x++ ) {
		// the rip wanders up and down, with a deep one now and then
		length = idMath::ClampFloat( 0.0f, 1.0f, length + random.CRandomFloat() * 0.35f );
		const bool deep = random.RandomFloat() < 0.15f;
		const int missing = idMath::FtoiFast( amount * ( deep ? 0.8f : 0.4f * length ) * 2.0f * ( numY - 1 ) );
		for ( int i = 0; i < missing && i < 2 * ( numY - 2 ); i++ ) {
			torn[ ( numY - 2 - i / 2 ) * ( numX - 1 ) + x ] |= ( i & 1 ) ? 1 : 2;
		}
	}
	for ( int y = 1; y < numY - 1; y++ ) {
		if ( random.RandomFloat() < amount * 0.6f ) {
			torn[ y * ( numX - 1 ) ] |= 1;
		}
		if ( random.RandomFloat() < amount * 0.6f ) {
			torn[ y * ( numX - 1 ) + numX - 2 ] |= 2;
		}
	}
	const int holes = idMath::FtoiFast( amount * 4.0f * random.RandomFloat() );
	for ( int i = 0; i < holes && numX > 6 && numY > 6; i++ ) {
		const int at = ( 2 + random.RandomInt( numY - 5 ) ) * ( numX - 1 ) + 1 + random.RandomInt( numX - 4 );
		torn[at] = 3;
		torn[at + 1] |= random.RandomInt( 4 );
		torn[at + numX - 1] |= random.RandomInt( 4 );
	}

	// no straight cuts
	const float moveX = 0.3f * width / ( numX - 1 );
	const float moveY = 0.3f * height / ( numY - 1 );
	for ( int i = numX; i < restLocal.Num(); i++ ) {
		restLocal[i].y += random.CRandomFloat() * moveX;
		restLocal[i].z += random.CRandomFloat() * moveY;
	}
}

/*
====================
idCloth::HasTriangle
====================
*/
bool idCloth::HasTriangle( int x, int y, int bit ) const {
	return x >= 0 && y >= 0 && x < numX - 1 && y < numY - 1 && !( torn[ y * ( numX - 1 ) + x ] & bit );
}

/*
====================
idCloth::HasEdge

	From a particle to its right neighbour, or to the one below
====================
*/
bool idCloth::HasEdge( int x, int y, int down ) const {
	return HasTriangle( x, y, 1 ) || ( down ? HasTriangle( x - 1, y, 2 ) : HasTriangle( x, y - 1, 2 ) );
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
	collide = spawnArgs.GetBool( "collide", "1" );
	friction = spawnArgs.GetFloat( "friction", "0.5" );
	twoSided = spawnArgs.GetBool( "twosided", "1" );
	material = declManager->FindMaterial( spawnArgs.GetString( "material", "_default" ) );

	textureRect = spawnArgs.GetVec4( "texture_rect", "0 0 1 1" );

	const int numParticles = numX * numY;
	restLocal.SetNum( numParticles );
	pos.SetNum( numParticles );
	prevPos.SetNum( numParticles );
	normals.SetNum( numParticles );
	invMass.SetNum( numParticles );
	lean.SetNum( numParticles );
	caught.SetNum( numParticles );
	stillPos.SetNum( numParticles );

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
		}
	}
	TearEdges( idMath::ClampFloat( 0.0f, 1.0f, spawnArgs.GetFloat( "torn" ) ), spawnArgs.GetInt( "seed" ) );

	for ( y = 0; y < numY; y++ ) {
		for ( x = 0; x < numX; x++ ) {
			const int i = Index( x, y );
			pos[i] = origin + restLocal[i] * axis;
			prevPos[i] = pos[i];
			stillPos[i] = pos[i];
			normals[i] = axis[0];
			lean[i].Zero();
			caught[i] = false;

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
			} else if ( !pin.Icmp( "hook" ) ) {
				pinned = ( y == 0 && abs( 2 * x - ( numX - 1 ) ) <= 1 );
			}
			invMass[i] = pinned ? 0.0f : 1.0f;
		}
	}

	// structural, shear and bend constraints
	constraints.Clear();
	for ( y = 0; y < numY; y++ ) {
		for ( x = 0; x < numX; x++ ) {
			const bool right = HasEdge( x, y, 0 );
			const bool down = HasEdge( x, y, 1 );
			if ( right ) {
				AddConstraint( Index( x, y ), Index( x + 1, y ), 1.0f );
			}
			if ( down ) {
				AddConstraint( Index( x, y ), Index( x, y + 1 ), 1.0f );
			}
			if ( HasTriangle( x, y, 1 ) && HasTriangle( x, y, 2 ) ) {
				AddConstraint( Index( x, y ), Index( x + 1, y + 1 ), 0.5f );
			}
			if ( HasTriangle( x, y, 1 ) || HasTriangle( x, y, 2 ) ) {
				AddConstraint( Index( x + 1, y ), Index( x, y + 1 ), 0.5f );
			}
			if ( right && HasEdge( x + 1, y, 0 ) ) {
				AddConstraint( Index( x, y ), Index( x + 2, y ), 0.2f );
			}
			if ( down && HasEdge( x, y + 1, 1 ) ) {
				AddConstraint( Index( x, y ), Index( x, y + 2 ), 0.2f );
			}
			if ( !right && !down && !HasEdge( x - 1, y, 0 ) && !HasEdge( x, y - 1, 1 ) ) {
				invMass[ Index( x, y ) ] = -1.0f;		// no triangle left at it
			}
		}
	}

	// how far each particle can get from the nearest one that is pinned
	tethers.SetNum( 0, false );
	for ( int i = 0; i < numParticles; i++ ) {
		clothTether_t tether = { i, -1, idMath::INFINITY };
		for ( int j = 0; j < numParticles && invMass[i] > 0.0f; j++ ) {
			const float length = ( restLocal[i] - restLocal[j] ).Length();
			if ( invMass[j] == 0.0f && length < tether.length ) {
				tether.pin = j;
				tether.length = length;
			}
		}
		if ( tether.pin >= 0 ) {
			tethers.Append( tether );
		}
	}

	timeAccumulator = 0;
	stillSteps = 0;
	settleTime = gameLocal.time + CLOTH_SETTLE_MSEC;
	lastOrigin = origin;
	lastAxis = axis;
	touching.Clear();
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
idCloth::IsAsleep
====================
*/
bool idCloth::IsAsleep( void ) const {
	return stillSteps >= CLOTH_SLEEP_STEPS;
}

/*
====================
idCloth::FindCaught

	Two neighbours can end up on different sides of an arm or a table leg, for example when somebody is put
	into the cloth. They would pull at each other for ever, so let them slip through until they are together again
====================
*/
void idCloth::FindCaught( void ) {
	static const float CAUGHT_LENGTH = 1.5f;		// times as long as they are
	static const float FREE_LENGTH = 1.1f;

	idList<bool> &pulled = scratch;
	pulled.SetNum( pos.Num(), false );
	for ( int i = 0; i < pos.Num(); i++ ) {
		pulled[i] = false;
	}
	for ( int i = 0; i < constraints.Num(); i++ ) {
		const clothConstraint_t &c = constraints[i];
		if ( c.stiffness < 1.0f ) {
			continue;
		}
		const float lengthSqr = ( pos[c.a] - pos[c.b] ).LengthSqr();
		if ( lengthSqr > Square( CAUGHT_LENGTH * c.restLength ) ) {
			caught[c.a] = caught[c.b] = true;
		}
		if ( lengthSqr > Square( FREE_LENGTH * c.restLength ) ) {
			pulled[c.a] = pulled[c.b] = true;
		}
	}
	for ( int i = 0; i < pos.Num(); i++ ) {
		if ( caught[i] && !pulled[i] ) {
			// not while it is inside of something, that would push it back to where it was caught
			idVec3 start = pos[i];
			idVec3 end = pos[i];
			caught[i] = touching.PushConvex( start, end, 0.0f, 0.0f );
		}
	}
}

/*
====================
idCloth::HoldTethers

	Somebody can walk further than the curtain in front of them is long. The pins are stronger, so it
	slides off them
====================
*/
void idCloth::HoldTethers( void ) {
	static const float TETHER_GIVE = 1.1f;

	for ( int i = 0; i < tethers.Num(); i++ ) {
		const clothTether_t &tether = tethers[i];
		const idVec3 delta = pos[tether.particle] - pos[tether.pin];
		const float most = tether.length * TETHER_GIVE;
		const float lengthSqr = delta.LengthSqr();
		if ( lengthSqr > Square( most ) ) {
			pos[tether.particle] = pos[tether.pin] + delta * ( most * idMath::InvSqrt( lengthSqr ) );
			caught[tether.particle] = true;
		}
	}
}

/*
====================
idCloth::Collide
====================
*/
void idCloth::Collide( void ) {
	// The middle of each square first, otherwise an arm or the corner of a table fits through the mesh
	if ( touching.Num() > 0 ) {
		for ( int y = 0; y < numY - 1; y++ ) {
			for ( int x = 0; x < numX - 1; x++ ) {
				const int missing = torn[ y * ( numX - 1 ) + x ];
				if ( missing == 3 ) {
					continue;
				}
				// the first two are the diagonal, which one triangle alone has as well
				const int corners[4] = { Index( x + 1, y ), Index( x, y + 1 ), Index( x, y ), Index( x + 1, y + 1 ) };
				const int numCorners = missing ? 2 : 4;
				idVec3 start = vec3_origin;
				idVec3 end = vec3_origin;
				float free = 0.0f;
				bool slips = false;
				for ( int c = 0; c < numCorners; c++ ) {
					start += prevPos[ corners[c] ] * ( 1.0f / numCorners );
					end += pos[ corners[c] ] * ( 1.0f / numCorners );
					free += invMass[ corners[c] ];
					slips |= caught[ corners[c] ];
				}
				const idVec3 oldStart = start;
				const idVec3 oldEnd = end;
				if ( free == 0.0f || slips || !touching.PushConvex( start, end, CLOTH_THICKNESS, friction ) ) {
					continue;
				}
				// the pinned corners stay, so the others move more
				const float share = Min( numCorners / free, 2.0f );
				for ( int c = 0; c < numCorners; c++ ) {
					pos[ corners[c] ] += ( end - oldEnd ) * ( share * invMass[ corners[c] ] );
					prevPos[ corners[c] ] += ( start - oldStart ) * ( share * invMass[ corners[c] ] );
				}
			}
		}
	}

	for ( int i = 0; i < pos.Num(); i++ ) {
		if ( invMass[i] > 0.0f ) {
			touching.Push( prevPos[i], pos[i], lean[i], CLOTH_THICKNESS, friction, !caught[i] );
		}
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
	const float keep = 1.0f - damping / iterations;

	// integrate
	for ( i = 0; i < numParticles; i++ ) {
		if ( invMass[i] < 0.0f ) {
			pos[i] = prevPos[i] = pos[ numX / 2 ];		// torn off, only kept so that the grid stays one
			continue;
		}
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

	// Relax the distance constraints. Every other time backwards: what holds the cloth can be at any
	// side of it, and a pull only gets far in the direction of the loop
	const int numConstraints = constraints.Num();
	for ( it = 0; it < 2; it++ ) {
		for ( i = 0; i < numConstraints; i++ ) {
			const clothConstraint_t &c = constraints[it ? numConstraints - 1 - i : i];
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

	if ( collide && g_clothCollision.GetBool() ) {
		FindCaught();
		HoldTethers();
		Collide();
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
		stillSteps = 0;
	} else {
		// nobody can see it: don't spend time on it, and don't catch up later
		if ( gameLocal.time >= settleTime && !gameLocal.InPlayerPVS( this ) ) {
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

		// wake up if the entity moved, or anything close by
		const idVec3 &origin = GetPhysics()->GetOrigin();
		const idMat3 &axis = GetPhysics()->GetAxis();
		if ( wind != vec3_origin || origin != lastOrigin || axis != lastAxis ) {
			stillSteps = 0;
		}
		lastOrigin = origin;
		lastAxis = axis;
		if ( collide && g_clothCollision.GetBool() ) {
			idBounds worldBounds;
			worldBounds.FromTransformedBounds( localBounds, origin, axis );
			if ( touching.Gather( worldBounds.Expand( CLOTH_REACH ), this ) ) {
				stillSteps = 0;
			}
		} else if ( touching.Num() > 0 ) {
			touching.Clear();
			stillSteps = 0;
		}
		if ( IsAsleep() ) {
			settleTime = 0;
			timeAccumulator -= steps * CLOTH_STEP_MSEC;
			return;
		}

		for ( int s = 0; s < steps; s++ ) {
			timeAccumulator -= CLOTH_STEP_MSEC;
			for ( int part = 0; part < iterations; part++ ) {
				touching.SetStep( ( s + (float)part / iterations ) / steps, ( s + (float)( part + 1 ) / iterations ) / steps );
				Step( CLOTH_STEP_MSEC * 0.001f / iterations, MS2SEC( gameLocal.time - timeAccumulator ) );
			}
			UpdateNormals();

			// not by its speed: folds may tremble for ever where several things push them
			stillSteps++;
			for ( int i = 0; i < pos.Num(); i++ ) {
				if ( ( pos[i] - stillPos[i] ).LengthSqr() > Square( CLOTH_STILL ) ) {
					stillSteps = 0;
					stillPos = pos;
					break;
				}
			}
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
				v->st[0] = textureRect[0] + ( textureRect[2] - textureRect[0] ) * ( 0.5f - restLocal[i].y / width );
				v->st[1] = textureRect[1] + ( textureRect[3] - textureRect[1] ) * ( -restLocal[i].z / height );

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
				// on the other side the same corners the other way round
				const int second = ( side == 0 ) ? i01 : i10;
				const int third = ( side == 0 ) ? i10 : i01;
				if ( HasTriangle( x, y, 1 ) ) {
					tris->indexes[ tris->numIndexes++ ] = i00;
					tris->indexes[ tris->numIndexes++ ] = second;
					tris->indexes[ tris->numIndexes++ ] = third;
				}
				if ( HasTriangle( x, y, 2 ) ) {
					tris->indexes[ tris->numIndexes++ ] = i11;
					tris->indexes[ tris->numIndexes++ ] = third;
					tris->indexes[ tris->numIndexes++ ] = second;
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

/*
====================
idCloth::Test_f

	Hangs a cloth up where the player looks, in any level
====================
*/
void idCloth::Test_f( const idCmdArgs &args ) {
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( !player || !gameLocal.CheatsOk() ) {
		return;
	}
	const idStr kind = args.Argc() > 1 ? args.Argv( 1 ) : "curtain";
	const bool sheet = !kind.Icmp( "sheet" );
	const bool coat = !kind.Icmp( "coat" );
	if ( !sheet && !coat && kind.Icmp( "curtain" ) != 0 ) {
		gameLocal.Printf( "usage: testCloth [curtain|sheet|coat] [material]\n" );
		return;
	}

	trace_t trace;
	const idVec3 eye = player->GetEyePosition();
	const idAngles view = player->viewAngles;
	gameLocal.clip.TracePoint( trace, eye, eye + view.ToForward() * ( sheet ? 200.0f : 90.0f ), MASK_SOLID | CONTENTS_BODY | CONTENTS_CORPSE, player );
	idVec3 origin = trace.endpos + trace.c.normal * ( trace.fraction < 1.0f ? 2.0f : 0.0f );

	idDict dict;
	dict.Set( "classname", "func_static" );
	dict.Set( "spawnclass", "idCloth" );
	dict.Set( "material", args.Argc() > 2 ? args.Argv( 2 ) : "models/mapobjects/tables/cot/cot" );
	dict.Set( "segments_x", coat ? "10" : "18" );
	dict.Set( "segments_y", coat ? "16" : "18" );
	const float width = coat ? 26.0f : 72.0f;
	const float height = coat ? 42.0f : sheet ? 72.0f : 92.0f;
	dict.SetFloat( "width", width );
	dict.SetFloat( "height", height );
	idAngles angles( 0.0f, view.yaw + 180.0f, 0.0f );
	float up = coat ? 20.0f : 100.0f;
	if ( sheet ) {
		// lies flat in the air and falls on what the player looks at
		dict.Set( "pin", "none" );
		angles.Set( 90.0f, view.yaw, 0.0f );
		up = 40.0f;
	} else if ( coat ) {
		dict.Set( "pin", "hook" );
	}
	gameLocal.clip.TracePoint( trace, origin, origin + idVec3( 0.0f, 0.0f, up ), MASK_SOLID, player );
	origin = trace.endpos;
	if ( !sheet && !coat ) {
		gameLocal.clip.TracePoint( trace, origin, origin - idVec3( 0.0f, 0.0f, 2.0f * height ), MASK_SOLID, player );
		origin.z = Min( origin.z, trace.endpos.z + height + 2.0f );		// ends above the floor
	}
	dict.SetMatrix( "rotation", angles.ToMat3() );
	if ( sheet ) {
		origin += angles.ToMat3()[2] * ( 0.5f * height );
	}
	dict.SetVector( "origin", origin );

	idEntity *ent;
	if ( gameLocal.SpawnEntityDef( dict, &ent ) ) {
		gameLocal.Printf( "%s is at %s\n", ent->GetName(), origin.ToString( 0 ) );
	}
}
