/*
===========================================================================

Dhewm3Enhanced - Quake 4 effect declarations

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

// Code Modification - Quake 4 Effects: clean-room declaration of the .fx effect format used by
// Quake 4 (effects/*.fx, decl keyword "effect"). It was written from the effect files themselves
// and the observed behaviour in game, not from any Raven or reverse engineered source, so the
// engine stays shareable under the GPL. The runtime that plays these decls is renderer/EffectSystem.cpp.

#ifndef __DECLEFFECT_H__
#define __DECLEFFECT_H__

#include "idlib/math/Vector.h"
#include "framework/DeclManager.h"

class idMaterial;
class idSoundShader;
class idDeclTable;

// Doom 3 stops at DECL_MAPDEF (14); slots 15-19 and 24-27 are reserved for Quake 4, 20-23 for Prey.
// A constant instead of an enum entry keeps DeclManager.h free of per-game edits.
const declType_t DECL_Q4_EFFECT = static_cast<declType_t>( 15 );

// how a start or end value is picked
typedef enum {
	FXDOMAIN_NONE,
	FXDOMAIN_POINT,			// fixed value
	FXDOMAIN_LINE,			// random point on the line between two values
	FXDOMAIN_BOX,			// each component random between min and max
	FXDOMAIN_SPHERE,		// inside (or on, with "surface") the ellipsoid between min and max
	FXDOMAIN_CYLINDER,		// inside (or on) the cylinder along x between min and max
	FXDOMAIN_SPIRAL			// cylinder whose angle follows x, the 7th value is the spiral pitch
} fxDomainType_t;

// flags written after the values of a domain
enum {
	FXDF_RELATIVE			= BIT( 0 ),	// end value is added to the start value
	FXDF_SURFACE			= BIT( 1 ),	// sphere/cylinder: on the surface only
	FXDF_USEENDORIGIN		= BIT( 2 ),	// value is measured towards the effect's end origin (beams)
	FXDF_LINEARSPACING		= BIT( 3 ),	// spread evenly by spawn index instead of randomly
	FXDF_CONE				= BIT( 4 ),	// velocity: direction spread inside a cone
	FXDF_ATTENUATE			= BIT( 5 )	// scaled by the effect's distance attenuation
};

typedef struct fxDomain_s {
	fxDomainType_t			type;
	int						flags;
	int						numValues;
	float					values[7];
} fxDomain_t;

typedef enum {
	FXPARM_POSITION,
	FXPARM_VELOCITY,
	FXPARM_ACCELERATION,
	FXPARM_FRICTION,
	FXPARM_SIZE,
	FXPARM_TINT,
	FXPARM_FADE,
	FXPARM_ROTATE,
	FXPARM_ANGLE,
	FXPARM_OFFSET,
	FXPARM_LENGTH,
	FXPARM_COUNT
} fxParmId_t;

// motion envelope: value = start + ( end - start ) * table( fraction * count + offset )
typedef struct fxEnvelope_s {
	const idDeclTable *		table;			// NULL = no envelope, the value stays at its start value
	idVec3					count;
	idVec3					offset;
	float					rate;			// non-zero: cycles per second instead of per particle life
} fxEnvelope_t;

typedef struct fxParm_s {
	fxDomain_t				start;
	fxDomain_t				end;
	fxEnvelope_t			envelope;
} fxParm_t;

typedef enum {
	FXPT_NONE,
	FXPT_SPRITE,			// view facing quad
	FXPT_LINE,				// quad from the particle along its length, facing the view around that axis
	FXPT_ORIENTED,			// quad oriented by the particle angles
	FXPT_ELECTRICITY,		// jittered line, optionally forked
	FXPT_DEBRIS,			// entity spawned by the game
	FXPT_MODEL,				// render model per particle
	FXPT_LINKED,			// strip through the live particles of the segment
	FXPT_DECAL,				// projected onto the world once
	FXPT_LIGHT				// dynamic light
} fxParticleType_t;

typedef enum {
	FXTRAIL_NONE,
	FXTRAIL_BURN,			// copies of the particle at earlier times
	FXTRAIL_MOTION,			// quad stretched back along the path
	FXTRAIL_EFFECT			// a named effect segment follows the particle
} fxTrailType_t;

enum {
	FXPF_ADDITIVE			= BIT( 0 ),	// "blend add": fade scales the color, not alpha
	FXPF_PERSIST			= BIT( 1 ),	// stays at its end state until the effect stops
	FXPF_GENERATEDNORMAL	= BIT( 2 ),
	FXPF_GENERATEDORIGINNORMAL = BIT( 3 ),
	FXPF_FLIPNORMAL			= BIT( 4 ),
	FXPF_GENERATEDLINE		= BIT( 5 ),
	FXPF_SHADOWS			= BIT( 6 ),	// lights
	FXPF_SPECULAR			= BIT( 7 )	// lights
};

typedef struct fxParticle_s {
	fxParticleType_t		type;
	int						flags;
	float					duration[2];	// particle life in seconds
	float					gravity[2];		// multiplier of the world gravity, negative rises
	const idMaterial *		material;
	idStr					entityDef;		// debris (and other spawned entities)
	idStr					model;			// model particles
	fxTrailType_t			trailType;
	idStr					trailName;		// FXTRAIL_EFFECT: segment of the same effect
	float					trailTime[2];
	float					trailCount[2];
	const idMaterial *		trailMaterial;
	float					tiling;			// texture repeats per unit along lines, 0 = once
	int						fork;			// electricity forks
	float					jitterRate;
	idVec3					jitterSize;
	const idDeclTable *		jitterTable;
	float					impactBounce;
	int						impactRemove;	// number of impacts before the particle dies, 0 = never
	idStr					impactEffect;
	idStr					timeoutEffect;
	fxParm_t				parms[FXPARM_COUNT];
} fxParticle_t;

typedef enum {
	FXSEG_EMITTER,			// spawns "count" particles per second while active
	FXSEG_SPAWNER,			// spawns "count" particles when it starts
	FXSEG_TRAIL,			// spawns particles along the path the effect moves
	FXSEG_SOUND,
	FXSEG_LIGHT,
	FXSEG_DECAL,
	FXSEG_SHAKE,
	FXSEG_DELAY,			// only keeps the effect alive
	FXSEG_DOUBLEVISION,
	FXSEG_EFFECT			// plays another effect
} fxSegmentType_t;

enum {
	FXSF_LOCKED				= BIT( 0 ),	// particles follow the effect origin and axis
	FXSF_CONSTANT			= BIT( 1 ),	// repeats until the effect stops
	FXSF_ATTENUATEEMITTER	= BIT( 2 ),	// spawn count scaled by distance attenuation
	FXSF_INVERSEATTENUATE	= BIT( 3 )
};

typedef struct fxSegment_s {
	fxSegmentType_t			type;
	idStr					name;
	int						flags;
	float					start[2];		// delay after the effect starts, seconds
	float					duration[2];	// seconds, 0 = instant
	float					count[2];
	float					density[2];		// particles per unit travelled (trails, emitters)
	float					attenuation[2];	// near and far distance for attenuation
	float					detail;			// skipped when fx_detail is below this
	int						particleCap;	// 0 = no cap
	float					scale;			// shake / double vision strength
	const idSoundShader *	soundShader;
	float					volume[2];		// dB
	float					freqShift[2];
	idStr					effectName;		// FXSEG_EFFECT
	bool					hasParticle;
	fxParticle_t			particle;
} fxSegment_t;

class idDeclEffect : public idDecl {
public:
							idDeclEffect();
	virtual					~idDeclEffect();

	virtual size_t			Size( void ) const;
	virtual const char *	DefaultDefinition( void ) const;
	virtual bool			Parse( const char *text, const int textLength );
	virtual void			FreeData( void );
	virtual void			Print( void ) const;

	int						FindSegment( const char *name ) const;

	float					size;			// bounding radius around the origin
	bool					hasLoopingParts;// constant segments
	idList<fxSegment_t *>	segments;

private:
	bool					ParseSegment( idLexer &src, fxSegment_t *seg );
	bool					ParseParticle( idLexer &src, fxParticle_t *part );
	bool					ParseParmBlock( idLexer &src, fxParticle_t *part, int which );
	bool					ParseDomain( idLexer &src, fxDomain_t &dom );
	bool					ParseEnvelope( idLexer &src, fxEnvelope_t &env );
	void					InitSegment( fxSegment_t *seg, fxSegmentType_t type );
	void					InitParticle( fxParticle_t *part, fxParticleType_t type );
};

// registers the decl type and the effects folder; only called for the Quake 4 game profile
void DeclEffect_Register( idDeclManager *declManager );

#endif /* !__DECLEFFECT_H__ */

// End of Code Modification - Quake 4 Effects
