/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"
#include <chrono>
#include "cm/CollisionModel.h"
#include "framework/DeclManager.h"
#include "renderer/ModelManager.h"

#include "Entity.h"
#include "Actor.h"
#include "Player.h"
#include "Game_local.h"
#include "Gore.h"
#include "BloodFluid.h"
#include "BloodTracks.h"


// Code Modification - Blood Fluid: See BloodFluid.h for the description.
idBloodFluid	bloodFluid( BLOOD_RED );
static idBloodFluid greenFluid( BLOOD_GREEN );

static idCVar g_bloodFluid( "g_bloodFluid", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_BOOL,
	"wounds pour 3D blood that flows over the level and leaves decals where it touches (needs g_gore and the gore pack)" );
// Code Modification - Liquid Blood Only: these four have new names because their old ones are saved in every config
// that ran a build with other defaults, and a saved value wins over a new default. g_bloodFluidPour was Volume 1 and
// MaxDrops was Limit 16384: the user wanted less, about as much blood as in Killing Floor 2 (2026-12-24).
static idCVar g_bloodFluidPour( "g_bloodFluidPour", "0.5", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: how much comes out of a wound; g_gore raises it too", 0.0f, 10.0f );
static idCVar g_bloodFluidMaxDrops( "g_bloodFluidMaxDrops", "8192", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"3D blood: most particles at a time; when it gets full, the oldest resting blood dries up at once", 256, 65536 );
static idCVar g_bloodFluidStepTime( "g_bloodFluidStepTime", "10", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: when a step takes its threads longer than this, the particle limit goes down by itself", 1.0f, 50.0f );
// End of Code Modification - Liquid Blood Only
// Code Modification - Arterial Spray: g_bloodFluidStayTime was g_bloodFluidDryTime 8; new name for the same reason as above
static idCVar g_bloodFluidJets( "g_bloodFluidJets", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: strength of the pulsing sprays out of wounds, 0 = wounds only pour", 0.0f, 3.0f );
static idCVar g_bloodFluidWeaken( "g_bloodFluidWeaken", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: how fast the spurts of a wound lose their force; they start strong and each one is weaker, higher = sooner, 0 = about the same force until the wound is dry", 0.0f, 3.0f );
static idCVar g_bloodFluidReach( "g_bloodFluidReach", "18", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: how far a wound spurts, in units (18 = the width of a pair of shoulders); 0 = across the room", 0.0f, 200.0f );
static idCVar g_bloodArteries( "g_bloodArteries", "1", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: hits in the throat, an armpit or the groin open an artery that sprays blood everywhere; how much of it, 0 = they bleed like any other wound", 0.0f, 3.0f );
static idCVar g_bloodWoundSpeed( "g_bloodWoundSpeed", "0.3", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: metres per second at which blood wells out of a wound, so it runs down the body; only arteries spray. 0 = every wound spurts, see g_bloodFluidReach", 0.0f, 5.0f );
static idCVar g_bloodArterySpeed( "g_bloodArterySpeed", "1.75", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: metres per second of an artery's hardest spurts at the Standard amount of gore, 4 times that at 16X; the last ones have six sevenths of it. 0 = as hard as it can, across the room", 0.0f, 20.0f );
// End of Code Modification - Arterial Spray
static idCVar g_bloodFluidStayTime( "g_bloodFluidStayTime", "30", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: seconds blood that lies still stays 3D before only its decal is left", 0.5f, 120.0f );
static idCVar g_bloodFluidDetail( "g_bloodFluidDetail", "0.8", CVAR_GAME | CVAR_ARCHIVE | CVAR_FLOAT,
	"3D blood: size of a cell of the surface mesh, about a unit; smaller is smoother and costs more", 0.5f, 2.0f );
static idCVar g_bloodFluidDecals( "g_bloodFluidDecals", "24", CVAR_GAME | CVAR_ARCHIVE | CVAR_INTEGER,
	"3D blood: most decals made per frame; more wait their turn", 0, 256 );
static idCVar g_bloodFluidDebug( "g_bloodFluidDebug", "0", CVAR_GAME | CVAR_BOOL,
	"3D blood: prints particles, vertices and time once per second" );

static const char *	FLUID_MATERIAL			= "d3remaster/gore/fluid";
static const char *	FLUID_MATERIAL_GREEN	= "d3remaster/gore/green/fluid";
static const int	FLUID_GREEN_DROPS		= 2048;		// the processor moves them: enough for a nest of spiders
static const float	FLUID_PARTICLES_PER_FLOW = 130.0f;	// of the pour, per second; see ThinkWounds
static const float	FLUID_JET_PARTICLES		= 480.0f;	// of a jet at its peak, per second
static const float	FLUID_BURST_PARTICLES	= 40.0f;	// per unit of amount
static const float	FLUID_BURST_RATE		= 7000.0f;	// particles per second of one burst
static const float	FLUID_PARTICLE_VOLUME	= 2.2f;		// cubic units, of drops of size 1
static const float	FLUID_JET_TIME			= 0.45f;	// share of a heartbeat: short spurts with a pause between them
static const int	FLUID_MAX_SURFACES		= 384;		// small drops make small pieces of surface, so there are many
static const float	FLUID_MAX_FLOW			= 14.0f;
static const float	FLUID_VIEW_DISTANCE		= 2048.0f;
static const float	STAIN_TIME_SHARE		= 0.1f;		// Code Modification - Dense Mesh Decals: of the real time, for making stains
static const float	STAIN_MAX_MSEC			= 1.5f;		// at once
static const float	UNITS_PER_METRE			= 1.0f / 0.0254f;	// the engine's own scale, DOOM_TO_METERS
static const float	FLUID_MAX_STEP			= 1.0f / 30.0f;	// longer frames slow the blood down instead

// The engine's r_bloodDropSize; engines before it had drops of 1.2.
static float FluidDropSize( void ) {
	const float size = cvarSystem->GetCVarFloat( "r_bloodDropSize" );
	return size > 0.0f ? size : 1.2f;
}

float idBloodFluid::Reach( void ) {
	return g_bloodFluidReach.GetFloat();
}

float idBloodFluid::WoundSpeed( void ) {
	return g_bloodWoundSpeed.GetFloat() * UNITS_PER_METRE;
}

// The hardest spurt lands about that far away on a floor below, or on the same height when it is aimed well.
static float ReachSpeed( void ) {
	const float reach = g_bloodFluidReach.GetFloat();
	if ( idBloodFluid::WoundSpeed() > 0.0f ) {
		return idBloodFluid::WoundSpeed();	// nothing spurts but arteries and bodies that are blown apart
	}
	return reach > 0.0f ? 0.8f * idMath::Sqrt( reach * Max( gameLocal.GetGravity().Length(), 1.0f ) ) : idMath::INFINITY;
}

/*
================
idBloodFluid::idBloodFluid
================
*/
idBloodFluid::idBloodFluid( bloodKind_t _kind ) : kind( _kind ) {
	levelChecked = false;
	service = NULL;
	serviceChecked = false;
	running = false;
	dropSize = 1.0f;
	material = NULL;
	rnd.SetSeed( 0xb100d );
	lastTime = -1;
	pendingTime = 0.0f;
	nextBodyRun = 0;
	nextReport = 0;
	stainClock = 0.0;		// Code Modification - Dense Mesh Decals
	stainMsec = 0.0f;
}

/*
================
idBloodFluid::Enabled
================
*/
bool idBloodFluid::Enabled( void ) {
	return idGoreManager::Enabled() && g_bloodFluid.GetBool() && g_bloodFluidPour.GetFloat() > 0.0f;
}

int idBloodFluid::MaxDrops( void ) const {
	return kind == BLOOD_GREEN ? Min( g_bloodFluidMaxDrops.GetInteger(), FLUID_GREEN_DROPS ) : g_bloodFluidMaxDrops.GetInteger();
}

// Code Modification - Liquid Blood Only
/*
================
idBloodFluid::Replaces
================
*/
bool idBloodFluid::Replaces( void ) {
	// Start() fails without the engine's service or the gore pack: then the stock blood is better than none
	return Enabled() && Start();
}
// End of Code Modification - Liquid Blood Only

/*
================
idBloodFluid::Clear
================
*/
void idBloodFluid::Clear( void ) {
	if ( kind == BLOOD_RED ) {
		greenFluid.Clear();
	}
	levelChecked = false;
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
	bursts.Clear();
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
			if ( common->GetAdditionalFunction( kind == BLOOD_GREEN ? idCommon::FT_SecondFluidService : idCommon::FT_FluidService, (idCommon::FunctionPointer *)&getService, NULL ) && getService ) {
				service = getService();
				if ( service && service->Version() != FLUID_SERVICE_VERSION ) {
					service = NULL;
				}
			}
			const char *materialName = kind == BLOOD_GREEN ? FLUID_MATERIAL_GREEN : FLUID_MATERIAL;
			material = declManager->FindMaterial( materialName, false );
			if ( service && ( !material || material->TestMaterialFlag( MF_DEFAULTED ) ) ) {
				gameLocal.Printf( "blood fluid is off: material %s is missing (gore pack zz_d3remaster_gore.pk4 not installed or too old)\n", materialName );
				service = NULL;
			}
		}
	}
	if ( !service || !gameRenderWorld ) {
		return false;
	}
	service->Reset();
	dropSize = FluidDropSize();		// the service took it over in Reset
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
idBloodFluid::FluidOf

The fluid for the blood of ent, NULL when it has none. With an old gore pack all blood is red.
================
*/
idBloodFluid *idBloodFluid::FluidOf( const idEntity *ent ) {
	switch ( kind == BLOOD_RED ? idGoreManager::BloodOf( ent ) : kind ) {
		case BLOOD_NONE:
			return NULL;
		case BLOOD_GREEN:
			return Enabled() && greenFluid.Start() ? &greenFluid : this;
		default:
			return this;
	}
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
	if ( animator && joint < animator->NumJoints() + animator->NumExtraJoints() ) {	// Code Modification - Deep Cuts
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

// How far a line passes from the piece a..b
static float LineToPiece( const idVec3 &origin, const idVec3 &dir, const idVec3 &a, const idVec3 &b ) {
	// seen along the line it is the distance of a point from a piece
	const idVec3 a2 = ( a - origin ) - dir * ( ( a - origin ) * dir );
	const idVec3 way = ( b - a ) - dir * ( ( b - a ) * dir );
	const float length = way.LengthSqr();
	const float t = length > 1e-4f ? idMath::ClampFloat( 0.0f, 1.0f, -( a2 * way ) / length ) : 0.0f;
	return ( a2 + way * t ).Length();
}

/*
================
idBloodFluid::HitsArtery

The great arteries near the skin are in the throat, the armpits and the groin. Monsters of every size have joints there with
nearly the same names, so the places come from the skeleton as it stands now, and the size from the width of its shoulders.
What counts is the way of the shot through the body, as the wound is on the skin.
================
*/
bool idBloodFluid::HitsArtery( const bloodWound_t &wound, const idVec3 &dir ) const {
	// always as seen from where the shot went in
	const idVec3 at = wound.through ? wound.entry : wound.origin;
	idVec3 out = dir;
	if ( wound.through ) {
		out = wound.entry - wound.origin;
		out.Normalize();
	}
	idEntity *ent = wound.ent;
	if ( ent && ent->IsType( idAFAttachment::Type ) && static_cast<idAFAttachment *>( ent )->GetBody() ) {
		ent = static_cast<idAFAttachment *>( ent )->GetBody();		// heads are entities of their own, the neck is the body's
	}
	idAnimator *animator = ent ? ent->GetAnimator() : NULL;
	if ( g_bloodArteries.GetFloat() <= 0.0f || kind != BLOOD_RED || !animator || !ent->IsType( idActor::Type ) || ent->IsType( idPlayer::Type ) ) {
		return false;
	}
	idVec3 arm[2], leg[2], neck[2];
	int arms = 0, legs = 0, necks = 0;
	idMat3 axis;
	for ( int i = 0; i < animator->NumJoints(); i++ ) {
		const char *name = animator->GetJointName( (jointHandle_t)i );
		if ( idStr::FindText( name, "orbit", false ) >= 0 ) {
			continue;
		}
		idVec3 *to = NULL;
		if ( arms < 2 && idStr::FindText( name, "uparm", false ) >= 0 ) {
			to = &arm[arms++];
		} else if ( legs < 2 && idStr::FindText( name, "upleg", false ) >= 0 ) {
			to = &leg[legs++];
		} else if ( idStr::FindText( name, "neck", false ) >= 0 ) {
			to = &neck[Min( necks++, 1 )];		// the lowest and the highest
		}
		if ( to && !WoundTransform( ent, (jointHandle_t)i, *to, axis ) ) {
			return false;
		}
	}
	if ( arms < 2 ) {
		return false;
	}
	const float size = idMath::ClampFloat( 0.7f, 4.0f, ( arm[0] - arm[1] ).Length() / 15.0f );	// 1 = a man
	const float reach = 11.0f * size;
	const char *place = NULL;
	if ( necks > 0 ) {
		const idVec3 &top = neck[Min( necks, 2 ) - 1];
		if ( LineToPiece( at, out, neck[0], top ) < 3.0f * size && ( at - ( neck[0] + top ) * 0.5f ).Length() < reach ) {
			place = "throat";
		}
	}
	const idVec3 hips = legs == 2 ? ( leg[0] + leg[1] ) * 0.5f : vec3_origin;
	if ( legs == 2 ) {
		idVec3 down = hips - ( arm[0] + arm[1] ) * 0.5f;
		down.Normalize();
		for ( int i = 0; i < 2 && !place; i++ ) {
			const idVec3 pit = arm[i] + down * ( 3.0f * size );
			if ( LineToPiece( at, out, pit, pit + down * ( 2.0f * size ) ) < 2.8f * size && ( at - pit ).Length() < reach ) {
				place = "armpit";
			}
		}
		const idVec3 groin = down * ( 1.5f * size );
		if ( !place && LineToPiece( at, out, leg[0] + groin, leg[1] + groin ) < 4.0f * size && ( at - hips ).Length() < reach ) {
			place = "groin";
		}
	}
	if ( g_bloodFluidDebug.GetBool() ) {
		gameLocal.Printf( "blood: %s hit in the %s (size %.2f)\n", ent->name.c_str(), place ? place : "body, no artery", size );
	}
	return place != NULL;
}

/*
================
idBloodFluid::AddWound
================
*/
void idBloodFluid::AddWound( const bloodWound_t &in ) {
	idBloodFluid *fluid = FluidOf( in.ent );
	if ( fluid != this ) {
		if ( fluid ) {
			fluid->AddWound( in );
		}
		return;
	}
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

	// Code Modification - Arterial Spray: the spray goes past the shooter, not at them. From the front a jet is only a dot, and
	// it would cover the view; from the side it is an arc.
	idVec3 jetDir = dir;
	bool jet = in.ent == NULL;
	if ( in.ent && in.joint != INVALID_JOINT && !( in.ent->IsType( idPlayer::Type ) && in.ent->entityNumber == gameLocal.localClientNum ) ) {
		jet = true;
		idVec3 up = -gameLocal.GetGravity();
		up.Normalize();
		idVec3 side = dir.Cross( up );
		if ( side.Normalize() < 0.1f ) {
			side.Set( 1.0f, 0.0f, 0.0f );
		}
		side *= ( rnd.RandomFloat() < 0.5f ? -1.0f : 1.0f ) * ( 0.5f + 0.5f * rnd.RandomFloat() );
		if ( in.through ) {
			jetDir = dir + side * 0.4f + up * ( 0.2f + 0.4f * rnd.RandomFloat() );		// away from the shooter already
		} else {
			jetDir = dir * 0.6f + side + up * ( 0.3f + 0.9f * rnd.RandomFloat() );
		}
		jetDir.Normalize();
	}
	idVec3 localJetDir;
	axis.ProjectVector( jetDir, localJetDir );
	// End of Code Modification - Arterial Spray

	const bool artery = jet && HitsArtery( in, dir );
	if ( in.ent && !artery && WoundSpeed() > 0.0f ) {
		jet = false;
	}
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
				if ( artery && !w.artery ) {
					w.artery = w.jet = true;
					w.localJetDir = localJetDir;
				}
				if ( in.ent && in.joint != INVALID_JOINT && rnd.RandomFloat() < 0.3f ) {
					goreManager.BodyBlood( in.ent, in.origin, dir, in.flow * 0.5f, kind, in.seconds );
				}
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

	// Code Modification - Arterial Spray: a new wound always sprays; when there are too many, the one closest to its end stops
	if ( jet ) {
		int num = 0, numOnEntity = 0, last = -1, lastOnEntity = -1;
		for ( int i = 0; i < wounds.Num(); i++ ) {
			if ( !wounds[i].jet ) {
				continue;
			}
			num++;
			if ( last < 0 || wounds[i].left < wounds[last].left ) {
				last = i;
			}
			if ( wounds[i].ent.GetEntity() == in.ent ) {
				numOnEntity++;
				if ( lastOnEntity < 0 || wounds[i].left < wounds[lastOnEntity].left ) {
					lastOnEntity = i;
				}
			}
		}
		if ( numOnEntity >= MAX_JETS_PER_ENTITY ) {
			wounds[lastOnEntity].jet = false;
		} else if ( num >= MAX_JETS ) {
			wounds[last].jet = false;
		}
	}
	// End of Code Modification - Arterial Spray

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
	w.phase = jet ? 0.08f : rnd.RandomFloat();	// Code Modification - Arterial Spray: it sprays right when it is hit
	w.fraction = 0.0f;
	w.jet = jet;
	w.artery = artery;
	w.localJetDir = localJetDir;
	w.beats = rnd.RandomInt( 16 );
	w.jetFraction = w.strayFraction = 0.0f;
	if ( in.ent && in.joint != INVALID_JOINT ) {
		goreManager.BodyBlood( in.ent, in.origin, dir, in.flow, kind, in.seconds );
	}
}

/*
================
idBloodFluid::Burst
================
*/
void idBloodFluid::Burst( const idEntity *ent, const idVec3 &origin, const idVec3 &dir, float spread, float speed, float amount, bool blast ) {
	idBloodFluid *fluid = FluidOf( ent );
	if ( fluid != this ) {
		if ( fluid ) {
			fluid->Burst( ent, origin, dir, spread, speed, amount, blast );
		}
		return;
	}
	if ( !Enabled() || amount <= 0.0f || !Start() ) {
		return;
	}
	if ( g_bloodFluidDebug.GetBool() ) {
		gameLocal.Printf( "blood: burst of %.1f at %.0f units/s, %s\n", amount, blast ? speed : Min( speed, ReachSpeed() ), ent ? ent->name.c_str() : "no entity" );
	}
	bloodTracks.Splash( origin, amount, kind );
	if ( bursts.Num() >= MAX_BURSTS ) {
		return;
	}
	const float scale = g_bloodFluidPour.GetFloat() * idMath::Sqrt( goreManager.Amount() );
	const int count = idMath::FtoiFast( Min( amount, 60.0f ) * FLUID_BURST_PARTICLES * scale );
	fluidBurst_t &b = bursts.Alloc();
	b.origin = origin;
	b.dir = dir;
	b.radius = 1.0f + idMath::Sqrt( Min( amount, 60.0f ) );
	b.spread = spread;
	b.speed = blast ? speed : Min( speed, ReachSpeed() );
	// slower blood stays closer together: less of it, or it would be lumps
	b.count = idMath::ClampInt( 1, MaxDrops() / 4, b.speed < speed ? idMath::FtoiFast( 0.6f * count * b.speed / speed ) : count );
}

/*
================
idBloodFluid::ThinkBursts

A burst of a few thousand particles in one frame would start with all of them inside each other. It comes out
over some frames instead, a gush instead of a pop.
================
*/
void idBloodFluid::ThinkBursts( float dt ) {
	for ( int i = bursts.Num() - 1; i >= 0; i-- ) {
		fluidBurst_t &b = bursts[i];
		const int count = Min( b.count, Max( 24, idMath::FtoiFast( FLUID_BURST_RATE * dt ) ) );
		AddEmit( b.origin, b.dir, vec3_zero, b.radius * idMath::Sqrt( dropSize / 1.2f ), b.spread, b.speed, count );
		b.count -= count;
		b.speed *= 0.93f;		// what comes last is thrown less far, so the blood covers the way and not only its end
		if ( b.count <= 0 ) {
			bursts.RemoveIndex( i );
		}
	}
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
	if ( kind == BLOOD_RED ) {
		greenFluid.MoveWounds( from, to, joints );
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
	if ( kind == BLOOD_RED ) {
		greenFluid.RemoveWounds( ent, joint );
	}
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

// Code Modification - Arterial Spray
// Particles per second at the standard amount. Not in proportion to the flow, or one big hole would take all
// the blood there is.
static float PourRate( float flow ) {
	return FLUID_PARTICLES_PER_FLOW * idMath::Pow( flow, 0.75f );
}
static float JetRate( float flow ) {
	return FLUID_JET_PARTICLES * idMath::ClampFloat( 0.7f, 1.7f, idMath::Sqrt( flow ) );
}

// What is left of the force of a wound, as shares of a normal one. The heart loses pressure with the blood: the first spurts
// are the hardest, every later one is weaker, and at the end the wound only drips.
typedef struct woundForce_s {
	float	pour;		// amount
	float	jet;		// amount; falls faster than the speed, so late spurts are thinner too
	float	jetSpeed;
	float	pulse;		// speed of the heartbeat
} woundForce_t;

static woundForce_t WoundForce( float left, float total ) {
	woundForce_t f;
	const float remaining = idMath::ClampFloat( 0.0f, 1.0f, left / total );
	const float weaken = g_bloodFluidWeaken.GetFloat();
	if ( weaken <= 0.0f ) {
		f.pour = idMath::Sqrt( remaining );
		f.jet = 0.5f + 0.5f * f.pour;
		f.jetSpeed = 0.45f + 0.55f * f.pour;
		f.pulse = 1.0f;
		return f;
	}
	const float used = ( 1.0f - remaining ) * weaken;
	f.pour = 1.4f * idMath::Exp( -1.8f * used ) * idMath::Sqrt( remaining );
	f.jet = 1.8f * idMath::Exp( -3.2f * used );
	f.jetSpeed = 1.4f * idMath::Exp( -2.2f * used );
	f.pulse = 0.65f + 0.45f * idMath::Exp( -2.2f * used );
	return f;
}
// End of Code Modification - Arterial Spray

/*
================
idBloodFluid::ThinkWounds
================
*/
void idBloodFluid::ThinkWounds( float dt ) {
	const float amount = g_bloodFluidPour.GetFloat() * idMath::Sqrt( goreManager.Amount() );
	const float dropVolume = FLUID_PARTICLE_VOLUME * dropSize * dropSize * dropSize;
	// Code Modification - Arterial Spray: all wounds together get what the fluid can hold for a few seconds. Beyond that every
	// stream gets thinner by the same share, which still looks like a stream; without it the fluid would drop
	// particles at random and tear them all into drops.
	float share = 1.0f;
	if ( wounds.Num() ) {
		fluidStats_t stats;
		service->GetStats( stats );
		const float limit = stats.limit > 0 ? stats.limit : MaxDrops();
		float demand = 1.0f;
		for ( int i = 0; i < wounds.Num(); i++ ) {
			const woundForce_t force = WoundForce( wounds[i].left, wounds[i].total );
			demand += PourRate( wounds[i].flow ) * force.pour * 0.7f + ( wounds[i].jet ? JetRate( wounds[i].flow ) * force.jet * ( wounds[i].artery ? 0.7f : 0.35f ) : 0.0f );
		}
		share = Min( 1.0f, limit / ( 4.0f * demand * amount ) );
	}
	// End of Code Modification - Arterial Spray
	// With a short reach the blood comes out slower, so its streams would get thicker: less of it comes out as well. The rest
	// runs down the body, see idGoreManager::BodyBlood().
	const float hardest = 1.4f * ( 320.0f + 60.0f * idMath::SQRT_TWO );	// a bullet wound's first spurt
	const float jetReach = Min( 1.0f, ReachSpeed() / hardest );
	const float pourReach = Min( 1.0f, 2.5f * jetReach );
	const float jetShare = jetReach < 1.0f ? jetReach * 0.6f : 1.0f;
	const float wellSpeed = WoundSpeed();
	// with more gore they reach further: about half a metre at Standard, not quite 3 metres at 16X
	const float arterySpeed = g_bloodArterySpeed.GetFloat() * UNITS_PER_METRE * idMath::Sqrt( goreManager.Amount() );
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
		idVec3 pos = origin + w.localOrigin * axis;
		idVec3 dir = w.localDir * axis;
		dir.Normalize();
		idVec3 velocity = ( pos - w.lastOrigin ) * ( 1.0f / dt );
		w.lastOrigin = pos;
		if ( velocity.LengthSqr() > Square( 800.0f ) ) {
			velocity.Zero();	// teleported
		}
		if ( wellSpeed > 0.0f && velocity.LengthSqr() > Square( 120.0f ) ) {
			velocity *= 120.0f / velocity.Length();		// blood that clings to a body isn't flung off when it falls
		}

		// A beating heart pumps: jets that rise and fall. Without one the wound only empties itself.
		const bool alive = ent && ent->health > 0;
		const woundForce_t force = WoundForce( w.left, w.total );
		w.phase += dt * ( alive ? 1.7f : 1.1f ) * force.pulse;
		if ( w.phase >= 1.0f ) {
			w.phase -= idMath::Floor( w.phase );
			w.beats++;
		}
		const float beat = idMath::Sin( w.phase * idMath::TWO_PI );
		const float pulse = 0.25f + ( alive ? 1.35f : 1.0f ) * Max( 0.0f, beat );

		// The blood finds its way out at another place of the opening with every beat, as a thin stream: a stream as wide as
		// the opening looks like a hose.
		idVec3 edge, edge2;
		dir.NormalVectors( edge, edge2 );
		const float turn = w.beats * 2.4f;
		pos += ( edge * idMath::Cos( turn ) + edge2 * idMath::Sin( turn ) ) * ( Min( w.radius, 6.0f ) * 0.5f );

		const bool wells = w.attached && wellSpeed > 0.0f;
		float rate = PourRate( w.flow ) * amount * share * ( w.artery ? 1.0f : pourReach );
		if ( wells ) {
			// no more than gets through the opening at that speed, or it would swell up in front of it
			const float opening = idMath::ClampFloat( 0.4f, 2.0f, w.radius * 0.4f );
			rate = Min( rate, idMath::PI * opening * opening * wellSpeed / dropVolume );
		}
		w.fraction += rate * pulse * force.pour * dt;
		const int count = idMath::FtoiFast( w.fraction );
		if ( count > 0 ) {
			w.fraction -= count;
			const float speed = wells ? wellSpeed : ( 50.0f + 30.0f * idMath::Sqrt( w.flow ) ) * pulse * ( 0.35f + 0.65f * Min( force.pour, 1.0f ) ) * ( w.artery ? 1.0f : pourReach );
			// wide enough for that much blood at that speed; squeezed through less it would explode
			const float need = idMath::Sqrt( rate * Max( force.pour, 1.0f ) * dropVolume / ( idMath::PI * Max( speed, wells ? 5.0f : 20.0f ) ) );
			AddEmit( pos + dir * 0.5f, dir, velocity, Min( Max( w.radius * 0.5f * dropSize, need ), 6.0f ), 0.05f, speed, count );
		}

		// Code Modification - Arterial Spray: every heartbeat drives a hard jet out of the wound that dies down again before the next
		// one. A dead body does it too, a bit slower, until it has run dry: most monsters die from the shot that
		// opened the wound, and would never spray otherwise.
		if ( !w.jet || g_bloodFluidJets.GetFloat() <= 0.0f || w.phase > FLUID_JET_TIME ) {
			continue;
		}
		const float push = idMath::Sin( w.phase * ( idMath::PI / FLUID_JET_TIME ) );
		const float pressure = ( 0.35f + 0.65f * push ) * force.jetSpeed;
		const bool limited = w.artery && arterySpeed > 0.0f;
		float jetRate = JetRate( w.flow ) * force.jet * amount * share * g_bloodFluidJets.GetFloat() * ( w.artery ? 1.5f * g_bloodArteries.GetFloat() : jetShare );
		if ( limited ) {
			jetRate *= Min( 1.0f, arterySpeed / 200.0f );		// slower blood would make a thicker stream
		}
		w.jetFraction += jetRate * ( 0.3f + 0.7f * push ) * dt;
		const int jetCount = idMath::FtoiFast( w.jetFraction );
		if ( jetCount > 0 ) {
			w.jetFraction -= jetCount;
			float speed = Min( 320.0f + 60.0f * idMath::Sqrt( w.flow ), 520.0f ) * pressure * ( w.artery ? 1.0f : jetReach );
			if ( limited ) {
				speed = arterySpeed * ( 6.0f + Min( force.jetSpeed / 1.4f, 1.0f ) ) / 7.0f;
			}
			// it swings a little, so it draws lines on walls instead of hitting one point
			idVec3 aim = w.localJetDir * axis;
			aim.Normalize();
			idVec3 right, up;
			aim.NormalVectors( right, up );
			if ( w.artery ) {
				// it goes everywhere: every beat somewhere else, and sweeping on the way
				const float around = w.beats * 2.4f + 1.6f * ( w.phase / FLUID_JET_TIME );
				idVec3 rise = -gameLocal.GetGravity();
				rise.Normalize();
				if ( limited ) {
					// a low arc that sweeps to both sides: away from the body, and nothing for the ceiling
					idVec3 level = dir - rise * ( dir * rise );
					if ( level.Normalize() < 0.2f ) {
						level = edge - rise * ( edge * rise );
						level.Normalize();
					}
					aim = level + level.Cross( rise ) * ( 0.7f * idMath::Sin( around ) ) + rise * 0.35f;
				} else {
					aim = dir * 0.7f + ( edge * idMath::Cos( around ) + edge2 * idMath::Sin( around ) ) * 0.8f + rise * 0.35f;
				}
				aim.Normalize();
				aim.NormalVectors( right, up );
			}
			aim += right * ( 0.10f * idMath::Sin( w.left * 5.3f ) ) + up * ( 0.07f * idMath::Sin( w.left * 3.1f ) );
			aim.Normalize();
			const float need = idMath::Sqrt( jetRate * dropVolume / ( idMath::PI * Max( speed, 60.0f ) ) );
			AddEmit( pos + aim * 0.5f, aim, velocity, idMath::ClampFloat( 0.5f * dropSize, 3.0f, need ), 0.012f, speed, jetCount );
			// and some drops that fly off it
			w.strayFraction += jetCount * ( w.artery ? 0.3f : 0.08f );
			const int stray = idMath::FtoiFast( w.strayFraction );
			w.strayFraction -= stray;
			AddEmit( pos + aim * 0.5f, aim, velocity, dropSize, w.artery ? 0.3f : 0.12f, speed, stray );
		}
		// End of Code Modification - Arterial Spray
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

// Code Modification - Dense Mesh Decals: the game's own clocks stand still during a frame or only count whole milliseconds
static double StainMsec( void ) {
	return std::chrono::duration<double, std::milli>( std::chrono::steady_clock::now().time_since_epoch() ).count();
}
// End of Code Modification - Dense Mesh Decals

/*
================
idBloodFluid::ThinkStains
================
*/
void idBloodFluid::ThinkStains( void ) {
	int budget = g_bloodFluidDecals.GetInteger();
	int done = 0;
	// Code Modification - Dense Mesh Decals: a slow frame runs up to ten game tics to catch up, and each of them made its
	// stains, which made the next frame slower still until the game stood. So the time is limited too, as a share of
	// the real time that went by, however many tics that was. What is left waits in the queue.
	const double startTime = StainMsec();
	if ( stains.Num() == 0 ) {
		return;
	}
	const float passed = (float)( startTime - stainClock );
	stainClock = startTime;
	stainMsec = Min( stainMsec + passed * STAIN_TIME_SHARE, STAIN_MAX_MSEC );
	float spent = 0.0f;
	for ( ; done < stains.Num() && budget > 0 && spent < stainMsec; done++, spent = (float)( StainMsec() - startTime ) ) {
	// End of Code Modification - Dense Mesh Decals
		const fluidStain_t &s = stains[done];
		const idVec3 pos( s.pos[0], s.pos[1], s.pos[2] );
		const idVec3 normal( s.normal[0], s.normal[1], s.normal[2] );
		idEntity *ent = s.collider >= 0 && ( s.collider >> 8 ) < MAX_GENTITIES ? gameLocal.entities[s.collider >> 8] : NULL;
		if ( ent && ent->IsType( idAFEntity_Base::Type ) ) {
			// a body: a run over its skin now and then, moving with it
			if ( gameLocal.time >= nextBodyRun ) {
				nextBodyRun = gameLocal.time + 200;
				goreManager.FluidBodyStain( ent, pos, -normal, kind );
				budget--;
			}
			continue;
		}
		goreManager.FluidStain( pos, normal, s.size, kind );
		budget--;
	}
	stainMsec -= spent;		// Code Modification - Dense Mesh Decals: one that took longer is paid back by the next frames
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
	if ( kind == BLOOD_RED ) {
		greenFluid.Think();
	}
	if ( !Enabled() ) {
		if ( running ) {
			Clear();
		}
		return;
	}
	if ( !gameLocal.isNewFrame ) {
		return;
	}
	if ( running && dropSize != FluidDropSize() ) {
		Clear();		// the level is stored in the drops' scale: start again with the new one
	}
	if ( kind != BLOOD_RED && !running ) {
		// Only a level with spiders pays for the second fluid, and in its first frame, not in a fight. One that is spawned
		// later starts it with its first wound.
		if ( !levelChecked ) {
			levelChecked = true;
			for ( idEntity *ent = gameLocal.spawnedEntities.Next(); ent != NULL; ent = ent->spawnNode.Next() ) {
				if ( idGoreManager::BloodOf( ent ) == kind ) {
					Start();
					break;
				}
			}
		}
		if ( !running ) {
			return;
		}
	}
	if ( !Start() ) {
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
	ThinkBursts( dt );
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
		// a body that bursts touches thousands of places at once: when the queue gets long, the big stains matter
		if ( stains.Num() > MAX_STAINS / 2 && newStains[i].size < 7.0f && ( i & 3 ) ) {
			continue;
		}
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
	settings.maxParticles = MaxDrops();
	settings.maxSurfaces = FLUID_MAX_SURFACES;
	settings.maxMsec = g_bloodFluidStepTime.GetFloat();
	settings.drySeconds = g_bloodFluidStayTime.GetFloat();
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
		gameLocal.Printf( "%s fluid: %d particles (%d moving, limit %d), %d verts in %d meshes, %.2f ms on its threads, %d wounds, %d colliders, %d stains waiting\n",
			kind == BLOOD_GREEN ? "green" : "blood", st.particles, st.awake, st.limit, st.verts, st.surfaces, st.msec, wounds.Num(), colliders.Num(), stains.Num() );
	}
}
// End of Code Modification - Blood Fluid
