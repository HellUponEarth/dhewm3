/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// clean-room runtime for idDeclEffect (see DeclEffect.h).
//
// Design:
// - Every playing effect is an instance with one render entity whose model is a DM_CONTINUOUS
//   dynamic model. The entity sits at the world origin, so the model builds world space quads and
//   locked and free particles can share one model.
// - RunFrame( gameTime ) spawns and retires particles. Each particle stores its birth time, life and
//   the start / end values it rolled at birth; its state at any time is evaluated analytically, which
//   is what lets the view build quads for the exact view time and lets trails sample earlier times.
// - Values: start and end come from domains, a motion envelope (a table decl) blends between them:
//   value = start + ( end - start ) * table( fraction * count + offset ). A missing end is zero, a
//   parameter without an envelope keeps its start value. Position integrates velocity, acceleration,
//   friction and a gravity multiplier of the world gravity.
// - Sounds use one emitter per instance, lights one light def per light segment, decals are projected
//   once, debris is handed to the game through a callback, nested effects are child instances.
// Assumptions that were picked to match the look of the shipped effects, not taken from any source:
// sizes are half extents (as in Doom 3 particles), angles and rotations are in turns, emitter counts
// are per second, density is per fx_densityUnits of travel or beam length. Impacts (bounce / remove)
// are not simulated yet: particles pass through the world.

#include "sys/platform.h"
#include "idlib/math/Random.h"
#include "framework/DeclTable.h"
#include "framework/DeclEffect.h"
#include "framework/GameProfile.h"
#include "framework/CmdSystem.h"
#include "sound/sound.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/EffectSystem.h"

idCVar fx_enable( "fx_enable", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "Quake 4 profile: play .fx effects" );
idCVar fx_detail( "fx_detail", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE, "Quake 4 profile: effect segments whose detail is above this are skipped", 0.0f, 1.0f );
idCVar fx_maxParticles( "fx_maxParticles", "1024", CVAR_RENDERER | CVAR_INTEGER, "Quake 4 profile: live particle limit per effect segment", 16, 65536 );
idCVar fx_densityUnits( "fx_densityUnits", "100", CVAR_RENDERER | CVAR_FLOAT, "Quake 4 profile: 'density' spawns that many particles per this many units of beam length or travel", 1.0f, 10000.0f );
idCVar fx_persistTime( "fx_persistTime", "5000", CVAR_RENDERER | CVAR_INTEGER, "Quake 4 profile: ms that 'persist' particles of a one-shot effect stay after their life; looping effects hold them until stopped", 0, 600000 );
idCVar fx_showBounds( "fx_showBounds", "0", CVAR_RENDERER | CVAR_BOOL, "Quake 4 profile: draw effect bounds" );
idCVar fx_debug( "fx_debug", "0", CVAR_RENDERER | CVAR_BOOL, "Quake 4 profile: print effect starts and stops" );

static const int FX_MAX_INSTANCES = 4096;

/*
===============================================================================

	Per particle data

===============================================================================
*/

typedef struct fxLiveParticle_s {
	int						birth;			// ms
	int						life;			// ms
	int						seed;
	idVec3					origin;			// spawn frame, used when the segment isn't locked
	idMat3					axis;
	float					gravity;
	idVec3					start[FXPARM_COUNT];
	idVec3					end[FXPARM_COUNT];
	float					trailAccum;		// FXTRAIL_EFFECT spawning
	idVec3					lastWorldPos;
} fxLiveParticle_t;

// evaluated particle state
typedef struct fxParticleState_s {
	idVec3					pos;			// world
	idVec3					size;
	idVec3					tint;
	float					fade;
	float					rotate;			// turns
	idVec3					angle;			// turns
	idVec3					length;			// world space
	float					frac;
} fxParticleState_t;

typedef struct fxSegmentState_s {
	bool					skipped;	// detail or trail-only segment
	bool					started;
	bool					active;		// emitting
	int						cycleStart;	// ms
	int						cycleEnd;	// ms
	int						lastEmit;	// ms
	float					emitAccum;
	idVec3					lastOrigin;
	int						spawnSerial;
	idList<fxLiveParticle_t>	particles;
	qhandle_t				light;
	int						lightBirth;
	int						lightLife;
	fxLiveParticle_t		lightParticle;
	fxHandle_t				child;
	bool					soundPlaying;
	int						shakeStart;
	int						shakeEnd;
} fxSegmentState_t;

class idFxInstance;

/*
===============================================================================

	Dynamic model

===============================================================================
*/

class idFxRenderModel : public idRenderModelStatic {
public:
	idFxInstance *			instance;

							idFxRenderModel( idFxInstance *inst ) { instance = inst; }
	virtual dynamicModel_t	IsDynamicModel() const { return DM_CONTINUOUS; }
	virtual idRenderModel *	InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel );
	virtual idBounds		Bounds( const struct renderEntity_s *ent ) const;
	virtual float			DepthHack() const { return 0.0f; }
};

/*
===============================================================================

	Instance

===============================================================================
*/

class idFxInstance {
public:
	fxHandle_t				handle;
	fxPlayParms_t			parms;
	int						startTime;
	int						stopTime;	// -1 = playing
	int						lastTime;
	bool					finished;
	idList<fxSegmentState_t>	segs;
	idFxRenderModel *		model;
	qhandle_t				entityHandle;
	renderEntity_t			renderEntity;
	idSoundEmitter *		emitter;
	idBounds				bounds;
	idRandom				random;
};

/*
===============================================================================

	idEffectSystemLocal

===============================================================================
*/

class idEffectSystemLocal : public idEffectSystem {
public:
							idEffectSystemLocal();

	virtual void			SetCallbacks( const fxCallbacks_t *callbacks );
	virtual fxHandle_t		Play( const fxPlayParms_t &parms, int time );
	virtual bool			Update( fxHandle_t handle, const fxPlayParms_t &parms, int time );
	virtual void			Stop( fxHandle_t handle, int time );
	virtual void			Free( fxHandle_t handle );
	virtual bool			IsActive( fxHandle_t handle ) const;
	virtual void			FreeAll( void );
	virtual void			RunFrame( int time );
	virtual float			GetShake( const idVec3 &viewOrigin, int time ) const;
	virtual float			GetDoubleVision( const idVec3 &viewOrigin, int time ) const;
	virtual const idDeclEffect *	FindEffect( const char *name ) const;
	virtual int				GetDuration( const idDeclEffect *effect ) const;

	void					Purge( void );	// drops everything without touching render or sound worlds

	// used by the dynamic model
	void					BuildGeometry( idFxInstance *inst, const viewDef_t *view, idRenderModelStatic *out );

private:
	idList<idFxInstance *>	instances;	// slot list, NULL = free
	idList<int>				serials;
	fxCallbacks_t			callbacks;
	int						currentTime;

	idFxInstance *			GetInstance( fxHandle_t handle ) const;
	void					FreeInstance( idFxInstance *inst );
	void					StartSegment( idFxInstance *inst, int segNum, int time );
	void					AdvanceSegment( idFxInstance *inst, int segNum, int time );
	void					AdvanceInstance( idFxInstance *inst, int time );
	void					SpawnParticles( idFxInstance *inst, int segNum, int count, int time0, int time1, const idVec3 *spawnOrigin );
	void					InitParticle( idFxInstance *inst, int segNum, fxLiveParticle_t &p, int birth, int index, int count, const idVec3 *spawnOrigin );
	void					UpdateLight( idFxInstance *inst, int segNum, int time );
	void					ProjectDecal( idFxInstance *inst, const fxSegment_t *seg, int time );
	fxHandle_t				PlayChild( idFxInstance *inst, const char *effectName, const idVec3 &origin, const idMat3 &axis, bool autoFree, int time );
	float					DistanceAttenuation( const fxSegment_t *seg, const idVec3 &origin, const idVec3 &viewOrigin ) const;
};

static idEffectSystemLocal	effectSystemLocal;
idEffectSystem *			effectSystem = NULL;

/*
===============================================================================

	Value evaluation

===============================================================================
*/

/*
====================
FX_DomainComponents

	How many components a domain holds, from its value count.
====================
*/
static int FX_DomainComponents( const fxDomain_t &dom ) {
	switch ( dom.type ) {
		case FXDOMAIN_POINT:
			return dom.numValues;
		case FXDOMAIN_LINE:
		case FXDOMAIN_BOX:
			return dom.numValues / 2;
		case FXDOMAIN_SPHERE:
		case FXDOMAIN_CYLINDER:
		case FXDOMAIN_SPIRAL:
			return 3;
		default:
			return 0;
	}
}

/*
====================
FX_SampleDomain

	Picks a value from a domain. "r" is the position along lines and beams: random, or the spawn index
	spread evenly with linearSpacing. endLocal is the effect's end origin in effect space.
====================
*/
static idVec3 FX_SampleDomain( const fxDomain_t &dom, int parmId, idRandom &rnd, int index, int count, const idVec3 &endLocal, float attenuation, const idVec3 &defaultValue ) {
	idVec3 v = defaultValue;
	const int comps = FX_DomainComponents( dom );
	if ( comps <= 0 ) {
		return v;
	}

	float r;
	if ( dom.flags & FXDF_LINEARSPACING ) {
		r = ( count > 1 ) ? (float)index / (float)( count - 1 ) : 0.0f;
	} else {
		r = rnd.RandomFloat();
	}

	const float *a = dom.values;
	const float *b = dom.values + comps;
	switch ( dom.type ) {
		case FXDOMAIN_POINT:
			for ( int i = 0; i < 3; i++ ) {
				v[i] = a[Min( i, comps - 1 )];
			}
			break;
		case FXDOMAIN_LINE:
			for ( int i = 0; i < 3; i++ ) {
				const int c = Min( i, comps - 1 );
				v[i] = a[c] + ( b[c] - a[c] ) * r;
			}
			break;
		case FXDOMAIN_BOX:
			for ( int i = 0; i < 3; i++ ) {
				const int c = Min( i, comps - 1 );
				const float t = ( dom.flags & FXDF_LINEARSPACING ) ? r : rnd.RandomFloat();
				v[i] = a[c] + ( b[c] - a[c] ) * t;
			}
			break;
		case FXDOMAIN_SPHERE: {
			idVec3 center, ext;
			for ( int i = 0; i < 3; i++ ) {
				center[i] = ( dom.values[i] + dom.values[3 + i] ) * 0.5f;
				ext[i] = idMath::Fabs( dom.values[3 + i] - dom.values[i] ) * 0.5f;
			}
			idVec3 dir( rnd.CRandomFloat(), rnd.CRandomFloat(), rnd.CRandomFloat() );
			if ( dir.Normalize() < 0.0001f ) {
				dir.Set( 1.0f, 0.0f, 0.0f );
			}
			const float radius = ( dom.flags & FXDF_SURFACE ) ? 1.0f : idMath::Pow( rnd.RandomFloat(), 1.0f / 3.0f );
			for ( int i = 0; i < 3; i++ ) {
				v[i] = center[i] + dir[i] * ext[i] * radius;
			}
			break;
		}
		case FXDOMAIN_CYLINDER:
		case FXDOMAIN_SPIRAL: {
			idVec3 center, ext;
			for ( int i = 0; i < 3; i++ ) {
				center[i] = ( dom.values[i] + dom.values[3 + i] ) * 0.5f;
				ext[i] = idMath::Fabs( dom.values[3 + i] - dom.values[i] ) * 0.5f;
			}
			const float x = dom.values[0] + ( dom.values[3] - dom.values[0] ) * r;
			float s, c;
			if ( dom.type == FXDOMAIN_SPIRAL ) {
				// the radius is the y/z value, the angle follows the distance along x and the beam
				const float pitch = ( dom.numValues >= 7 && dom.values[6] != 0.0f ) ? dom.values[6] : 1.0f;
				float along = x;
				if ( dom.flags & FXDF_USEENDORIGIN ) {
					along += endLocal.Length() * r;
				}
				idMath::SinCos( along / pitch * idMath::TWO_PI, s, c );
				const float ry = dom.values[1] + ( dom.values[4] - dom.values[1] ) * r;
				const float rz = dom.values[2] + ( dom.values[5] - dom.values[2] ) * r;
				const float radius = idMath::Sqrt( ry * ry + rz * rz );
				v.Set( x, c * radius, s * radius );
			} else {
				idMath::SinCos( rnd.RandomFloat() * idMath::TWO_PI, s, c );
				const float radius = ( dom.flags & FXDF_SURFACE ) ? 1.0f : idMath::Sqrt( rnd.RandomFloat() );
				v.Set( x, center[1] + c * ext[1] * radius, center[2] + s * ext[2] * radius );
			}
			break;
		}
		default:
			break;
	}

	if ( dom.flags & FXDF_USEENDORIGIN ) {
		if ( parmId == FXPARM_LENGTH ) {
			v += endLocal;			// the beam itself plus the value
		} else {
			v += endLocal * r;		// spread along the beam
		}
	}
	if ( dom.flags & FXDF_ATTENUATE ) {
		v *= attenuation;
	}
	return v;
}

/*
====================
FX_DefaultStart
====================
*/
static idVec3 FX_DefaultStart( int parmId ) {
	switch ( parmId ) {
		case FXPARM_TINT:
		case FXPARM_FADE:
		case FXPARM_SIZE:
			return idVec3( 1.0f, 1.0f, 1.0f );
		default:
			return vec3_origin;
	}
}

/*
====================
FX_EvalParm
====================
*/
static idVec3 FX_EvalParm( const fxParm_t &parm, const idVec3 &start, const idVec3 &end, float frac, float age ) {
	if ( parm.envelope.table == NULL ) {
		return start;
	}
	const fxEnvelope_t &env = parm.envelope;
	const float base = ( env.rate != 0.0f ) ? age * env.rate : frac;
	idVec3 v;
	for ( int i = 0; i < 3; i++ ) {
		const float t = env.table->TableLookup( base * env.count[i] + env.offset[i] );
		v[i] = start[i] + ( end[i] - start[i] ) * t;
	}
	return v;
}

/*
====================
FX_EvalParticle
====================
*/
static void FX_EvalParticle( const idFxInstance *inst, const fxSegment_t *seg, const fxLiveParticle_t &p, int time, fxParticleState_t &out ) {
	const fxParticle_t &part = seg->particle;
	const float age = Max( 0, time - p.birth ) * 0.001f;
	const float life = Max( 1, p.life ) * 0.001f;
	float frac = age / life;
	if ( frac > 1.0f ) {
		frac = 1.0f;
	}
	out.frac = frac;

	const idVec3 &origin = ( seg->flags & FXSF_LOCKED ) ? inst->parms.origin : p.origin;
	const idMat3 &axis = ( seg->flags & FXSF_LOCKED ) ? inst->parms.axis : p.axis;
	const float t = ( frac >= 1.0f && ( part.flags & FXPF_PERSIST ) ) ? life : Min( age, life );

	// position: start + integrated velocity / acceleration, friction slows the velocity down
	idVec3 local = FX_EvalParm( part.parms[FXPARM_POSITION], p.start[FXPARM_POSITION], p.end[FXPARM_POSITION], frac, t );
	const idVec3 vel = p.start[FXPARM_VELOCITY];
	const idVec3 acc = p.start[FXPARM_ACCELERATION];
	const float friction = p.start[FXPARM_FRICTION].x;
	if ( friction > 0.0001f ) {
		local += vel * ( ( 1.0f - idMath::Exp( -friction * t ) ) / friction );
	} else {
		local += vel * t;
	}
	local += acc * ( 0.5f * t * t );
	local += FX_EvalParm( part.parms[FXPARM_OFFSET], p.start[FXPARM_OFFSET], p.end[FXPARM_OFFSET], frac, t );

	// idMat3 stores the effect axis as rows: [0] forward, [1] left, [2] up, so local -> world is local * axis
	out.pos = origin + local * axis;
	out.pos += inst->parms.gravity * ( 0.5f * p.gravity * t * t );

	out.size = FX_EvalParm( part.parms[FXPARM_SIZE], p.start[FXPARM_SIZE], p.end[FXPARM_SIZE], frac, t );
	out.tint = FX_EvalParm( part.parms[FXPARM_TINT], p.start[FXPARM_TINT], p.end[FXPARM_TINT], frac, t );
	out.fade = FX_EvalParm( part.parms[FXPARM_FADE], p.start[FXPARM_FADE], p.end[FXPARM_FADE], frac, t ).x;
	out.rotate = FX_EvalParm( part.parms[FXPARM_ROTATE], p.start[FXPARM_ROTATE], p.end[FXPARM_ROTATE], frac, t ).x;
	out.angle = FX_EvalParm( part.parms[FXPARM_ANGLE], p.start[FXPARM_ANGLE], p.end[FXPARM_ANGLE], frac, t );
	out.length = FX_EvalParm( part.parms[FXPARM_LENGTH], p.start[FXPARM_LENGTH], p.end[FXPARM_LENGTH], frac, t ) * axis;

	for ( int i = 0; i < 3; i++ ) {
		out.tint[i] *= inst->parms.shaderParms[SHADERPARM_RED + i];
	}
	out.fade *= inst->parms.shaderParms[SHADERPARM_ALPHA];
}

/*
===============================================================================

	Geometry building

===============================================================================
*/

typedef struct fxSurfBuild_s {
	const idMaterial *		material;
	idList<idDrawVert>		verts;
	idList<glIndex_t>		indexes;
} fxSurfBuild_t;

/*
===============================================================================

	idFxGeometry

	Collects the triangles of an effect, one surface for each material.

===============================================================================
*/

class idFxGeometry {
public:
	idList<fxSurfBuild_t *>	surfs;
	idVec3					viewOrigin;
	idMat3					viewAxis;

							~idFxGeometry() { surfs.DeleteContents( true ); }

	fxSurfBuild_t *			Get( const idMaterial *material ) {
		for ( int i = 0; i < surfs.Num(); i++ ) {
			if ( surfs[i]->material == material ) {
				return surfs[i];
			}
		}
		fxSurfBuild_t *s = new fxSurfBuild_t;
		s->material = material;
		surfs.Append( s );
		return s;
	}

	static void				Color( idDrawVert &v, const idVec3 &tint, float fade, bool additive ) {
		const float f = idMath::ClampFloat( 0.0f, 1.0f, fade );
		const float scale = additive ? f : 1.0f;
		for ( int i = 0; i < 3; i++ ) {
			v.color[i] = (byte)idMath::Ftoi( idMath::ClampFloat( 0.0f, 1.0f, tint[i] ) * scale * 255.0f );
		}
		v.color[3] = (byte)idMath::Ftoi( f * 255.0f );
	}

	void					Quad( const idMaterial *material, const idVec3 p[4], const idVec2 st[4], const idVec3 &normal, const idVec3 &tint, float fade, bool additive ) {
		if ( material == NULL ) {
			return;
		}
		fxSurfBuild_t *s = Get( material );
		const int base = s->verts.Num();
		for ( int i = 0; i < 4; i++ ) {
			idDrawVert &v = s->verts.Alloc();
			v.Clear();
			v.xyz = p[i];
			v.st = st[i];
			v.normal = normal;
			Color( v, tint, fade, additive );
		}
		s->indexes.Append( base + 0 );
		s->indexes.Append( base + 1 );
		s->indexes.Append( base + 2 );
		s->indexes.Append( base + 0 );
		s->indexes.Append( base + 2 );
		s->indexes.Append( base + 3 );
	}

	// view facing quad around a center
	void					Sprite( const idMaterial *material, const idVec3 &center, float sx, float sy, float rotateTurns, const idVec3 &tint, float fade, bool additive ) {
		float s, c;
		idMath::SinCos( rotateTurns * idMath::TWO_PI, s, c );
		const idVec3 left = viewAxis[1] * c + viewAxis[2] * s;
		const idVec3 up = viewAxis[2] * c - viewAxis[1] * s;
		OrientedQuad( material, center, left * sx, up * sy, -viewAxis[0], tint, fade, additive );
	}

	void					OrientedQuad( const idMaterial *material, const idVec3 &center, const idVec3 &left, const idVec3 &up, const idVec3 &normal, const idVec3 &tint, float fade, bool additive ) {
		static const idVec2 st[4] = { idVec2( 0, 0 ), idVec2( 1, 0 ), idVec2( 1, 1 ), idVec2( 0, 1 ) };
		idVec3 p[4];
		p[0] = center + left + up;
		p[1] = center - left + up;
		p[2] = center - left - up;
		p[3] = center + left - up;
		Quad( material, p, st, normal, tint, fade, additive );
	}

	// quad from a to b, width w, turned to face the view around the line
	void					Beam( const idMaterial *material, const idVec3 &a, const idVec3 &b, float w, float s0, float s1, const idVec3 &tint, float fade, bool additive ) {
		idVec3 dir = b - a;
		const float len = dir.Normalize();
		if ( len < 0.001f ) {
			return;
		}
		idVec3 toView = viewOrigin - ( a + b ) * 0.5f;
		idVec3 side = dir.Cross( toView );
		if ( side.Normalize() < 0.0001f ) {
			side = viewAxis[1];
		}
		side *= w;
		idVec3 p[4] = { a + side, b + side, b - side, a - side };
		idVec2 st[4] = { idVec2( s0, 0 ), idVec2( s1, 0 ), idVec2( s1, 1 ), idVec2( s0, 1 ) };
		toView.Normalize();
		Quad( material, p, st, toView, tint, fade, additive );
	}
};

/*
====================
idFxRenderModel::Bounds
====================
*/
idBounds idFxRenderModel::Bounds( const struct renderEntity_s *ent ) const {
	if ( instance ) {
		return instance->bounds;
	}
	return idBounds( vec3_origin ).Expand( 8.0f );
}

/*
====================
idFxRenderModel::InstantiateDynamicModel
====================
*/
idRenderModel *idFxRenderModel::InstantiateDynamicModel( const struct renderEntity_s *ent, const struct viewDef_s *view, idRenderModel *cachedModel ) {
	delete cachedModel;
	if ( ent == NULL || view == NULL || instance == NULL ) {
		return NULL;
	}
	idRenderModelStatic *snapshot = new idRenderModelStatic;
	snapshot->InitEmpty( "_fxSnapshot" );
	effectSystemLocal.BuildGeometry( instance, view, snapshot );
	return snapshot;
}

/*
====================
idEffectSystemLocal::BuildGeometry
====================
*/
void idEffectSystemLocal::BuildGeometry( idFxInstance *inst, const viewDef_t *view, idRenderModelStatic *out ) {
	const idDeclEffect *decl = inst->parms.effect;
	const int time = view->renderView.time;

	idFxGeometry geo;
	geo.viewOrigin = view->renderView.vieworg;
	geo.viewAxis = view->renderView.viewaxis;

	for ( int segNum = 0; segNum < decl->segments.Num() && segNum < inst->segs.Num(); segNum++ ) {
		const fxSegment_t *seg = decl->segments[segNum];
		const fxSegmentState_t &state = inst->segs[segNum];
		if ( !seg->hasParticle || state.particles.Num() == 0 ) {
			continue;
		}
		const fxParticle_t &part = seg->particle;
		const bool additive = ( part.flags & FXPF_ADDITIVE ) != 0;

		if ( part.type == FXPT_LINKED ) {
			// one strip through the live particles in spawn order
			fxParticleState_t prev;
			bool havePrev = false;
			const float tiling = part.tiling > 0.0f ? part.tiling : 0.0f;
			float s = 0.0f;
			for ( int i = 0; i < state.particles.Num(); i++ ) {
				const fxLiveParticle_t &p = state.particles[i];
				if ( time < p.birth ) {
					continue;
				}
				fxParticleState_t cur;
				FX_EvalParticle( inst, seg, p, time, cur );
				if ( havePrev ) {
					const float segLen = ( cur.pos - prev.pos ).Length();
					const float s1 = tiling > 0.0f ? s + segLen / tiling : (float)i / Max( 1, state.particles.Num() - 1 );
					geo.Beam( part.material, prev.pos, cur.pos, ( prev.size.x + cur.size.x ) * 0.5f, s, s1, ( prev.tint + cur.tint ) * 0.5f, ( prev.fade + cur.fade ) * 0.5f, additive );
					s = s1;
				}
				prev = cur;
				havePrev = true;
			}
			continue;
		}

		for ( int i = 0; i < state.particles.Num(); i++ ) {
			const fxLiveParticle_t &p = state.particles[i];
			if ( time < p.birth ) {
				continue;
			}
			if ( time >= p.birth + p.life && !( part.flags & FXPF_PERSIST ) ) {
				continue;	// retired at the next RunFrame; persistent ones are retired there too
			}
			fxParticleState_t st;
			FX_EvalParticle( inst, seg, p, time, st );
			if ( st.fade <= 0.0f && !additive ) {
				continue;
			}

			switch ( part.type ) {
				case FXPT_SPRITE: {
					geo.Sprite( part.material, st.pos, st.size.x, st.size.y, st.rotate, st.tint, st.fade, additive );
					if ( part.trailType == FXTRAIL_BURN && part.trailCount[1] > 0.0f ) {
						const int count = Min( 16, idMath::Ftoi( part.trailCount[1] ) );
						const float stepMs = part.trailTime[1] * 1000.0f / Max( 1, count );
						for ( int k = 1; k <= count; k++ ) {
							const int t = time - idMath::Ftoi( stepMs * k );
							if ( t < p.birth ) {
								break;
							}
							fxParticleState_t old;
							FX_EvalParticle( inst, seg, p, t, old );
							const float f = 1.0f - (float)k / ( count + 1 );
							geo.Sprite( part.trailMaterial ? part.trailMaterial : part.material, old.pos, old.size.x, old.size.y, old.rotate, old.tint, old.fade * f, additive );
						}
					} else if ( part.trailType == FXTRAIL_MOTION && part.trailTime[1] > 0.0f ) {
						const int t = Max( p.birth, time - idMath::Ftoi( part.trailTime[1] * 1000.0f ) );
						fxParticleState_t old;
						FX_EvalParticle( inst, seg, p, t, old );
						geo.Beam( part.trailMaterial ? part.trailMaterial : part.material, old.pos, st.pos, st.size.x, 0.0f, 1.0f, st.tint, st.fade, additive );
					}
					break;
				}
				case FXPT_ORIENTED: {
					const idAngles ang( st.angle.x * 360.0f, st.angle.y * 360.0f, st.angle.z * 360.0f );
					const idMat3 &frame = ( seg->flags & FXSF_LOCKED ) ? inst->parms.axis : p.axis;
					const idMat3 rot = ang.ToMat3() * frame;
					idVec3 normal = rot[0];
					if ( part.flags & FXPF_FLIPNORMAL ) {
						normal = -normal;
					}
					geo.OrientedQuad( part.material, st.pos, rot[1] * st.size.x, rot[2] * st.size.y, normal, st.tint, st.fade, additive );
					break;
				}
				case FXPT_LINE: {
					const float len = st.length.Length();
					const float s1 = ( part.tiling > 0.0f ) ? len / part.tiling : 1.0f;
					geo.Beam( part.material, st.pos, st.pos + st.length, st.size.x, 0.0f, s1, st.tint, st.fade, additive );
					break;
				}
				case FXPT_ELECTRICITY: {
					// jittered polyline; the jitter pattern changes jitterRate times a second
					const float len = st.length.Length();
					if ( len < 0.001f ) {
						break;
					}
					const int numSegs = idMath::ClampInt( 2, 32, idMath::Ftoi( len / 24.0f ) + 2 );
					const int tick = ( part.jitterRate > 0.0f ) ? idMath::Ftoi( time * 0.001f * part.jitterRate ) : 0;
					const idVec3 dir = st.length / len;
					idVec3 side, up;
					dir.NormalVectors( side, up );
					for ( int fork = 0; fork <= part.fork; fork++ ) {
						idRandom jr( p.seed + tick * 7919 + fork * 104729 );
						idVec3 a = st.pos;
						idVec3 forkStart = st.pos;
						float forkLen = len;
						if ( fork > 0 ) {
							// forks branch off a random point and run a third of the length
							forkStart = st.pos + st.length * jr.RandomFloat() * 0.7f;
							forkLen = len * 0.33f;
							a = forkStart;
						}
						for ( int k = 1; k <= numSegs; k++ ) {
							const float f = (float)k / numSegs;
							idVec3 b = forkStart + dir * ( forkLen * f );
							if ( k < numSegs || fork > 0 ) {
								float j = jr.CRandomFloat();
								if ( part.jitterTable ) {
									j *= part.jitterTable->TableLookup( f );
								}
								b += side * ( j * part.jitterSize.y ) + up * ( jr.CRandomFloat() * part.jitterSize.z ) + dir * ( jr.CRandomFloat() * part.jitterSize.x );
							}
							geo.Beam( part.material, a, b, st.size.x, (float)( k - 1 ) / numSegs, f, st.tint, st.fade, additive );
							a = b;
						}
					}
					break;
				}
				case FXPT_MODEL: {
					idRenderModel *model = part.model.Length() ? renderModelManager->FindModel( part.model ) : NULL;
					if ( model == NULL || model->IsDynamicModel() != DM_STATIC ) {
						break;
					}
					const idAngles ang( st.angle.x * 360.0f, st.angle.y * 360.0f, st.angle.z * 360.0f );
					const idMat3 &frame = ( seg->flags & FXSF_LOCKED ) ? inst->parms.axis : p.axis;
					const idMat3 rot = ang.ToMat3() * frame;
					for ( int s = 0; s < model->NumSurfaces(); s++ ) {
						const modelSurface_t *surf = model->Surface( s );
						if ( surf->geometry == NULL ) {
							continue;
						}
						fxSurfBuild_t *b = geo.Get( part.material ? part.material : surf->shader );
						const int base = b->verts.Num();
						for ( int v = 0; v < surf->geometry->numVerts; v++ ) {
							idDrawVert dv = surf->geometry->verts[v];
							const idVec3 scaled( dv.xyz.x * st.size.x, dv.xyz.y * st.size.y, dv.xyz.z * st.size.z );
							dv.xyz = st.pos + scaled * rot;
							dv.normal = dv.normal * rot;
							idFxGeometry::Color( dv, st.tint, st.fade, additive );
							b->verts.Append( dv );
						}
						for ( int x = 0; x < surf->geometry->numIndexes; x++ ) {
							b->indexes.Append( base + surf->geometry->indexes[x] );
						}
					}
					break;
				}
				default:
					break;
			}
		}
	}

	// hand the geometry to the renderer
	for ( int i = 0; i < geo.surfs.Num(); i++ ) {
		fxSurfBuild_t *b = geo.surfs[i];
		if ( b->indexes.Num() == 0 ) {
			continue;
		}
		srfTriangles_t *tri = R_AllocStaticTriSurf();
		R_AllocStaticTriSurfVerts( tri, b->verts.Num() );
		R_AllocStaticTriSurfIndexes( tri, b->indexes.Num() );
		R_AllocStaticTriSurfPlanes( tri, b->indexes.Num() );
		memcpy( tri->verts, b->verts.Ptr(), b->verts.Num() * sizeof( idDrawVert ) );
		memcpy( tri->indexes, b->indexes.Ptr(), b->indexes.Num() * sizeof( glIndex_t ) );
		tri->numVerts = b->verts.Num();
		tri->numIndexes = b->indexes.Num();
		tri->tangentsCalculated = false;
		tri->facePlanesCalculated = false;
		tri->bounds.Clear();
		for ( int v = 0; v < tri->numVerts; v++ ) {
			tri->bounds.AddPoint( tri->verts[v].xyz );
		}
		modelSurface_t surf;
		surf.id = i;
		surf.shader = b->material;
		surf.geometry = tri;
		out->AddSurface( surf );
	}
}

/*
===============================================================================

	Instances

===============================================================================
*/

/*
====================
idEffectSystemLocal::idEffectSystemLocal
====================
*/
idEffectSystemLocal::idEffectSystemLocal() {
	memset( &callbacks, 0, sizeof( callbacks ) );
	currentTime = 0;
}

/*
====================
idEffectSystemLocal::SetCallbacks
====================
*/
void idEffectSystemLocal::SetCallbacks( const fxCallbacks_t *cb ) {
	if ( cb ) {
		callbacks = *cb;
	} else {
		memset( &callbacks, 0, sizeof( callbacks ) );
	}
}

/*
====================
idEffectSystemLocal::GetInstance
====================
*/
idFxInstance *idEffectSystemLocal::GetInstance( fxHandle_t handle ) const {
	const int slot = ( handle & 0xffff ) - 1;
	const int serial = ( handle >> 16 ) & 0x7fff;
	if ( slot < 0 || slot >= instances.Num() || instances[slot] == NULL || serials[slot] != serial ) {
		return NULL;
	}
	return instances[slot];
}

/*
====================
idEffectSystemLocal::FindEffect
====================
*/
const idDeclEffect *idEffectSystemLocal::FindEffect( const char *name ) const {
	if ( name == NULL || !name[0] ) {
		return NULL;
	}
	const idDecl *decl = declManager->FindType( DECL_Q4_EFFECT, name, false );
	return static_cast<const idDeclEffect *>( decl );
}

/*
====================
idEffectSystemLocal::GetDuration
====================
*/
int idEffectSystemLocal::GetDuration( const idDeclEffect *effect ) const {
	if ( effect == NULL ) {
		return 0;
	}
	if ( effect->hasLoopingParts ) {
		return -1;
	}
	float longest = 0.0f;
	for ( int i = 0; i < effect->segments.Num(); i++ ) {
		const fxSegment_t *seg = effect->segments[i];
		float t = seg->start[1] + Max( 0.0f, seg->duration[1] );
		if ( seg->hasParticle ) {
			t += seg->particle.duration[1];
		}
		longest = Max( longest, t );
	}
	return idMath::Ftoi( longest * 1000.0f );
}

/*
====================
idEffectSystemLocal::Play
====================
*/
fxHandle_t idEffectSystemLocal::Play( const fxPlayParms_t &parms, int time ) {
	if ( !fx_enable.GetBool() || parms.effect == NULL || parms.renderWorld == NULL ) {
		return 0;
	}
	int slot;
	for ( slot = 0; slot < instances.Num(); slot++ ) {
		if ( instances[slot] == NULL ) {
			break;
		}
	}
	if ( slot == instances.Num() ) {
		if ( slot >= FX_MAX_INSTANCES ) {
			common->DPrintf( "effect '%s' dropped: too many effects\n", parms.effect->GetName() );
			return 0;
		}
		instances.Append( NULL );
		serials.Append( 0 );
	}
	serials[slot] = ( serials[slot] + 1 ) & 0x7fff;

	idFxInstance *inst = new idFxInstance;
	inst->handle = ( slot + 1 ) | ( serials[slot] << 16 );
	inst->parms = parms;
	inst->startTime = time;
	inst->stopTime = -1;
	inst->lastTime = time;
	inst->finished = false;
	inst->random.SetSeed( inst->handle * 31337 + time );
	inst->emitter = NULL;
	inst->bounds.Clear();
	inst->bounds.AddPoint( parms.origin );
	inst->bounds.ExpandSelf( Max( 8.0f, parms.effect->size ) );
	instances[slot] = inst;

	const idDeclEffect *decl = parms.effect;
	inst->segs.SetNum( decl->segments.Num() );
	for ( int i = 0; i < decl->segments.Num(); i++ ) {
		const fxSegment_t *seg = decl->segments[i];
		fxSegmentState_t &s = inst->segs[i];
		s.skipped = ( seg->detail > fx_detail.GetFloat() + 0.001f );
		s.started = false;
		s.active = false;
		s.cycleStart = time + idMath::Ftoi( ( seg->start[0] + ( seg->start[1] - seg->start[0] ) * inst->random.RandomFloat() ) * 1000.0f );
		s.cycleEnd = s.cycleStart;
		s.lastEmit = s.cycleStart;
		s.emitAccum = 0.0f;
		s.lastOrigin = parms.origin;
		s.spawnSerial = 0;
		s.light = -1;
		s.lightBirth = 0;
		s.lightLife = 0;
		s.child = 0;
		s.soundPlaying = false;
		s.shakeStart = s.shakeEnd = 0;
	}
	// trail segments only spawn behind particles that name them
	for ( int i = 0; i < decl->segments.Num(); i++ ) {
		const fxSegment_t *seg = decl->segments[i];
		if ( seg->hasParticle && seg->particle.trailType == FXTRAIL_EFFECT ) {
			const int trailSeg = decl->FindSegment( seg->particle.trailName );
			if ( trailSeg >= 0 && trailSeg != i ) {
				inst->segs[trailSeg].skipped = true;
				inst->segs[trailSeg].started = true;	// keeps its particle list alive
			}
		}
	}

	// render entity
	inst->model = new idFxRenderModel( inst );
	inst->model->InitEmpty( decl->GetName() );
	memset( &inst->renderEntity, 0, sizeof( inst->renderEntity ) );
	inst->renderEntity.hModel = inst->model;
	inst->renderEntity.origin.Zero();
	inst->renderEntity.axis.Identity();
	inst->renderEntity.bounds = inst->bounds;
	inst->renderEntity.noShadow = true;
	inst->renderEntity.noSelfShadow = true;
	inst->renderEntity.suppressSurfaceInViewID = parms.suppressSurfaceInViewID;
	inst->renderEntity.allowSurfaceInViewID = parms.allowSurfaceInViewID;
	inst->renderEntity.weaponDepthHack = parms.weaponDepthHack;
	for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
		inst->renderEntity.shaderParms[i] = parms.shaderParms[i];
	}
	inst->renderEntity.shaderParms[SHADERPARM_TIMEOFFSET] = -MS2SEC( time );
	inst->entityHandle = parms.renderWorld->AddEntityDef( &inst->renderEntity );

	if ( fx_debug.GetBool() ) {
		common->Printf( "fx: play %s (%d) at %d\n", decl->GetName(), inst->handle, time );
	}

	AdvanceInstance( inst, time );
	return inst->handle;
}

/*
====================
idEffectSystemLocal::Update
====================
*/
bool idEffectSystemLocal::Update( fxHandle_t handle, const fxPlayParms_t &parms, int time ) {
	idFxInstance *inst = GetInstance( handle );
	if ( inst == NULL ) {
		return false;
	}
	const idDeclEffect *decl = inst->parms.effect;	// the effect of a playing instance can't change
	inst->parms = parms;
	inst->parms.effect = decl;
	inst->renderEntity.suppressSurfaceInViewID = parms.suppressSurfaceInViewID;
	inst->renderEntity.allowSurfaceInViewID = parms.allowSurfaceInViewID;
	inst->renderEntity.weaponDepthHack = parms.weaponDepthHack;
	for ( int i = 0; i < MAX_ENTITY_SHADER_PARMS; i++ ) {
		if ( i != SHADERPARM_TIMEOFFSET ) {
			inst->renderEntity.shaderParms[i] = parms.shaderParms[i];
		}
	}
	return true;
}

/*
====================
idEffectSystemLocal::Stop
====================
*/
void idEffectSystemLocal::Stop( fxHandle_t handle, int time ) {
	idFxInstance *inst = GetInstance( handle );
	if ( inst == NULL || inst->stopTime >= 0 ) {
		return;
	}
	inst->stopTime = time;
	const idDeclEffect *decl = inst->parms.effect;
	for ( int i = 0; i < inst->segs.Num(); i++ ) {
		fxSegmentState_t &s = inst->segs[i];
		s.active = false;
		if ( s.child ) {
			Stop( s.child, time );
		}
		if ( s.soundPlaying && inst->emitter && ( decl->segments[i]->flags & FXSF_CONSTANT ) ) {
			inst->emitter->StopSound( i + 1 );
			s.soundPlaying = false;
		}
	}
	if ( fx_debug.GetBool() ) {
		common->Printf( "fx: stop %s (%d) at %d\n", decl->GetName(), handle, time );
	}
}

/*
====================
idEffectSystemLocal::FreeInstance
====================
*/
void idEffectSystemLocal::FreeInstance( idFxInstance *inst ) {
	for ( int i = 0; i < inst->segs.Num(); i++ ) {
		fxSegmentState_t &s = inst->segs[i];
		if ( s.light >= 0 ) {
			inst->parms.renderWorld->FreeLightDef( s.light );
			s.light = -1;
		}
		if ( s.child ) {
			Free( s.child );
			s.child = 0;
		}
	}
	if ( inst->entityHandle >= 0 ) {
		inst->parms.renderWorld->FreeEntityDef( inst->entityHandle );
		inst->entityHandle = -1;
	}
	if ( inst->emitter ) {
		// looping sounds stop with the effect, one-shots play out
		inst->emitter->Free( false );
		inst->emitter = NULL;
	}
	delete inst->model;
	inst->model = NULL;
	delete inst;
}

/*
====================
idEffectSystemLocal::Free
====================
*/
void idEffectSystemLocal::Free( fxHandle_t handle ) {
	idFxInstance *inst = GetInstance( handle );
	if ( inst == NULL ) {
		return;
	}
	instances[( handle & 0xffff ) - 1] = NULL;
	FreeInstance( inst );
}

/*
====================
idEffectSystemLocal::IsActive
====================
*/
bool idEffectSystemLocal::IsActive( fxHandle_t handle ) const {
	const idFxInstance *inst = GetInstance( handle );
	return inst != NULL && !inst->finished;
}

/*
====================
idEffectSystemLocal::FreeAll
====================
*/
void idEffectSystemLocal::FreeAll( void ) {
	for ( int i = 0; i < instances.Num(); i++ ) {
		if ( instances[i] ) {
			idFxInstance *inst = instances[i];
			instances[i] = NULL;
			FreeInstance( inst );
		}
	}
}

/*
====================
idEffectSystemLocal::Purge

	At shutdown the render and sound worlds may already be gone: only release our own memory.
====================
*/
void idEffectSystemLocal::Purge( void ) {
	for ( int i = 0; i < instances.Num(); i++ ) {
		if ( instances[i] ) {
			delete instances[i]->model;
			delete instances[i];
		}
	}
	instances.Clear();
	serials.Clear();
	memset( &callbacks, 0, sizeof( callbacks ) );
}

/*
====================
idEffectSystemLocal::DistanceAttenuation

	1 inside the near distance, 0 beyond the far distance.
====================
*/
float idEffectSystemLocal::DistanceAttenuation( const fxSegment_t *seg, const idVec3 &origin, const idVec3 &viewOrigin ) const {
	const float nearDist = seg->attenuation[0];
	const float farDist = seg->attenuation[1];
	if ( farDist <= nearDist ) {
		return 1.0f;
	}
	const float d = ( origin - viewOrigin ).Length();
	float f = 1.0f - ( d - nearDist ) / ( farDist - nearDist );
	f = idMath::ClampFloat( 0.0f, 1.0f, f );
	if ( seg->flags & FXSF_INVERSEATTENUATE ) {
		f = 1.0f - f;
	}
	return f;
}

/*
====================
idEffectSystemLocal::PlayChild
====================
*/
fxHandle_t idEffectSystemLocal::PlayChild( idFxInstance *inst, const char *effectName, const idVec3 &origin, const idMat3 &axis, bool autoFree, int time ) {
	const idDeclEffect *child = FindEffect( effectName );
	if ( child == NULL || child == inst->parms.effect ) {
		return 0;
	}
	fxPlayParms_t p = inst->parms;
	p.effect = child;
	p.origin = origin;
	p.axis = axis;
	p.autoFree = autoFree;
	p.loop = false;
	return Play( p, time );
}

/*
====================
idEffectSystemLocal::InitParticle
====================
*/
void idEffectSystemLocal::InitParticle( idFxInstance *inst, int segNum, fxLiveParticle_t &p, int birth, int index, int count, const idVec3 *spawnOrigin ) {
	const fxSegment_t *seg = inst->parms.effect->segments[segNum];
	const fxParticle_t &part = seg->particle;

	p.birth = birth;
	p.seed = inst->random.RandomInt();
	idRandom rnd( p.seed );
	p.life = idMath::Ftoi( ( part.duration[0] + ( part.duration[1] - part.duration[0] ) * rnd.RandomFloat() ) * 1000.0f );
	p.life = Max( 1, p.life );
	p.gravity = part.gravity[0] + ( part.gravity[1] - part.gravity[0] ) * rnd.RandomFloat();
	p.origin = spawnOrigin ? *spawnOrigin : inst->parms.origin;
	p.axis = inst->parms.axis;
	p.trailAccum = 0.0f;

	idVec3 endLocal = vec3_origin;
	if ( inst->parms.hasEndOrigin ) {
		const idVec3 d = inst->parms.endOrigin - p.origin;	// world -> effect space
		endLocal.Set( d * inst->parms.axis[0], d * inst->parms.axis[1], d * inst->parms.axis[2] );
	}
	for ( int i = 0; i < FXPARM_COUNT; i++ ) {
		const fxParm_t &parm = part.parms[i];
		p.start[i] = FX_SampleDomain( parm.start, i, rnd, index, count, endLocal, inst->parms.attenuation, FX_DefaultStart( i ) );
		if ( parm.end.type != FXDOMAIN_NONE ) {
			p.end[i] = FX_SampleDomain( parm.end, i, rnd, index, count, endLocal, inst->parms.attenuation, vec3_origin );
			if ( parm.end.flags & FXDF_RELATIVE ) {
				p.end[i] += p.start[i];
			}
		} else {
			p.end[i].Zero();
		}
	}
	p.lastWorldPos = p.origin + p.start[FXPARM_POSITION] * p.axis;
}

/*
====================
idEffectSystemLocal::SpawnParticles

	Spawns count particles with birth times spread between time0 and time1.
====================
*/
void idEffectSystemLocal::SpawnParticles( idFxInstance *inst, int segNum, int count, int time0, int time1, const idVec3 *spawnOrigin ) {
	const fxSegment_t *seg = inst->parms.effect->segments[segNum];
	fxSegmentState_t &state = inst->segs[segNum];
	if ( count <= 0 || !seg->hasParticle ) {
		return;
	}
	int cap = fx_maxParticles.GetInteger();
	if ( seg->particleCap > 0 ) {
		cap = Min( cap, seg->particleCap );
	}

	for ( int i = 0; i < count; i++ ) {
		if ( state.particles.Num() >= cap ) {
			break;
		}
		const int birth = ( count > 1 ) ? time0 + ( time1 - time0 ) * i / ( count - 1 ) : time1;
		fxLiveParticle_t p;
		InitParticle( inst, segNum, p, birth, i, count, spawnOrigin );
		state.spawnSerial++;

		if ( seg->particle.type == FXPT_DEBRIS ) {
			// the game owns debris entities
			if ( callbacks.SpawnEntity && seg->particle.entityDef.Length() ) {
				const idVec3 worldPos = p.origin + p.start[FXPARM_POSITION] * p.axis;
				const idVec3 worldVel = p.start[FXPARM_VELOCITY] * p.axis;
				callbacks.SpawnEntity( callbacks.userData, seg->particle.entityDef, worldPos, p.axis, worldVel );
			}
			continue;
		}
		state.particles.Append( p );
	}
}

/*
====================
idEffectSystemLocal::ProjectDecal
====================
*/
void idEffectSystemLocal::ProjectDecal( idFxInstance *inst, const fxSegment_t *seg, int time ) {
	const fxParticle_t &part = seg->particle;
	if ( part.material == NULL ) {
		return;
	}
	idRandom rnd( inst->random.RandomInt() );
	const idVec3 size = FX_SampleDomain( part.parms[FXPARM_SIZE].start, FXPARM_SIZE, rnd, 0, 1, vec3_origin, 1.0f, idVec3( 8.0f, 8.0f, 8.0f ) );
	const float rotate = FX_SampleDomain( part.parms[FXPARM_ROTATE].start, FXPARM_ROTATE, rnd, 0, 1, vec3_origin, 1.0f, vec3_origin ).x;

	// the effect's forward axis is the surface normal; project against it, like the Doom 3 game does
	const idVec3 dir = -inst->parms.axis[0];
	const float depth = Max( 8.0f, Max( size.x, size.y ) * 0.5f );
	float s, c;
	idMath::SinCos( rotate * idMath::TWO_PI, s, c );
	const idVec3 left = inst->parms.axis[1] * c + inst->parms.axis[2] * s;
	const idVec3 up = inst->parms.axis[2] * c - inst->parms.axis[1] * s;
	const idVec3 windingOrigin = inst->parms.origin + dir * depth;
	const idVec3 projectionOrigin = inst->parms.origin - dir * depth;
	const float hx = size.x * 0.5f;
	const float hy = size.y * 0.5f;

	idFixedWinding winding;
	// the winding has to face the projection origin, or the projection depth is negative and the decal is lost
	winding += idVec5( windingOrigin + left * hx - up * hy, idVec2( 1, 0 ) );
	winding += idVec5( windingOrigin - left * hx - up * hy, idVec2( 0, 0 ) );
	winding += idVec5( windingOrigin - left * hx + up * hy, idVec2( 0, 1 ) );
	winding += idVec5( windingOrigin + left * hx + up * hy, idVec2( 1, 1 ) );
	inst->parms.renderWorld->ProjectDecalOntoWorld( winding, projectionOrigin, true, depth * 0.5f, part.material, time );
}

/*
====================
idEffectSystemLocal::UpdateLight
====================
*/
void idEffectSystemLocal::UpdateLight( idFxInstance *inst, int segNum, int time ) {
	const fxSegment_t *seg = inst->parms.effect->segments[segNum];
	fxSegmentState_t &s = inst->segs[segNum];
	if ( s.light < 0 ) {
		return;
	}
	if ( time >= s.lightParticle.birth + s.lightParticle.life && !( seg->particle.flags & FXPF_PERSIST ) ) {
		inst->parms.renderWorld->FreeLightDef( s.light );
		s.light = -1;
		return;
	}
	fxParticleState_t st;
	FX_EvalParticle( inst, seg, s.lightParticle, time, st );

	renderLight_t light;
	memset( &light, 0, sizeof( light ) );
	light.origin = st.pos;
	light.axis.Identity();
	light.pointLight = true;
	light.lightRadius = st.size;
	for ( int i = 0; i < 3; i++ ) {
		if ( light.lightRadius[i] < 1.0f ) {
			light.lightRadius[i] = 1.0f;
		}
	}
	light.shader = seg->particle.material;
	light.noShadows = !( seg->particle.flags & FXPF_SHADOWS );
	light.noSpecular = !( seg->particle.flags & FXPF_SPECULAR );
	const float fade = idMath::ClampFloat( 0.0f, 1.0f, st.fade );
	light.shaderParms[SHADERPARM_RED] = st.tint.x * fade;
	light.shaderParms[SHADERPARM_GREEN] = st.tint.y * fade;
	light.shaderParms[SHADERPARM_BLUE] = st.tint.z * fade;
	light.shaderParms[SHADERPARM_ALPHA] = 1.0f;
	light.suppressLightInViewID = inst->parms.suppressSurfaceInViewID;
	light.allowLightInViewID = inst->parms.allowSurfaceInViewID;
	inst->parms.renderWorld->UpdateLightDef( s.light, &light );
}

/*
====================
idEffectSystemLocal::StartSegment

	Starts a cycle of a segment at the given time.
====================
*/
void idEffectSystemLocal::StartSegment( idFxInstance *inst, int segNum, int time ) {
	const fxSegment_t *seg = inst->parms.effect->segments[segNum];
	fxSegmentState_t &s = inst->segs[segNum];
	s.started = true;
	s.active = true;
	s.lastEmit = time;
	s.emitAccum = 0.0f;
	s.lastOrigin = inst->parms.origin;

	float duration = seg->duration[0] + ( seg->duration[1] - seg->duration[0] ) * inst->random.RandomFloat();
	if ( seg->duration[0] < 0.0f ) {
		// no duration key: an emitter runs a second, everything else is instant
		duration = ( seg->type == FXSEG_EMITTER || seg->type == FXSEG_TRAIL ) ? 1.0f : 0.0f;
	}
	s.cycleStart = time;
	s.cycleEnd = time + idMath::Ftoi( duration * 1000.0f );

	float atten = 1.0f;
	if ( seg->flags & FXSF_ATTENUATEEMITTER ) {
		atten = inst->parms.attenuation;
	}

	switch ( seg->type ) {
		case FXSEG_SPAWNER: {
			int count;
			if ( seg->density[1] > 0.0f && inst->parms.hasEndOrigin ) {
				const float len = ( inst->parms.endOrigin - inst->parms.origin ).Length();
				count = idMath::Ftoi( ( seg->density[0] + ( seg->density[1] - seg->density[0] ) * inst->random.RandomFloat() ) * len / fx_densityUnits.GetFloat() );
			} else {
				count = idMath::Ftoi( seg->count[0] + ( seg->count[1] - seg->count[0] ) * inst->random.RandomFloat() + 0.5f );
			}
			count = idMath::Ftoi( count * atten + 0.5f );
			SpawnParticles( inst, segNum, Max( count, ( atten > 0.0f && count == 0 && seg->count[1] > 0.0f ) ? 1 : 0 ), time, time, NULL );
			s.active = false;
			break;
		}
		case FXSEG_SOUND:
			if ( seg->soundShader && inst->parms.soundWorld ) {
				if ( inst->emitter == NULL ) {
					inst->emitter = inst->parms.soundWorld->AllocSoundEmitter();
				}
				if ( inst->emitter ) {
					soundShaderParms_t sp;
					memset( &sp, 0, sizeof( sp ) );
					inst->emitter->UpdateEmitter( inst->parms.origin, inst->parms.soundListenerId, &sp );
					inst->emitter->StartSound( seg->soundShader, segNum + 1, inst->random.RandomFloat(), 0 );
					const float vol = seg->volume[0] + ( seg->volume[1] - seg->volume[0] ) * inst->random.RandomFloat();
					if ( vol != 0.0f ) {
						sp.volume = vol;
						inst->emitter->ModifySound( segNum + 1, &sp );
					}
					s.soundPlaying = true;
				}
			}
			s.active = false;
			break;
		case FXSEG_LIGHT:
			if ( seg->hasParticle ) {
				if ( s.light < 0 ) {
					renderLight_t light;
					memset( &light, 0, sizeof( light ) );
					light.pointLight = true;
					light.origin = inst->parms.origin;
					light.axis.Identity();
					light.lightRadius.Set( 1.0f, 1.0f, 1.0f );
					s.light = inst->parms.renderWorld->AddLightDef( &light );
				}
				InitParticle( inst, segNum, s.lightParticle, time, 0, 1, NULL );
				UpdateLight( inst, segNum, time );
			}
			s.active = false;
			break;
		case FXSEG_DECAL:
			if ( seg->hasParticle ) {
				ProjectDecal( inst, seg, time );
			}
			s.active = false;
			break;
		case FXSEG_SHAKE:
		case FXSEG_DOUBLEVISION:
			s.shakeStart = time;
			s.shakeEnd = s.cycleEnd;
			s.active = false;
			break;
		case FXSEG_EFFECT:
			if ( s.child == 0 ) {
				s.child = PlayChild( inst, seg->effectName, inst->parms.origin, inst->parms.axis, false, time );
			}
			s.active = false;
			break;
		default:
			break;
	}
}

/*
====================
idEffectSystemLocal::AdvanceSegment
====================
*/
void idEffectSystemLocal::AdvanceSegment( idFxInstance *inst, int segNum, int time ) {
	const idDeclEffect *decl = inst->parms.effect;
	const fxSegment_t *seg = decl->segments[segNum];
	fxSegmentState_t &s = inst->segs[segNum];
	const bool stopped = inst->stopTime >= 0;

	if ( !s.skipped ) {
		if ( !s.started ) {
			if ( !stopped && time >= s.cycleStart ) {
				StartSegment( inst, segNum, s.cycleStart );
			}
		}

		// continuous spawning
		if ( s.started && s.active && !stopped && ( seg->type == FXSEG_EMITTER || seg->type == FXSEG_TRAIL ) ) {
			const int t1 = Min( time, s.cycleEnd );
			if ( t1 > s.lastEmit ) {
				const float atten = ( seg->flags & FXSF_ATTENUATEEMITTER ) ? inst->parms.attenuation : 1.0f;
				if ( seg->density[1] > 0.0f || seg->type == FXSEG_TRAIL ) {
					// spawn along the distance the effect travelled
					const float moved = ( inst->parms.origin - s.lastOrigin ).Length();
					const float density = seg->density[1] > 0.0f ? ( seg->density[0] + seg->density[1] ) * 0.5f : ( seg->count[0] + seg->count[1] ) * 0.5f;
					s.emitAccum += density * moved / fx_densityUnits.GetFloat() * atten;
					// trails spread their particles along the path
					const int n = idMath::Ftoi( s.emitAccum );
					for ( int k = 0; k < n; k++ ) {
						const float f = ( k + 1.0f ) / n;
						const idVec3 at = s.lastOrigin + ( inst->parms.origin - s.lastOrigin ) * f;
						SpawnParticles( inst, segNum, 1, t1, t1, &at );
					}
					s.emitAccum -= n;
				} else {
					const float rate = ( seg->count[0] + seg->count[1] ) * 0.5f * atten;
					s.emitAccum += rate * ( t1 - s.lastEmit ) * 0.001f;
					const int n = idMath::Ftoi( s.emitAccum );
					SpawnParticles( inst, segNum, n, s.lastEmit, t1, NULL );
					s.emitAccum -= n;
				}
				s.lastEmit = t1;
				s.lastOrigin = inst->parms.origin;
			}
		}

		// end of a cycle
		if ( s.started && time >= s.cycleEnd && !stopped ) {
			s.active = false;
			const bool repeat = ( seg->flags & FXSF_CONSTANT ) || inst->parms.loop;
			if ( repeat && seg->type != FXSEG_EFFECT && seg->type != FXSEG_DECAL ) {
				// instant segments repeat once their particles have lived
				int cycle = s.cycleEnd - s.cycleStart;
				if ( cycle <= 0 ) {
					cycle = idMath::Ftoi( ( seg->hasParticle ? seg->particle.duration[1] : 0.0f ) * 1000.0f );
					if ( seg->type == FXSEG_SOUND ) {
						cycle = Max( cycle, s.soundPlaying && inst->emitter && inst->emitter->CurrentlyPlaying() ? 0 : 1 );
						if ( cycle == 0 ) {
							cycle = -1;
						}
					}
				}
				if ( cycle > 0 && time >= s.cycleStart + Max( cycle, 16 ) ) {
					StartSegment( inst, segNum, s.cycleStart + Max( cycle, 16 ) );
				}
			}
		}
	}

	// particles: retire dead ones, run timeout effects and named trails
	// persistent particles hold their end state: until the effect stops when it loops, for
	// fx_persistTime when it is a one-shot (nothing stops those, they would stay forever)
	const bool persist = seg->hasParticle && ( seg->particle.flags & FXPF_PERSIST ) && !stopped;
	const bool holdForever = decl->hasLoopingParts || inst->parms.loop;
	const int persistHold = persist ? ( holdForever ? 0x3fffffff : fx_persistTime.GetInteger() ) : 0;
	for ( int i = 0; i < s.particles.Num(); i++ ) {
		fxLiveParticle_t &p = s.particles[i];
		if ( time >= p.birth + p.life && ( !persist || time - ( p.birth + p.life ) >= persistHold ) ) {
			if ( seg->particle.timeoutEffect.Length() ) {
				fxParticleState_t st;
				FX_EvalParticle( inst, seg, p, p.birth + p.life, st );
				PlayChild( inst, seg->particle.timeoutEffect, st.pos, inst->parms.axis, true, time );
			}
			s.particles.RemoveIndex( i );
			i--;
			continue;
		}
		if ( seg->particle.trailType == FXTRAIL_EFFECT && time >= p.birth ) {
			const int trailSeg = decl->FindSegment( seg->particle.trailName );
			if ( trailSeg >= 0 && trailSeg != segNum ) {
				const fxSegment_t *ts = decl->segments[trailSeg];
				fxParticleState_t st;
				FX_EvalParticle( inst, seg, p, time, st );
				const float rate = ( ts->count[0] + ts->count[1] ) * 0.5f;
				const float moved = ( st.pos - p.lastWorldPos ).Length();
				if ( ts->density[1] > 0.0f ) {
					p.trailAccum += ( ts->density[0] + ts->density[1] ) * 0.5f * moved / fx_densityUnits.GetFloat();
				} else {
					p.trailAccum += rate * ( time - inst->lastTime ) * 0.001f;
				}
				const int n = idMath::Ftoi( p.trailAccum );
				for ( int k = 0; k < n; k++ ) {
					const idVec3 at = p.lastWorldPos + ( st.pos - p.lastWorldPos ) * ( ( k + 1.0f ) / n );
					SpawnParticles( inst, trailSeg, 1, time, time, &at );
				}
				p.trailAccum -= n;
				p.lastWorldPos = st.pos;
			}
		}
	}

	// light follows its particle
	if ( seg->type == FXSEG_LIGHT ) {
		if ( stopped && s.light >= 0 && ( seg->flags & FXSF_CONSTANT ) ) {
			inst->parms.renderWorld->FreeLightDef( s.light );
			s.light = -1;
		}
		UpdateLight( inst, segNum, time );
	}

	// nested effect follows us
	if ( s.child ) {
		idFxInstance *child = GetInstance( s.child );
		if ( child == NULL ) {
			s.child = 0;
		} else {
			fxPlayParms_t p = inst->parms;
			p.effect = child->parms.effect;
			p.autoFree = false;
			p.loop = false;
			Update( s.child, p, time );
		}
	}

	// one-shot sounds are done when the emitter goes quiet
	if ( s.soundPlaying && inst->emitter && !inst->emitter->CurrentlyPlaying() ) {
		s.soundPlaying = false;
	}
}

/*
====================
idEffectSystemLocal::AdvanceInstance
====================
*/
void idEffectSystemLocal::AdvanceInstance( idFxInstance *inst, int time ) {
	const idDeclEffect *decl = inst->parms.effect;

	for ( int i = 0; i < inst->segs.Num(); i++ ) {
		AdvanceSegment( inst, i, time );
	}

	if ( inst->emitter ) {
		soundShaderParms_t sp;
		memset( &sp, 0, sizeof( sp ) );
		inst->emitter->UpdateEmitter( inst->parms.origin, inst->parms.soundListenerId, &sp );
	}

	// bounds from the live particles, for culling
	idBounds b;
	b.Clear();
	b.AddPoint( inst->parms.origin );
	if ( inst->parms.hasEndOrigin ) {
		b.AddPoint( inst->parms.endOrigin );
	}
	bool finished = ( inst->stopTime >= 0 ) || !( decl->hasLoopingParts || inst->parms.loop );
	for ( int i = 0; i < inst->segs.Num(); i++ ) {
		const fxSegment_t *seg = decl->segments[i];
		const fxSegmentState_t &s = inst->segs[i];
		if ( !s.skipped && ( !s.started || s.active || time < s.cycleEnd ) && inst->stopTime < 0 ) {
			finished = false;
		}
		if ( s.particles.Num() || s.light >= 0 || ( s.child && IsActive( s.child ) ) ) {
			finished = false;
		}
		if ( ( seg->type == FXSEG_SHAKE || seg->type == FXSEG_DOUBLEVISION ) && time < s.shakeEnd ) {
			finished = false;
		}
		for ( int k = 0; k < s.particles.Num(); k++ ) {
			fxParticleState_t st;
			FX_EvalParticle( inst, seg, s.particles[k], Max( time, s.particles[k].birth ), st );
			const float r = Max( Max( idMath::Fabs( st.size.x ), idMath::Fabs( st.size.y ) ), idMath::Fabs( st.size.z ) );
			b.AddPoint( st.pos + idVec3( r, r, r ) );
			b.AddPoint( st.pos - idVec3( r, r, r ) );
			if ( seg->particle.type == FXPT_LINE || seg->particle.type == FXPT_ELECTRICITY ) {
				b.AddPoint( st.pos + st.length );
			}
		}
	}
	// room for particles spawned between game frames and for trails
	inst->bounds = b.Expand( 16.0f );
	inst->finished = finished;
	inst->lastTime = time;

	if ( inst->entityHandle >= 0 ) {
		inst->renderEntity.bounds = inst->bounds;
		inst->parms.renderWorld->UpdateEntityDef( inst->entityHandle, &inst->renderEntity );
		if ( fx_showBounds.GetBool() ) {
			inst->parms.renderWorld->DebugBounds( colorYellow, inst->bounds, vec3_origin, 0 );
		}
	}
}

/*
====================
idEffectSystemLocal::RunFrame
====================
*/
void idEffectSystemLocal::RunFrame( int time ) {
	currentTime = time;
	for ( int i = 0; i < instances.Num(); i++ ) {
		idFxInstance *inst = instances[i];
		if ( inst == NULL ) {
			continue;
		}
		AdvanceInstance( inst, time );
		if ( inst->finished && inst->parms.autoFree && instances[i] == inst ) {
			instances[i] = NULL;
			FreeInstance( inst );
		}
	}
}

/*
====================
idEffectSystemLocal::GetShake
====================
*/
float idEffectSystemLocal::GetShake( const idVec3 &viewOrigin, int time ) const {
	float total = 0.0f;
	for ( int i = 0; i < instances.Num(); i++ ) {
		const idFxInstance *inst = instances[i];
		if ( inst == NULL ) {
			continue;
		}
		for ( int k = 0; k < inst->segs.Num(); k++ ) {
			const fxSegment_t *seg = inst->parms.effect->segments[k];
			const fxSegmentState_t &s = inst->segs[k];
			if ( seg->type != FXSEG_SHAKE || time < s.shakeStart || time >= s.shakeEnd ) {
				continue;
			}
			const float timeFade = 1.0f - (float)( time - s.shakeStart ) / Max( 1, s.shakeEnd - s.shakeStart );
			total += seg->scale * timeFade * DistanceAttenuation( seg, inst->parms.origin, viewOrigin );
		}
	}
	return total;
}

/*
====================
idEffectSystemLocal::GetDoubleVision
====================
*/
float idEffectSystemLocal::GetDoubleVision( const idVec3 &viewOrigin, int time ) const {
	float total = 0.0f;
	for ( int i = 0; i < instances.Num(); i++ ) {
		const idFxInstance *inst = instances[i];
		if ( inst == NULL ) {
			continue;
		}
		for ( int k = 0; k < inst->segs.Num(); k++ ) {
			const fxSegment_t *seg = inst->parms.effect->segments[k];
			const fxSegmentState_t &s = inst->segs[k];
			if ( seg->type != FXSEG_DOUBLEVISION || time < s.shakeStart || time >= s.shakeEnd ) {
				continue;
			}
			total = Max( total, seg->scale * DistanceAttenuation( seg, inst->parms.origin, viewOrigin ) );
		}
	}
	return total;
}

/*
===============================================================================

	Console commands and init

===============================================================================
*/

/*
====================
FX_TestParse_f

	Parses every effect and reports how many failed, to check the parser against a game's files.
====================
*/
static void FX_TestParse_f( const idCmdArgs &args ) {
	const int num = declManager->GetNumDecls( DECL_Q4_EFFECT );
	int failed = 0, segments = 0;
	for ( int i = 0; i < num; i++ ) {
		const idDeclEffect *decl = static_cast<const idDeclEffect *>( declManager->DeclByIndex( DECL_Q4_EFFECT, i, true ) );
		if ( decl == NULL || decl->IsImplicit() || decl->GetState() == DS_DEFAULTED ) {
			failed++;
			common->Printf( "fx_testParse: '%s' failed\n", decl ? decl->GetName() : "?" );
			continue;
		}
		segments += decl->segments.Num();
	}
	common->Printf( "fx_testParse: %d effects, %d segments, %d failed\n", num, segments, failed );
}

/*
====================
FX_Print_f
====================
*/
static void FX_Print_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: fx_print <effect>\n" );
		return;
	}
	const idDeclEffect *decl = effectSystemLocal.FindEffect( args.Argv( 1 ) );
	if ( decl == NULL ) {
		common->Printf( "effect '%s' not found\n", args.Argv( 1 ) );
		return;
	}
	decl->Print();
}

/*
====================
FX_Play_f

	Plays an effect in front of the last rendered view, for checking effects in a running game.
====================
*/
static void FX_Play_f( const idCmdArgs &args ) {
	if ( args.Argc() < 2 ) {
		common->Printf( "usage: fx_play <effect> [distance]\n" );
		return;
	}
	const idDeclEffect *decl = effectSystemLocal.FindEffect( args.Argv( 1 ) );
	if ( decl == NULL || tr.primaryWorld == NULL ) {
		common->Printf( "effect '%s' not found or no world\n", args.Argv( 1 ) );
		return;
	}
	const float dist = ( args.Argc() > 2 ) ? atof( args.Argv( 2 ) ) : 64.0f;
	fxPlayParms_t p;
	memset( &p, 0, sizeof( p ) );
	p.effect = decl;
	p.renderWorld = tr.primaryWorld;
	p.soundWorld = soundSystem->GetPlayingSoundWorld();
	p.origin = tr.primaryRenderView.vieworg + tr.primaryRenderView.viewaxis[0] * dist;
	p.axis = tr.primaryRenderView.viewaxis;
	p.endOrigin = p.origin + p.axis[0] * 256.0f;
	p.hasEndOrigin = true;
	p.gravity.Set( 0.0f, 0.0f, -1066.0f );
	for ( int i = 0; i < 4; i++ ) {
		p.shaderParms[i] = 1.0f;
	}
	p.attenuation = 1.0f;
	p.autoFree = true;
	effectSystemLocal.Play( p, tr.primaryRenderView.time );
}

/*
====================
FX_Init
====================
*/
void FX_Init( void ) {
	if ( !Com_IsQuake4() ) {
		return;
	}
	effectSystem = &effectSystemLocal;
	Com_RegisterEngineExtension( FX_SYSTEM_EXTENSION, FX_SYSTEM_VERSION, effectSystem );
	cmdSystem->AddCommand( "fx_testParse", FX_TestParse_f, CMD_FL_SYSTEM, "parses every Quake 4 effect and reports failures" );
	cmdSystem->AddCommand( "fx_print", FX_Print_f, CMD_FL_SYSTEM, "prints a Quake 4 effect", idCmdSystem::ArgCompletion_Decl<DECL_Q4_EFFECT> );
	cmdSystem->AddCommand( "fx_play", FX_Play_f, CMD_FL_SYSTEM | CMD_FL_CHEAT, "plays a Quake 4 effect in front of the view", idCmdSystem::ArgCompletion_Decl<DECL_Q4_EFFECT> );
}

/*
====================
FX_Shutdown
====================
*/
void FX_Shutdown( void ) {
	if ( effectSystem == NULL ) {
		return;
	}
	effectSystemLocal.Purge();
	cmdSystem->RemoveCommand( "fx_testParse" );
	cmdSystem->RemoveCommand( "fx_print" );
	cmdSystem->RemoveCommand( "fx_play" );
	effectSystem = NULL;
}

