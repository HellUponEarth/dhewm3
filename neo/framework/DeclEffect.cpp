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

// Code Modification - Quake 4 Effects: parser for the .fx effect format (see DeclEffect.h). The
// grammar was mapped from the shipped effect files: an effect holds named segments, a segment holds
// timing keys and one particle block, and a particle block holds start / motion / end parameter
// blocks whose values are picked from domains (point, line, box, sphere, cylinder, spiral).
// Unknown keys are skipped with a warning so a mod's additions never stop an effect from loading.

#include "sys/platform.h"
#include "idlib/Lexer.h"
#include "framework/Common.h"
#include "framework/FileSystem.h"
#include "framework/DeclTable.h"
#include "renderer/Material.h"
#include "sound/sound.h"

#include "framework/DeclEffect.h"

static const char *fxParmNames[FXPARM_COUNT] = {
	"position", "velocity", "acceleration", "friction", "size", "tint",
	"fade", "rotate", "angle", "offset", "length"
};

/*
================
FX_ReadNumber

Reads one number; the lexer returns a leading minus sign as punctuation.
================
*/
static bool FX_ReadNumber( idLexer &src, float &value ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	bool negative = false;
	if ( token == "-" ) {
		negative = true;
		if ( !src.ReadToken( &token ) ) {
			return false;
		}
	}
	if ( token.type != TT_NUMBER ) {
		src.UnreadToken( &token );
		return false;
	}
	value = negative ? -token.GetFloatValue() : token.GetFloatValue();
	return true;
}

/*
================
FX_PeekIsNumber
================
*/
static bool FX_PeekIsNumber( idLexer &src ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	bool result = ( token.type == TT_NUMBER || token == "-" );
	src.UnreadToken( &token );
	return result;
}

/*
================
FX_ReadNumberList

Reads "a, b, c" (commas optional) and returns how many numbers were read.
================
*/
static int FX_ReadNumberList( idLexer &src, float *values, int maxValues ) {
	int count = 0;
	idToken token;
	while ( FX_PeekIsNumber( src ) ) {
		float v;
		if ( !FX_ReadNumber( src, v ) ) {
			break;
		}
		if ( count < maxValues ) {
			values[count] = v;
		}
		count++;
		if ( !src.ReadToken( &token ) ) {
			break;
		}
		if ( token != "," ) {
			src.UnreadToken( &token );
			break;
		}
	}
	return count < maxValues ? count : maxValues;
}

/*
================
FX_ReadRange

Timing keys hold "min,max"; a single value means min == max.
================
*/
static void FX_ReadRange( idLexer &src, float range[2] ) {
	float v[2] = { 0.0f, 0.0f };
	int n = FX_ReadNumberList( src, v, 2 );
	range[0] = v[0];
	range[1] = ( n > 1 ) ? v[1] : v[0];
}

/*
================
FX_SkipUnknown

Skips an unknown key and its value: a braced block or the rest of the line.
================
*/
static void FX_SkipUnknown( idLexer &src, const idToken &key, const char *declName, const char *where ) {
	common->DPrintf( "effect '%s': unknown key '%s' in %s\n", declName, key.c_str(), where );
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return;
	}
	if ( token == "{" ) {
		src.UnreadToken( &token );
		src.SkipBracedSection( true );
		return;
	}
	if ( token.linesCrossed > 0 ) {
		src.UnreadToken( &token );
		return;
	}
	src.SkipRestOfLine();
}

/*
================
idDeclEffect::idDeclEffect
================
*/
idDeclEffect::idDeclEffect() {
	size = 0.0f;
	hasLoopingParts = false;
}

/*
================
idDeclEffect::~idDeclEffect
================
*/
idDeclEffect::~idDeclEffect() {
	FreeData();
}

/*
================
idDeclEffect::Size
================
*/
size_t idDeclEffect::Size( void ) const {
	return sizeof( idDeclEffect ) + segments.Num() * sizeof( fxSegment_t );
}

/*
================
idDeclEffect::DefaultDefinition
================
*/
const char *idDeclEffect::DefaultDefinition( void ) const {
	return "{\n\tsize 0\n}";
}

/*
================
idDeclEffect::FreeData
================
*/
void idDeclEffect::FreeData( void ) {
	segments.DeleteContents( true );
	size = 0.0f;
	hasLoopingParts = false;
}

/*
================
idDeclEffect::FindSegment
================
*/
int idDeclEffect::FindSegment( const char *segName ) const {
	for ( int i = 0; i < segments.Num(); i++ ) {
		if ( segments[i]->name.Icmp( segName ) == 0 ) {
			return i;
		}
	}
	return -1;
}

/*
================
idDeclEffect::InitParticle
================
*/
void idDeclEffect::InitParticle( fxParticle_t *part, fxParticleType_t type ) {
	part->type = type;
	part->flags = 0;
	part->duration[0] = part->duration[1] = 1.0f;
	part->gravity[0] = part->gravity[1] = 0.0f;
	part->material = NULL;
	part->entityDef.Clear();
	part->model.Clear();
	part->trailType = FXTRAIL_NONE;
	part->trailName.Clear();
	part->trailTime[0] = part->trailTime[1] = 0.0f;
	part->trailCount[0] = part->trailCount[1] = 0.0f;
	part->trailMaterial = NULL;
	part->tiling = 0.0f;
	part->fork = 0;
	part->jitterRate = 0.0f;
	part->jitterSize.Zero();
	part->jitterTable = NULL;
	part->impactBounce = 0.0f;
	part->impactRemove = 0;
	part->impactEffect.Clear();
	part->timeoutEffect.Clear();
	for ( int i = 0; i < FXPARM_COUNT; i++ ) {
		memset( &part->parms[i].start, 0, sizeof( fxDomain_t ) );
		memset( &part->parms[i].end, 0, sizeof( fxDomain_t ) );
		part->parms[i].envelope.table = NULL;
		part->parms[i].envelope.count.Set( 1.0f, 1.0f, 1.0f );
		part->parms[i].envelope.offset.Zero();
		part->parms[i].envelope.rate = 0.0f;
	}
}

/*
================
idDeclEffect::InitSegment
================
*/
void idDeclEffect::InitSegment( fxSegment_t *seg, fxSegmentType_t type ) {
	seg->type = type;
	seg->name.Clear();
	seg->flags = 0;
	seg->start[0] = seg->start[1] = 0.0f;
	seg->duration[0] = seg->duration[1] = -1.0f;	// not given
	seg->count[0] = seg->count[1] = 1.0f;
	seg->density[0] = seg->density[1] = 0.0f;
	seg->attenuation[0] = seg->attenuation[1] = 0.0f;
	seg->detail = 0.0f;
	seg->particleCap = 0;
	seg->scale = 1.0f;
	seg->soundShader = NULL;
	seg->volume[0] = seg->volume[1] = 0.0f;
	seg->freqShift[0] = seg->freqShift[1] = 1.0f;
	seg->effectName.Clear();
	seg->hasParticle = false;
	InitParticle( &seg->particle, FXPT_NONE );
}

/*
================
idDeclEffect::ParseDomain

<domain> v, v, ... [flags]
================
*/
bool idDeclEffect::ParseDomain( idLexer &src, fxDomain_t &dom ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	if ( !token.Icmp( "point" ) ) {
		dom.type = FXDOMAIN_POINT;
	} else if ( !token.Icmp( "line" ) ) {
		dom.type = FXDOMAIN_LINE;
	} else if ( !token.Icmp( "box" ) ) {
		dom.type = FXDOMAIN_BOX;
	} else if ( !token.Icmp( "sphere" ) ) {
		dom.type = FXDOMAIN_SPHERE;
	} else if ( !token.Icmp( "cylinder" ) ) {
		dom.type = FXDOMAIN_CYLINDER;
	} else if ( !token.Icmp( "spiral" ) ) {
		dom.type = FXDOMAIN_SPIRAL;
	} else {
		src.Warning( "effect '%s': unknown domain '%s'", GetName(), token.c_str() );
		src.UnreadToken( &token );
		src.SkipBracedSection( false );
		dom.type = FXDOMAIN_NONE;
		return true;	// SkipBracedSection consumed the closing brace
	}
	dom.flags = 0;
	dom.numValues = FX_ReadNumberList( src, dom.values, 7 );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "relative" ) ) {
			dom.flags |= FXDF_RELATIVE;
		} else if ( !token.Icmp( "surface" ) ) {
			dom.flags |= FXDF_SURFACE;
		} else if ( !token.Icmp( "useEndOrigin" ) ) {
			dom.flags |= FXDF_USEENDORIGIN;
		} else if ( !token.Icmp( "linearSpacing" ) ) {
			dom.flags |= FXDF_LINEARSPACING;
		} else if ( !token.Icmp( "cone" ) ) {
			dom.flags |= FXDF_CONE;
		} else if ( !token.Icmp( "attenuate" ) ) {
			dom.flags |= FXDF_ATTENUATE;
		} else {
			common->DPrintf( "effect '%s': unknown domain flag '%s'\n", GetName(), token.c_str() );
		}
	}
	return false;
}

/*
================
idDeclEffect::ParseEnvelope

envelope <table> [count c,c,c] [offset o,o,o] [rate r]
================
*/
bool idDeclEffect::ParseEnvelope( idLexer &src, fxEnvelope_t &env ) {
	idToken token;
	if ( !src.ReadToken( &token ) ) {
		return false;
	}
	env.table = static_cast<const idDeclTable *>( declManager->FindType( DECL_TABLE, token, false ) );
	if ( env.table == NULL ) {
		common->DPrintf( "effect '%s': unknown envelope table '%s'\n", GetName(), token.c_str() );
	}

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		float v[3];
		if ( !token.Icmp( "count" ) ) {
			int n = FX_ReadNumberList( src, v, 3 );
			for ( int i = 0; i < 3; i++ ) {
				env.count[i] = ( n > 0 ) ? v[Min( i, n - 1 )] : 1.0f;
			}
		} else if ( !token.Icmp( "offset" ) ) {
			int n = FX_ReadNumberList( src, v, 3 );
			for ( int i = 0; i < 3; i++ ) {
				env.offset[i] = ( n > 0 ) ? v[Min( i, n - 1 )] : 0.0f;
			}
		} else if ( !token.Icmp( "rate" ) ) {
			int n = FX_ReadNumberList( src, v, 3 );
			env.rate = ( n > 0 ) ? v[0] : 0.0f;
		} else {
			common->DPrintf( "effect '%s': unknown envelope key '%s'\n", GetName(), token.c_str() );
		}
	}
	return false;
}

/*
================
idDeclEffect::ParseParmBlock

which: 0 = start, 1 = motion, 2 = end
================
*/
bool idDeclEffect::ParseParmBlock( idLexer &src, fxParticle_t *part, int which ) {
	idToken token;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		int parm;
		for ( parm = 0; parm < FXPARM_COUNT; parm++ ) {
			if ( !token.Icmp( fxParmNames[parm] ) ) {
				break;
			}
		}
		if ( parm == FXPARM_COUNT ) {
			FX_SkipUnknown( src, token, GetName(), "parameter block" );
			continue;
		}
		if ( !src.ExpectTokenString( "{" ) ) {
			return false;
		}
		fxParm_t &p = part->parms[parm];
		if ( which == 1 ) {
			idToken key;
			if ( !src.ReadToken( &key ) ) {
				return false;
			}
			if ( key == "}" ) {
				continue;
			}
			if ( key.Icmp( "envelope" ) ) {
				src.Warning( "effect '%s': expected envelope, found '%s'", GetName(), key.c_str() );
				src.SkipBracedSection( false );
				continue;
			}
			if ( !ParseEnvelope( src, p.envelope ) ) {
				return false;
			}
		} else {
			if ( !ParseDomain( src, which == 0 ? p.start : p.end ) ) {
				return false;
			}
		}
	}
	return false;
}

/*
================
idDeclEffect::ParseParticle
================
*/
bool idDeclEffect::ParseParticle( idLexer &src, fxParticle_t *part ) {
	idToken token;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}
		if ( !token.Icmp( "duration" ) ) {
			FX_ReadRange( src, part->duration );
		} else if ( !token.Icmp( "material" ) ) {
			src.ReadToken( &token );
			part->material = declManager->FindMaterial( token );
		} else if ( !token.Icmp( "blend" ) ) {
			src.ReadToken( &token );
			if ( !token.Icmp( "add" ) ) {
				part->flags |= FXPF_ADDITIVE;
			}
		} else if ( !token.Icmp( "persist" ) ) {
			part->flags |= FXPF_PERSIST;
		} else if ( !token.Icmp( "gravity" ) ) {
			FX_ReadRange( src, part->gravity );
		} else if ( !token.Icmp( "generatedNormal" ) ) {
			part->flags |= FXPF_GENERATEDNORMAL;
		} else if ( !token.Icmp( "generatedOriginNormal" ) ) {
			part->flags |= FXPF_GENERATEDORIGINNORMAL;
		} else if ( !token.Icmp( "flipNormal" ) ) {
			part->flags |= FXPF_FLIPNORMAL;
		} else if ( !token.Icmp( "generatedLine" ) ) {
			part->flags |= FXPF_GENERATEDLINE;
		} else if ( !token.Icmp( "shadows" ) ) {
			part->flags |= FXPF_SHADOWS;
		} else if ( !token.Icmp( "specular" ) ) {
			part->flags |= FXPF_SPECULAR;
		} else if ( !token.Icmp( "entityDef" ) ) {
			src.ReadToken( &token );
			part->entityDef = token;
		} else if ( !token.Icmp( "model" ) ) {
			src.ReadToken( &token );
			part->model = token;
		} else if ( !token.Icmp( "trailType" ) ) {
			src.ReadToken( &token );
			if ( !token.Icmp( "burn" ) ) {
				part->trailType = FXTRAIL_BURN;
			} else if ( !token.Icmp( "motion" ) ) {
				part->trailType = FXTRAIL_MOTION;
			} else {
				part->trailType = FXTRAIL_EFFECT;
				part->trailName = token;
			}
		} else if ( !token.Icmp( "trailTime" ) ) {
			FX_ReadRange( src, part->trailTime );
		} else if ( !token.Icmp( "trailCount" ) ) {
			FX_ReadRange( src, part->trailCount );
		} else if ( !token.Icmp( "trailMaterial" ) ) {
			src.ReadToken( &token );
			part->trailMaterial = declManager->FindMaterial( token );
		} else if ( !token.Icmp( "tiling" ) ) {
			FX_ReadNumber( src, part->tiling );
		} else if ( !token.Icmp( "fork" ) ) {
			float v = 0.0f;
			FX_ReadNumber( src, v );
			part->fork = idMath::Ftoi( v );
		} else if ( !token.Icmp( "jitterRate" ) ) {
			FX_ReadNumber( src, part->jitterRate );
		} else if ( !token.Icmp( "jitterSize" ) ) {
			float v[3] = { 0.0f, 0.0f, 0.0f };
			int n = FX_ReadNumberList( src, v, 3 );
			for ( int i = 0; i < 3; i++ ) {
				part->jitterSize[i] = ( n > 0 ) ? v[Min( i, n - 1 )] : 0.0f;
			}
		} else if ( !token.Icmp( "jitterTable" ) ) {
			src.ReadToken( &token );
			part->jitterTable = static_cast<const idDeclTable *>( declManager->FindType( DECL_TABLE, token, false ) );
		} else if ( !token.Icmp( "impact" ) || !token.Icmp( "timeout" ) ) {
			const bool impact = ( token.Icmp( "impact" ) == 0 );
			if ( !src.ExpectTokenString( "{" ) ) {
				return false;
			}
			while ( src.ReadToken( &token ) && token != "}" ) {
				if ( !token.Icmp( "effect" ) ) {
					src.ReadToken( &token );
					( impact ? part->impactEffect : part->timeoutEffect ) = token;
				} else if ( !token.Icmp( "bounce" ) ) {
					FX_ReadNumber( src, part->impactBounce );
				} else if ( !token.Icmp( "remove" ) ) {
					float v = 0.0f;
					FX_ReadNumber( src, v );
					part->impactRemove = idMath::Ftoi( v );
				} else {
					FX_SkipUnknown( src, token, GetName(), impact ? "impact" : "timeout" );
				}
			}
		} else if ( !token.Icmp( "start" ) ) {
			if ( !ParseParmBlock( src, part, 0 ) ) {
				return false;
			}
		} else if ( !token.Icmp( "motion" ) ) {
			if ( !ParseParmBlock( src, part, 1 ) ) {
				return false;
			}
		} else if ( !token.Icmp( "end" ) ) {
			if ( !ParseParmBlock( src, part, 2 ) ) {
				return false;
			}
		} else {
			FX_SkipUnknown( src, token, GetName(), "particle" );
		}
	}
	return false;
}

/*
================
idDeclEffect::ParseSegment
================
*/
bool idDeclEffect::ParseSegment( idLexer &src, fxSegment_t *seg ) {
	idToken token;
	if ( !src.ExpectTokenString( "{" ) ) {
		return false;
	}
	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			return true;
		}

		// particle block
		fxParticleType_t ptype = FXPT_NONE;
		if ( !token.Icmp( "sprite" ) ) {
			ptype = FXPT_SPRITE;
		} else if ( !token.Icmp( "line" ) ) {
			ptype = FXPT_LINE;
		} else if ( !token.Icmp( "oriented" ) ) {
			ptype = FXPT_ORIENTED;
		} else if ( !token.Icmp( "electricity" ) ) {
			ptype = FXPT_ELECTRICITY;
		} else if ( !token.Icmp( "debris" ) ) {
			ptype = FXPT_DEBRIS;
		} else if ( !token.Icmp( "model" ) ) {
			ptype = FXPT_MODEL;
		} else if ( !token.Icmp( "linked" ) ) {
			ptype = FXPT_LINKED;
		} else if ( !token.Icmp( "decal" ) && seg->type == FXSEG_DECAL ) {
			ptype = FXPT_DECAL;
		} else if ( !token.Icmp( "light" ) && seg->type == FXSEG_LIGHT ) {
			ptype = FXPT_LIGHT;
		}
		if ( ptype != FXPT_NONE ) {
			InitParticle( &seg->particle, ptype );
			seg->hasParticle = true;
			if ( !ParseParticle( src, &seg->particle ) ) {
				return false;
			}
			continue;
		}

		if ( !token.Icmp( "start" ) ) {
			FX_ReadRange( src, seg->start );
		} else if ( !token.Icmp( "duration" ) ) {
			FX_ReadRange( src, seg->duration );
		} else if ( !token.Icmp( "count" ) ) {
			FX_ReadRange( src, seg->count );
		} else if ( !token.Icmp( "density" ) ) {
			FX_ReadRange( src, seg->density );
		} else if ( !token.Icmp( "attenuation" ) ) {
			FX_ReadRange( src, seg->attenuation );
		} else if ( !token.Icmp( "detail" ) ) {
			FX_ReadNumber( src, seg->detail );
		} else if ( !token.Icmp( "particleCap" ) ) {
			float v = 0.0f;
			FX_ReadNumber( src, v );
			seg->particleCap = idMath::Ftoi( v );
		} else if ( !token.Icmp( "scale" ) ) {
			FX_ReadNumber( src, seg->scale );
		} else if ( !token.Icmp( "locked" ) ) {
			seg->flags |= FXSF_LOCKED;
		} else if ( !token.Icmp( "constant" ) ) {
			seg->flags |= FXSF_CONSTANT;
			hasLoopingParts = true;
		} else if ( !token.Icmp( "attenuateEmitter" ) ) {
			seg->flags |= FXSF_ATTENUATEEMITTER;
		} else if ( !token.Icmp( "inverseAttenuateEmitter" ) ) {
			seg->flags |= FXSF_ATTENUATEEMITTER | FXSF_INVERSEATTENUATE;
		} else if ( !token.Icmp( "soundShader" ) ) {
			src.ReadToken( &token );
			seg->soundShader = declManager->FindSound( token );
		} else if ( !token.Icmp( "volume" ) ) {
			FX_ReadRange( src, seg->volume );
		} else if ( !token.Icmp( "freqshift" ) ) {
			FX_ReadRange( src, seg->freqShift );
		} else if ( !token.Icmp( "effect" ) && seg->type == FXSEG_EFFECT ) {
			src.ReadToken( &token );
			seg->effectName = token;
		} else {
			FX_SkipUnknown( src, token, GetName(), "segment" );
		}
	}
	return false;
}

/*
================
idDeclEffect::Parse
================
*/
bool idDeclEffect::Parse( const char *text, const int textLength ) {
	idLexer src;
	idToken token;

	src.LoadMemory( text, textLength, GetFileName(), GetLineNum() );
	src.SetFlags( DECL_LEXER_FLAGS | LEXFL_ALLOWPATHNAMES );
	src.SkipUntilString( "{" );

	while ( src.ReadToken( &token ) ) {
		if ( token == "}" ) {
			break;
		}
		if ( !token.Icmp( "size" ) ) {
			FX_ReadNumber( src, size );
			continue;
		}

		fxSegmentType_t type;
		if ( !token.Icmp( "emitter" ) ) {
			type = FXSEG_EMITTER;
		} else if ( !token.Icmp( "spawner" ) ) {
			type = FXSEG_SPAWNER;
		} else if ( !token.Icmp( "trail" ) ) {
			type = FXSEG_TRAIL;
		} else if ( !token.Icmp( "sound" ) ) {
			type = FXSEG_SOUND;
		} else if ( !token.Icmp( "light" ) ) {
			type = FXSEG_LIGHT;
		} else if ( !token.Icmp( "decal" ) ) {
			type = FXSEG_DECAL;
		} else if ( !token.Icmp( "shake" ) ) {
			type = FXSEG_SHAKE;
		} else if ( !token.Icmp( "delay" ) ) {
			type = FXSEG_DELAY;
		} else if ( !token.Icmp( "doubleVision" ) ) {
			type = FXSEG_DOUBLEVISION;
		} else if ( !token.Icmp( "effect" ) ) {
			type = FXSEG_EFFECT;
		} else {
			FX_SkipUnknown( src, token, GetName(), "effect" );
			continue;
		}

		fxSegment_t *seg = new fxSegment_t;
		InitSegment( seg, type );

		// optional quoted name
		if ( !src.ReadToken( &token ) ) {
			delete seg;
			break;
		}
		if ( token != "{" ) {
			seg->name = token;
		} else {
			src.UnreadToken( &token );
		}
		segments.Append( seg );

		if ( !ParseSegment( src, seg ) ) {
			src.Warning( "effect '%s': bad segment '%s'", GetName(), seg->name.c_str() );
			MakeDefault();
			return false;
		}
	}

	if ( src.HadError() ) {
		src.Warning( "effect '%s' had a parse error", GetName() );
		return false;
	}
	return true;
}

/*
================
idDeclEffect::Print
================
*/
void idDeclEffect::Print( void ) const {
	static const char *segNames[] = { "emitter", "spawner", "trail", "sound", "light", "decal", "shake", "delay", "doubleVision", "effect" };
	common->Printf( "effect %s: size %.1f, %d segments%s\n", GetName(), size, segments.Num(), hasLoopingParts ? ", looping" : "" );
	for ( int i = 0; i < segments.Num(); i++ ) {
		const fxSegment_t *seg = segments[i];
		common->Printf( "  %-12s \"%s\" start %.2f-%.2f duration %.2f-%.2f count %.1f-%.1f%s%s\n",
			segNames[seg->type], seg->name.c_str(), seg->start[0], seg->start[1], seg->duration[0], seg->duration[1],
			seg->count[0], seg->count[1], ( seg->flags & FXSF_LOCKED ) ? " locked" : "", ( seg->flags & FXSF_CONSTANT ) ? " constant" : "" );
		if ( seg->hasParticle ) {
			common->Printf( "    particle type %d material %s life %.2f-%.2f\n", seg->particle.type,
				seg->particle.material ? seg->particle.material->GetName() : "-", seg->particle.duration[0], seg->particle.duration[1] );
		}
	}
}

/*
================
DeclEffect_Register
================
*/
void DeclEffect_Register( idDeclManager *manager ) {
	manager->RegisterDeclType( "effect", DECL_Q4_EFFECT, idDeclAllocator<idDeclEffect> );

	// Quake 4 keeps its effects in a tree (effects/weapons/blaster/...), but a decl folder only
	// lists its own files, so every directory that holds .fx files is registered on its own.
	idStrList dirs;
	idFileList *files = fileSystem->ListFilesTree( "effects", ".fx", true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		idStr dir = files->GetFile( i );
		dir.StripFilename();
		if ( dir.Length() && dirs.FindIndex( dir ) < 0 ) {
			dirs.Append( dir );
		}
	}
	fileSystem->FreeFileList( files );
	if ( dirs.FindIndex( "effects" ) < 0 ) {
		dirs.Insert( "effects" );
	}
	for ( int i = 0; i < dirs.Num(); i++ ) {
		manager->RegisterDeclFolder( dirs[i], ".fx", DECL_Q4_EFFECT );
	}
}

// End of Code Modification - Quake 4 Effects
