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

#include "sys/platform.h"
#include "cm/CollisionModel.h"
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"

#include "Entity.h"
#include "Actor.h"
#include "Player.h"
#include "Game_local.h"
#include "Gore.h"
#include "BloodFluid.h"

// Code Modification - Blood Fluid: See BloodFluid.h for the description.
idBloodFluid	bloodFluid;

static idCVar g_bloodFluid( "g_bloodFluid", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"wounds pour 3D blood that flows over the level and leaves decals where it touches (needs g_gore and the gore pack)" );
static idCVar g_bloodFluidAmount( "g_bloodFluidAmount", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: how much comes out of a wound; g_gore raises it too", 0.0f, 10.0f );
static idCVar g_bloodFluidMaxParticles( "g_bloodFluidMaxParticles", "8192", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"3D blood: most particles at a time; wounds bleed less when it gets full", 256, 65536 );
static idCVar g_bloodFluidMaxMsec( "g_bloodFluidMaxMsec", "8", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: when a step takes its threads longer than this, the particle limit goes down by itself", 1.0f, 50.0f );
static idCVar g_bloodFluidDryTime( "g_bloodFluidDryTime", "8", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: seconds blood that lies still stays 3D before only its decal is left", 0.5f, 120.0f );
static idCVar g_bloodFluidDetail( "g_bloodFluidDetail", "0.8", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: size of a cell of the surface mesh in units; smaller is smoother and costs more", 0.5f, 2.0f );
static idCVar g_bloodFluidMaxDecals( "g_bloodFluidMaxDecals", "10", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"3D blood: most decals made per frame; more wait their turn", 0, 256 );
static idCVar g_bloodFluidDebug( "g_bloodFluidDebug", "0", CVAR_GAME | CVAR_BOOL,
	"3D blood: prints particles, vertices and time once per second" );

static const char *	FLUID_MATERIAL			= "d3remaster/gore/fluid";
static const float	FLUID_PARTICLES_PER_FLOW = 26.0f;	// per second and unit of flow
static const float	FLUID_BURST_PARTICLES	= 22.0f;	// per unit of amount
static const float	FLUID_MAX_FLOW			= 14.0f;
static const float	FLUID_VIEW_DISTANCE		= 2048.0f;
static const float	FLUID_MAX_STEP			= 1.0f / 30.0f;	// longer frames slow the blood down instead

/*
================
idBloodFluid::idBloodFluid
================
*/
idBloodFluid::idBloodFluid( void ) {
	service = NULL;
	serviceChecked = false;
	running = false;
	material = NULL;
	rnd.SetSeed( 0xb100d );
	lastTime = -1;
	pendingTime = 0.0f;
	nextBodyRun = 0;
	nextReport = 0;
}

/*
================
idBloodFluid::Enabled
================
*/
bool idBloodFluid::Enabled( void ) {
	return idGoreManager::Enabled() && g_bloodFluid.GetBool() && g_bloodFluidAmount.GetFloat() > 0.0f;
}

/*
================
idBloodFluid::Clear
================
*/
void idBloodFluid::Clear( void ) {
	// the render entities point at the service's models: they go first
	for ( int i = 0; i < surfaceDefs.Num(); i++ ) {
		if ( surfaceDefs[i] >= 0 && gameRenderWorld ) {
			gameRenderWorld->FreeEntityDef( surfaceDefs[i] );
		}
	}
	surfaceDefs.Clear();
	surfaceBounds.Clear();
	wounds.Clear();
	emits.Clear();
	stains.Clear();
	meshes.Clear();
	colliders.Clear();
	if ( running ) {
		service->Reset();
	}
	running = false;
	lastTime = -1;
	pendingTime = 0.0f;
	nextBodyRun = 0;
	nextReport = 0;
}

/*
================
FluidTriangles

The solid triangles of a collision model; returns their number
================
*/
static int FluidTriangles( cmHandle_t handle, idList<float> &points, int &numPoints, idList<int> &indexes, idList<const idMaterial *> &materials ) {
	numPoints = 0;
	const int count = collisionModelManager->GetModelTriangles( handle, CONTENTS_SOLID, numPoints, NULL, 0, NULL, NULL, 0 );
	if ( count <= 0 || numPoints <= 0 ) {
		return 0;
	}
	points.SetNum( numPoints * 3 );
	indexes.SetNum( count * 3 );
	materials.SetNum( count );
	const int maxPoints = numPoints;
	return Min( count, collisionModelManager->GetModelTriangles( handle, CONTENTS_SOLID, numPoints, points.Ptr(), maxPoints, indexes.Ptr(), materials.Ptr(), count ) );
}

/*
================
idBloodFluid::Start

Gives the level to the engine's fluid. Done in the first frame of a map, not with the first wound, so it is
part of the load time.
================
*/
bool idBloodFluid::Start( void ) {
	if ( running ) {
		return true;
	}
	if ( !serviceChecked ) {
		serviceChecked = true;
		if ( !cvarSystem->GetCVarInteger( "net_serverDedicated" ) ) {
			idFluidService *( *getService )( void ) = NULL;
			if ( common->GetAdditionalFunction( idCommon::FT_FluidService, (idCommon::FunctionPointer *)&getService, NULL ) && getService ) {
				service = getService();
				if ( service && service->Version() != FLUID_SERVICE_VERSION ) {
					service = NULL;
				}
			}
			material = declManager->FindMaterial( FLUID_MATERIAL, false );
			if ( service && ( !material || material->TestMaterialFlag( MF_DEFAULTED ) ) ) {
				gameLocal.Printf( "blood fluid is off: material %s is missing (gore pack zz_d3remaster_gore.pk4 not installed or too old)\n", FLUID_MATERIAL );
				service = NULL;
			}
		}
	}
	if ( !service || !gameRenderWorld ) {
		return false;
	}
	service->Reset();
	idList<float> points;
	idList<int> indexes;
	idList<const idMaterial *> materials;
	int numPoints;
	const int numTriangles = FluidTriangles( 0, points, numPoints, indexes, materials );
	idList<byte> flags;
	flags.SetNum( numTriangles );
	for ( int i = 0; i < numTriangles; i++ ) {
		// sky: blood that reaches it is gone, like shots
		flags[i] = materials[i] && ( materials[i]->GetSurfaceFlags() & SURF_NOIMPACT ) ? 1 : 0;
	}
	if ( numTriangles > 0 ) {
		service->SetWorld( points.Ptr(), numPoints, indexes.Ptr(), flags.Ptr(), numTriangles );
	}
	running = true;
	return true;
}

/*
================
idBloodFluid::WoundTransform

Where the space a wound is stored in is now
================
*/
bool idBloodFluid::WoundTransform( idEntity *ent, jointHandle_t joint, idVec3 &origin, idMat3 &axis ) const {
	if ( !ent ) {
		origin.Zero();
		axis.Identity();
		return true;
	}
	if ( ent->IsHidden() ) {
		return false;
	}
	idAnimator *animator = joint != INVALID_JOINT ? ent->GetAnimator() : NULL;
	if ( animator && joint < animator->NumJoints() ) {
		// same transform as idAnimatedEntity::UpdateDamageEffects()
		const renderEntity_t *re = ent->GetRenderEntity();
		if ( !animator->GetJointTransform( joint, gameLocal.time, origin, axis ) ) {
			return false;
		}
		axis *= re->axis;
		origin = re->origin + origin * re->axis;
		return true;
	}
	origin = ent->GetPhysics()->GetOrigin();
	axis = ent->GetPhysics()->GetAxis();
	return true;
}

/*
================
idBloodFluid::AddWound
================
*/
void idBloodFluid::AddWound( const bloodWound_t &in ) {
	if ( !Enabled() || in.flow <= 0.0f || in.seconds <= 0.0f || !Start() ) {
		return;
	}
	idVec3 origin;
	idMat3 axis;
	if ( !WoundTransform( in.ent, in.joint, origin, axis ) ) {
		return;
	}
	idVec3 dir = in.dir;
	if ( dir.Normalize() < 0.001f ) {
		dir.Set( 0.0f, 0.0f, 1.0f );
	}
	// joints can be scaled (a severed limb is a joint scaled to nothing); then only the wound's place is kept
	idVec3 localOrigin, localDir;
	const float det = idMath::Fabs( axis.Determinant() );
	if ( det < 0.5f || det > 2.0f ) {
		axis.Identity();
	}
	axis.ProjectVector( in.origin - origin, localOrigin );
	axis.ProjectVector( dir, localDir );

	int onEntity = 0;
	int weakest = -1, weakestOnEntity = -1;
	for ( int i = 0; i < wounds.Num(); i++ ) {
		fluidWound_t &w = wounds[i];
		if ( w.ent.GetEntity() == in.ent && w.attached == ( in.ent != NULL ) ) {
			if ( w.joint == in.joint && ( w.localOrigin - localOrigin ).Length() < Max( w.radius, in.radius ) ) {
				// Shot again in the same place: one bigger wound, not two streams in each other.
				w.flow = Min( Max( w.flow, in.flow ) + 0.4f * Min( w.flow, in.flow ), FLUID_MAX_FLOW );
				w.radius = Max( w.radius, in.radius );
				w.left = Max( w.left, in.seconds );
				w.total = Max( w.left, 0.1f );
				w.localDir = localDir;
				return;
			}
			onEntity++;
			if ( in.ent && ( weakestOnEntity < 0 || w.flow * w.left < wounds[weakestOnEntity].flow * wounds[weakestOnEntity].left ) ) {
				weakestOnEntity = i;
			}
		}
		if ( weakest < 0 || w.flow * w.left < wounds[weakest].flow * wounds[weakest].left ) {
			weakest = i;
		}
	}
	if ( weakestOnEntity >= 0 && onEntity >= MAX_WOUNDS_PER_ENTITY ) {
		wounds.RemoveIndex( weakestOnEntity );
	} else if ( wounds.Num() >= MAX_WOUNDS ) {
		wounds.RemoveIndex( weakest );
	}

	fluidWound_t &w = wounds.Alloc();
	w.ent = in.ent;
	w.attached = in.ent != NULL;
	w.joint = in.joint;
	w.localOrigin = localOrigin;
	w.localDir = localDir;
	w.lastOrigin = in.origin;
	w.radius = idMath::ClampFloat( 0.3f, 12.0f, in.radius );
	w.flow = Min( in.flow, FLUID_MAX_FLOW );
	w.total = w.left = in.seconds;
	w.phase = rnd.RandomFloat();
	w.fraction = 0.0f;
}

/*
================
idBloodFluid::Burst
================
*/
void idBloodFluid::Burst( const idVec3 &origin, const idVec3 &dir, float spread, float speed, float amount ) {
	if ( !Enabled() || amount <= 0.0f || !Start() ) {
		return;
	}
	const float scale = g_bloodFluidAmount.GetFloat() * idMath::Sqrt( goreManager.Amount() );
	const int count = idMath::FtoiFast( Min( amount, 60.0f ) * FLUID_BURST_PARTICLES * scale );
	AddEmit( origin, dir, vec3_zero, 1.0f + idMath::Sqrt( Min( amount, 60.0f ) ), spread, speed, idMath::ClampInt( 1, g_bloodFluidMaxParticles.GetInteger() / 4, count ) );
}

/*
================
idBloodFluid::MoveWounds
================
*/
void idBloodFluid::MoveWounds( idEntity *from, idEntity *to, const idList<jointHandle_t> &joints ) {
	if ( !from || !to ) {
		return;
	}
	for ( int i = 0; i < wounds.Num(); i++ ) {
		if ( wounds[i].attached && wounds[i].ent.GetEntity() == from && joints.FindIndex( wounds[i].joint ) >= 0 ) {
			wounds[i].ent = to;
		}
	}
}

/*
================
idBloodFluid::RemoveWounds
================
*/
void idBloodFluid::RemoveWounds( idEntity *ent, jointHandle_t joint ) {
	for ( int i = wounds.Num() - 1; ent && i >= 0; i-- ) {
		if ( wounds[i].attached && wounds[i].ent.GetEntity() == ent && wounds[i].joint == joint ) {
			wounds.RemoveIndex( i );
		}
	}
}

/*
================
idBloodFluid::Test
================
*/
void idBloodFluid::Test( const idVec3 &origin, const idVec3 &dir, float flow, float seconds ) {
	bloodWound_t w;
	w.ent = NULL;
	w.joint = INVALID_JOINT;
	w.origin = origin;
	w.dir = dir;
	w.radius = 1.0f + 0.4f * flow;
	w.flow = flow;
	w.seconds = seconds;
	const int before = wounds.Num();
	AddWound( w );
	gameLocal.Printf( "blood fluid: %s\n", wounds.Num() > before ? "wound added" : "no wound added (g_gore or g_bloodFluid off, engine or gore pack too old, or already one there)" );
}

/*
================
idBloodFluid::AddEmit
================
*/
void idBloodFluid::AddEmit( const idVec3 &origin, const idVec3 &dir, const idVec3 &velocity, float radius, float spread, float speed, int count ) {
	if ( count <= 0 || emits.Num() >= MAX_EMITS ) {
		return;
	}
	fluidEmit_t &e = emits.Alloc();
	for ( int i = 0; i < 3; i++ ) {
		e.origin[i] = origin[i];
		e.dir[i] = dir[i];
		e.baseVelocity[i] = velocity[i];
	}
	e.radius = radius;
	e.spread = idMath::ClampFloat( 0.0f, 1.0f, spread );
	e.speed = speed;
	e.count = count;
}

/*
================
idBloodFluid::ThinkWounds
================
*/
void idBloodFluid::ThinkWounds( float dt ) {
	const float amount = g_bloodFluidAmount.GetFloat() * idMath::Sqrt( goreManager.Amount() );
	for ( int i = wounds.Num() - 1; i >= 0; i-- ) {
		fluidWound_t &w = wounds[i];
		idEntity *ent = w.ent.GetEntity();
		w.left -= dt;
		if ( w.left <= 0.0f || ( w.attached && !ent ) ) {
			wounds.RemoveIndex( i );
			continue;
		}
		idVec3 origin;
		idMat3 axis;
		if ( !WoundTransform( ent, w.joint, origin, axis ) ) {
			continue;	// hidden for now
		}
		const float det = idMath::Fabs( axis.Determinant() );
		if ( det < 0.5f || det > 2.0f ) {
			axis.Identity();
		}
		const idVec3 pos = origin + w.localOrigin * axis;
		idVec3 dir = w.localDir * axis;
		dir.Normalize();
		idVec3 velocity = ( pos - w.lastOrigin ) * ( 1.0f / dt );
		w.lastOrigin = pos;
		if ( velocity.LengthSqr() > Square( 800.0f ) ) {
			velocity.Zero();	// teleported
		}

		// A beating heart pumps: jets that rise and fall. Without one the wound only empties itself.
		const bool alive = ent && ent->health > 0;
		w.phase += dt * ( alive ? 1.7f : 0.6f );
		w.phase -= idMath::Floor( w.phase );
		const float beat = idMath::Sin( w.phase * idMath::TWO_PI );
		const float pulse = alive ? 0.55f + 0.75f * Max( 0.0f, beat ) : 0.6f + 0.15f * beat;
		const float fade = idMath::Sqrt( idMath::ClampFloat( 0.0f, 1.0f, w.left / w.total ) );

		w.fraction += w.flow * FLUID_PARTICLES_PER_FLOW * amount * pulse * fade * dt;
		const int count = idMath::FtoiFast( w.fraction );
		if ( count > 0 ) {
			w.fraction -= count;
			const float speed = ( 50.0f + 55.0f * idMath::Sqrt( w.flow ) ) * pulse * ( 0.35f + 0.65f * fade );
			AddEmit( pos + dir * 0.5f, dir, velocity, w.radius * 0.6f, 0.16f, speed, count );
		}
	}
}

/*
================
idBloodFluid::UpdateSurfaces

One render entity per piece of the surface
================
*/
void idBloodFluid::UpdateSurfaces( const fluidSurface_t *surfaces, int numSurfaces ) {
	for ( int i = 0; i < numSurfaces; i++ ) {
		const fluidSurface_t &s = surfaces[i];
		while ( surfaceDefs.Num() <= s.index ) {
			surfaceDefs.Append( -1 );
			surfaceBounds.Append( bounds_zero );
		}
		if ( !s.model ) {
			if ( surfaceDefs[s.index] >= 0 ) {
				gameRenderWorld->FreeEntityDef( surfaceDefs[s.index] );
				surfaceDefs[s.index] = -1;
			}
			continue;
		}
		renderEntity_t re;
		memset( (void *)&re, 0, sizeof( re ) );
		re.hModel = s.model;
		re.axis.Identity();
		re.bounds[0].Set( s.mins[0], s.mins[1], s.mins[2] );
		re.bounds[1].Set( s.maxs[0], s.maxs[1], s.maxs[2] );
		re.shaderParms[SHADERPARM_RED] = re.shaderParms[SHADERPARM_GREEN] = re.shaderParms[SHADERPARM_BLUE] = re.shaderParms[SHADERPARM_ALPHA] = 1.0f;
		// The model pointer stays the same when its mesh changes; without a difference the renderer would
		// take the update for a repeat and keep the old one.
		re.shaderParms[6] = (float)s.generation;
		// Thin, close to what it lies on and new in most frames: its shadow would cost more than it shows.
		re.noShadow = true;
		surfaceBounds[s.index] = re.bounds;
		if ( surfaceDefs[s.index] >= 0 ) {
			gameRenderWorld->UpdateEntityDef( surfaceDefs[s.index], &re );
		} else {
			surfaceDefs[s.index] = gameRenderWorld->AddEntityDef( &re );
		}
	}
}

/*
================
idBloodFluid::ThinkStains
================
*/
void idBloodFluid::ThinkStains( void ) {
	int budget = g_bloodFluidMaxDecals.GetInteger();
	int done = 0;
	for ( ; done < stains.Num() && budget > 0; done++ ) {
		const fluidStain_t &s = stains[done];
		const idVec3 pos( s.pos[0], s.pos[1], s.pos[2] );
		const idVec3 normal( s.normal[0], s.normal[1], s.normal[2] );
		idEntity *ent = s.collider >= 0 && ( s.collider >> 8 ) < MAX_GENTITIES ? gameLocal.entities[s.collider >> 8] : NULL;
		if ( ent && ent->IsType( idAFEntity_Base::Type ) ) {
			// a body: a run over its skin now and then, moving with it
			if ( gameLocal.time >= nextBodyRun ) {
				nextBodyRun = gameLocal.time + 200;
				goreManager.FluidBodyStain( ent, pos, -normal );
				budget--;
			}
			continue;
		}
		goreManager.FluidStain( pos, normal, s.size );
		budget--;
	}
	if ( done >= stains.Num() ) {
		stains.SetNum( 0, false );
	} else if ( done > 0 ) {
		const int left = stains.Num() - done;
		for ( int i = 0; i < left; i++ ) {
			stains[i] = stains[i + done];
		}
		stains.SetNum( left, false );
	}
}

/*
================
idBloodFluid::MeshForModel
================
*/
int idBloodFluid::MeshForModel( cmHandle_t handle ) {
	for ( int i = 0; i < meshes.Num(); i++ ) {
		if ( meshes[i].handle == handle ) {
			return meshes[i].mesh;
		}
	}
	idList<float> points;
	idList<int> indexes;
	idList<const idMaterial *> materials;
	int numPoints;
	const int numTriangles = FluidTriangles( handle, points, numPoints, indexes, materials );
	fluidMesh_t m;
	m.handle = handle;
	m.mesh = numTriangles > 0 ? service->AddMesh( points.Ptr(), numPoints, indexes.Ptr(), numTriangles ) : 0;
	meshes.Append( m );
	return m.mesh;
}

typedef struct fluidCandidate_s {
	idClipModel *		clip;
	float				dist;
} fluidCandidate_t;

static int FluidCompareCandidates( const fluidCandidate_t *a, const fluidCandidate_t *b ) {
	return a->dist < b->dist ? -1 : ( a->dist > b->dist ? 1 : 0 );
}

/*
================
idBloodFluid::FindColliders

Doors, lifts, static models and corpses near the blood. Living monsters are left out: their clip model is one
upright box around the whole body, and blood running down the air around them would look worse than none.
================
*/
void idBloodFluid::FindColliders( const idVec3 &viewOrigin ) {
	colliders.SetNum( 0, false );
	idBounds all;
	all.Clear();
	for ( int i = 0; i < surfaceDefs.Num(); i++ ) {
		if ( surfaceDefs[i] >= 0 ) {
			all.AddBounds( surfaceBounds[i] );
		}
	}
	for ( int i = 0; i < emits.Num(); i++ ) {
		all.AddPoint( idVec3( emits[i].origin[0], emits[i].origin[1], emits[i].origin[2] ) );
	}
	if ( all.IsCleared() ) {
		return;
	}
	all.ExpandSelf( 24.0f );

	idClipModel *list[MAX_GENTITIES];
	const int num = gameLocal.clip.ClipModelsTouchingBounds( all, CONTENTS_SOLID | CONTENTS_CORPSE, list, MAX_GENTITIES );
	idList<fluidCandidate_t> candidates;
	candidates.SetGranularity( 128 );
	for ( int i = 0; i < num; i++ ) {
		idClipModel *clip = list[i];
		idEntity *ent = clip->GetEntity();
		if ( !ent || ent->entityNumber == ENTITYNUM_WORLD || ent->IsHidden() || ent->IsType( idPlayer::Type ) || clip->IsRenderModel() ) {
			continue;
		}
		if ( ent->IsType( idActor::Type ) && !( clip->GetContents() & CONTENTS_CORPSE ) ) {
			continue;
		}
		// the box around all blood can span half the level: only what touches a piece of the surface counts
		const idBounds bounds = clip->GetAbsBounds().Expand( 24.0f );
		bool touches = false;
		for ( int k = 0; k < surfaceDefs.Num() && !touches; k++ ) {
			touches = surfaceDefs[k] >= 0 && bounds.IntersectsBounds( surfaceBounds[k] );
		}
		for ( int k = 0; k < emits.Num() && !touches; k++ ) {
			touches = bounds.ContainsPoint( idVec3( emits[k].origin[0], emits[k].origin[1], emits[k].origin[2] ) );
		}
		if ( touches ) {
			fluidCandidate_t c;
			c.clip = clip;
			c.dist = ( clip->GetAbsBounds().GetCenter() - viewOrigin ).LengthSqr();
			candidates.Append( c );
		}
	}
	candidates.Sort( FluidCompareCandidates );

	for ( int i = 0; i < candidates.Num() && colliders.Num() < FLUID_MAX_COLLIDERS; i++ ) {
		const idClipModel *clip = candidates[i].clip;
		fluidCollider_t c;
		memset( &c, 0, sizeof( c ) );
		c.id = ( clip->GetEntity()->entityNumber << 8 ) | ( clip->GetId() & 255 );
		idVec3 origin = clip->GetOrigin();
		const idMat3 &axis = clip->GetAxis();
		if ( clip->IsTraceModel() ) {
			const idBounds &b = clip->GetBounds();
			origin += b.GetCenter() * axis;
			// limbs are rounder than their boxes; blood on a slightly smaller box stays closer to the skin
			const idVec3 half = ( b[1] - b[0] ) * ( ( clip->GetContents() & CONTENTS_CORPSE ) ? 0.42f : 0.5f );
			for ( int k = 0; k < 3; k++ ) {
				c.halfExtents[k] = half[k];
			}
		} else {
			c.mesh = MeshForModel( clip->Handle() );
			if ( !c.mesh ) {
				continue;
			}
		}
		for ( int k = 0; k < 3; k++ ) {
			c.origin[k] = origin[k];
			for ( int j = 0; j < 3; j++ ) {
				c.axis[k * 3 + j] = axis[k][j];
			}
		}
		colliders.Append( c );
	}
}

/*
================
idBloodFluid::Think
================
*/
void idBloodFluid::Think( void ) {
	if ( !Enabled() ) {
		if ( running ) {
			Clear();
		}
		return;
	}
	if ( !gameLocal.isNewFrame || !Start() ) {
		return;
	}
	if ( lastTime < 0 || gameLocal.time < lastTime ) {
		lastTime = gameLocal.time;
	}
	const float dt = Min( MS2SEC( gameLocal.time - lastTime ), 0.1f );
	lastTime = gameLocal.time;
	if ( dt <= 0.0f ) {
		return;
	}
	pendingTime = Min( pendingTime + dt, FLUID_MAX_STEP );
	ThinkWounds( dt );
	ThinkStains();

	// the blood is a frame behind the game: what the threads worked on while the last frame was drawn
	const fluidSurface_t *surfaces;
	const fluidStain_t *newStains;
	int numSurfaces, numStains;
	if ( !service->Collect( &surfaces, &numSurfaces, &newStains, &numStains ) ) {
		return;		// still busy: the game never waits for blood
	}
	UpdateSurfaces( surfaces, numSurfaces );
	for ( int i = 0; i < numStains && stains.Num() < MAX_STAINS; i++ ) {
		stains.Append( newStains[i] );
	}

	idVec3 view = vec3_origin;
	idPlayer *player = gameLocal.GetLocalPlayer();
	if ( player && player->GetRenderView() ) {
		view = player->GetRenderView()->vieworg;
	}
	FindColliders( view );

	fluidSettings_t settings;
	memset( &settings, 0, sizeof( settings ) );
	const idVec3 &gravity = gameLocal.GetGravity();
	for ( int i = 0; i < 3; i++ ) {
		settings.gravity[i] = gravity[i];
	}
	settings.maxParticles = g_bloodFluidMaxParticles.GetInteger();
	settings.maxSurfaces = 96;
	settings.maxMsec = g_bloodFluidMaxMsec.GetFloat();
	settings.drySeconds = g_bloodFluidDryTime.GetFloat();
	settings.cellSize = g_bloodFluidDetail.GetFloat();
	settings.viewDistance = FLUID_VIEW_DISTANCE;
	settings.material = material;
	service->Step( pendingTime, settings, view.ToFloatPtr(), emits.Ptr(), emits.Num(), colliders.Ptr(), colliders.Num() );
	pendingTime = 0.0f;
	emits.SetNum( 0, false );

	if ( g_bloodFluidDebug.GetBool() && gameLocal.time >= nextReport ) {
		nextReport = gameLocal.time + 1000;
		fluidStats_t st;
		service->GetStats( st );
		gameLocal.Printf( "blood fluid: %d particles (%d moving, limit %d), %d verts in %d meshes, %.2f ms on its threads, %d wounds, %d colliders, %d stains waiting\n",
			st.particles, st.awake, st.limit, st.verts, st.surfaces, st.msec, wounds.Num(), colliders.Num(), stains.Num() );
	}
}
// End of Code Modification - Blood Fluid
