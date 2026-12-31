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
#include "framework/FileSystem.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"

// no measurable cost: the same shadow rays go to other points of the lamp, and a highlight takes a few more sums per light
idCVar r_vkLampShapes( "r_vkLampShapes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"lamps are tubes, panels and bulbs instead of balls: shadows soften along a tube and shiny surfaces show its shape; "
	"0 = every lamp is a ball (needs r_vkLampSizes)" );
// one more texture read per light and pixel, for the lights that have a profile
idCVar r_vkLampProfiles( "r_vkLampProfiles", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much a lamp's light follows its measured profile (more under a ceiling lamp, less behind and beside it): "
	"1 = as measured, 0 = the same in all directions", 0.0f, 1.0f );

/*
================================================================================================

	Profiles

	A profile is kept as a table of LAMP_PROFILE_WIDTH x LAMP_PROFILE_HEIGHT numbers and handed to the image manager as a
	generated image, so it survives a reload of the images like every other built-in one.

	Scale. A light of a level was tuned by eye as a point that shines the same all around, and a profile must leave a room
	as bright as it was. Two simple rules don't. With a mean of 1 over the half of all directions the lamp faces, the light
	it no longer sends into its own ceiling is lost: seven views of a test room came out 26 % darker on average. With a
	mean of 1 over all directions that light is handed out again in front, as if the fixture were a perfect mirror, and
	the views were far too bright. A real fixture passes on a part of it. LAMP_PROFILE_BACK is that part, set where the
	seven views kept their mean brightness.

================================================================================================
*/

const float LAMP_PROFILE_BACK = 0.6f;		// see above
const float LAMP_PROFILE_PEAK = 8.0f;		// the needle of a narrow spot is cut off here, 8 bits don't hold more

typedef struct lampProfile_s {
	idStr		name;
	idStr		imageName;
	idImage *	image;
	float		scale;
	float		table[LAMP_PROFILE_HEIGHT][LAMP_PROFILE_WIDTH];		// 0..scale
} lampProfile_t;

static idList<lampProfile_t *> lampProfiles;

typedef struct {
	idList<float>	vertical;		// 0 = straight down the lamp's direction, 180 = behind it
	idList<float>	horizontal;
	idList<float>	candela;		// [horizontal * vertical.Num() + vertical]
} iesFile_t;

/*
====================
IES_Number

	The numbers of a photometric file are divided by blanks, commas or line ends, whichever the maker's program liked
====================
*/
static bool IES_Number( const char *&p, float &value ) {
	while ( *p && ( *p <= ' ' || *p == ',' ) ) {
		p++;
	}
	char *end;
	value = (float)strtod( p, &end );
	if ( end == p ) {
		return false;
	}
	p = end;
	return true;
}

/*
====================
IES_Parse

	IES LM-63, the versions of 1986, 1991, 1995 and 2002: they differ in their headings, which are skipped
====================
*/
static bool IES_Parse( const char *text, iesFile_t &ies, const char *&error ) {
	const char *p = strstr( text, "TILT=" );
	if ( !p ) {
		error = "no TILT= line";
		return false;
	}
	p += 5;
	const bool tiltIncluded = !idStr::Icmpn( p, "INCLUDE", 7 );
	while ( *p && *p != '\n' ) {
		p++;
	}
	float value;
	if ( tiltIncluded ) {
		// how the lamp's output changes when the fixture is tilted: not for us
		float pairs;
		if ( !IES_Number( p, value ) || !IES_Number( p, pairs ) || pairs < 0.0f || pairs > 1024.0f ) {
			error = "bad tilt table";
			return false;
		}
		for ( int i = 0; i < 2 * (int)pairs; i++ ) {
			if ( !IES_Number( p, value ) ) {
				error = "bad tilt table";
				return false;
			}
		}
	}
	// lamps, lumens per lamp, multiplier, vertical angles, horizontal angles, type, units, width, length, height,
	// ballast factor, future use, watts
	float head[13];
	for ( int i = 0; i < 13; i++ ) {
		if ( !IES_Number( p, head[i] ) ) {
			error = "file ends in its first numbers";
			return false;
		}
	}
	const int numVertical = (int)head[3], numHorizontal = (int)head[4];
	if ( numVertical < 2 || numVertical > 1024 || numHorizontal < 1 || numHorizontal > 1024 ) {
		error = "bad number of angles";
		return false;
	}
	if ( (int)head[5] != 1 ) {
		error = "only type C photometry is read (the usual one for room lamps)";
		return false;
	}
	ies.vertical.SetNum( numVertical );
	ies.horizontal.SetNum( numHorizontal );
	ies.candela.SetNum( numVertical * numHorizontal );
	for ( int i = 0; i < numVertical; i++ ) {
		if ( !IES_Number( p, ies.vertical[i] ) || ( i > 0 && ies.vertical[i] <= ies.vertical[i - 1] ) ) {
			error = "bad vertical angles";
			return false;
		}
	}
	for ( int i = 0; i < numHorizontal; i++ ) {
		if ( !IES_Number( p, ies.horizontal[i] ) || ( i > 0 && ies.horizontal[i] <= ies.horizontal[i - 1] ) ) {
			error = "bad horizontal angles";
			return false;
		}
	}
	for ( int i = 0; i < numVertical * numHorizontal; i++ ) {
		if ( !IES_Number( p, value ) ) {
			error = "file ends in its light values";
			return false;
		}
		ies.candela[i] = Max( value, 0.0f );
	}
	return true;
}

/*
====================
IES_Bracket

	The two entries of a rising list around value, and how far value is from the first to the second
====================
*/
static void IES_Bracket( const idList<float> &angles, float value, int &low, int &high, float &frac ) {
	const int num = angles.Num();
	low = 0;
	while ( low < num - 2 && angles[low + 1] < value ) {
		low++;
	}
	high = Min( low + 1, num - 1 );
	const float span = angles[high] - angles[low];
	frac = span > 0.0f ? idMath::ClampFloat( 0.0f, 1.0f, ( value - angles[low] ) / span ) : 0.0f;
}

/*
====================
IES_Candela

	horizontal: 0..360, vertical: 0..180. A file holds as much of the circle as the lamp needs: one plane for a round lamp,
	a quarter or a half for one that is the same on both sides.
====================
*/
static float IES_Candela( const iesFile_t &ies, float horizontal, float vertical ) {
	const int numVertical = ies.vertical.Num();
	if ( vertical < ies.vertical[0] - 0.01f || vertical > ies.vertical[numVertical - 1] + 0.01f ) {
		return 0.0f;	// a lamp measured from 0 to 90 sends nothing upwards
	}
	int h0 = 0, h1 = 0;
	float hf = 0.0f;
	if ( ies.horizontal.Num() > 1 ) {
		const float first = ies.horizontal[0];
		const float span = ies.horizontal[ies.horizontal.Num() - 1] - first;
		if ( span < 90.5f ) {
			horizontal = horizontal > 180.0f ? 360.0f - horizontal : horizontal;
			horizontal = horizontal > 90.0f ? 180.0f - horizontal : horizontal;
		} else if ( span < 180.5f ) {
			horizontal = horizontal > 180.0f ? 360.0f - horizontal : horizontal;
		}
		IES_Bracket( ies.horizontal, first + horizontal, h0, h1, hf );
	}
	int v0, v1;
	float vf;
	IES_Bracket( ies.vertical, vertical, v0, v1, vf );
	const float *c0 = &ies.candela[h0 * numVertical], *c1 = &ies.candela[h1 * numVertical];
	const float a = c0[v0] + ( c0[v1] - c0[v0] ) * vf;
	const float b = c1[v0] + ( c1[v1] - c1[v0] ) * vf;
	return a + ( b - a ) * hf;
}

/*
====================
Smooth

	1 below from, 0 above to
====================
*/
static float Smooth( float from, float to, float x ) {
	const float t = idMath::ClampFloat( 0.0f, 1.0f, ( x - from ) / ( to - from ) );
	return 1.0f - t * t * ( 3.0f - 2.0f * t );
}

// The built-in profiles are shapes of common lamps written down as formulas, for lights that name no file. They are not
// measurements of a product. horizontal 0 runs along the lamp's length.
//
// Three of them are given to lamps nobody chose a profile for, so they are careful ones: no direction on the room's
// side of the lamp gets less light than the point it replaces gave it. A real lamp is weaker to its sides, and in a real
// room the walls throw that light back and forth; here the lamps of a small room (a lift, a closet) light its walls and
// doors from the side, the bounce light is turned far down, and the doors went dark. So such a profile only takes light
// from the wall or ceiling the lamp hangs on and adds a little straight out of the lamp. Their numbers are the light
// itself (1 = what the point gave) and are not scaled. The little they add is what kept seven views of the test room
// at their mean brightness: three times as much made them 4 % brighter, ten times as much 18 %.

/*
====================
Profile_Mounted

	1 to the sides, 1 + gain straight out, and behind the lamp down to floor between the angles from and to
====================
*/
static float Profile_Mounted( float vertical, float gain, float power, float floor, float from, float to ) {
	if ( vertical > 90.0f ) {
		return floor + ( 1.0f - floor ) * Smooth( from, to, vertical );
	}
	return 1.0f + gain * idMath::Pow( idMath::Cos( DEG2RAD( vertical ) ), power );
}

/*
====================
Profile_Bulkhead

	A bulb under a glass dome, on a wall or ceiling. The dome stands out from its wall and lights it around the lamp,
	weaker the flatter the light falls.
====================
*/
static float Profile_Bulkhead( float horizontal, float vertical ) {
	return Profile_Mounted( vertical, 0.08f, 2.0f, 0.25f, 90.0f, 150.0f );
}

/*
====================
Profile_Tube

	A bare tube on a batten: evenly around the tube, and the batten shades what is right behind it
====================
*/
static float Profile_Tube( float horizontal, float vertical ) {
	return Profile_Mounted( vertical, 0.03f, 1.0f, 0.15f, 120.0f, 165.0f );
}

/*
====================
Profile_Panel

	A flat glowing panel set into a ceiling: nothing gets behind it
====================
*/
static float Profile_Panel( float horizontal, float vertical ) {
	return Profile_Mounted( vertical, 0.09f, 1.0f, 0.1f, 90.0f, 120.0f );
}

/*
====================
Profile_Downlight

	A bulb deep in a can: a cone
====================
*/
static float Profile_Downlight( float horizontal, float vertical ) {
	const float c = Max( idMath::Cos( DEG2RAD( vertical ) ), 0.0f );
	return c * c * c * c * c * c;
}

static const struct {
	const char *	name;
	float			( *candela )( float horizontal, float vertical );
	bool			asWritten;		// its numbers are the light itself: 1 = what the point gave. Not scaled.
} builtinProfiles[] = {
	{ "bulkhead", Profile_Bulkhead, true },
	{ "tube", Profile_Tube, true },
	{ "panel", Profile_Panel, true },
	{ "downlight", Profile_Downlight, false }
};

/*
====================
Profile_Normalize

	false: the lamp is dark
====================
*/
static bool Profile_Normalize( lampProfile_t &profile, bool asWritten ) {
	float front = 0.0f, frontWeight = 0.0f, all = 0.0f, allWeight = 0.0f;
	for ( int y = 0; y < LAMP_PROFILE_HEIGHT; y++ ) {
		float row = 0.0f;
		for ( int x = 0; x < LAMP_PROFILE_WIDTH; x++ ) {
			row += profile.table[y][x];
		}
		// a ring of directions is as large as the sine of its angle
		const float vertical = y * 180.0f / ( LAMP_PROFILE_HEIGHT - 1 );
		const float weight = idMath::Sin( DEG2RAD( vertical ) );
		row *= weight / LAMP_PROFILE_WIDTH;
		all += row;
		allWeight += weight;
		if ( vertical <= 90.0f ) {
			front += row;
			frontWeight += weight;
		}
	}
	const float faced = Max( front / frontWeight, all / allWeight );
	const float mean = asWritten ? 1.0f : faced + ( all / allWeight - faced ) * LAMP_PROFILE_BACK;
	if ( !( mean > 0.0f ) ) {
		return false;
	}
	profile.scale = 0.0f;
	for ( int y = 0; y < LAMP_PROFILE_HEIGHT; y++ ) {
		for ( int x = 0; x < LAMP_PROFILE_WIDTH; x++ ) {
			profile.table[y][x] = Min( profile.table[y][x] / mean, LAMP_PROFILE_PEAK );
			profile.scale = Max( profile.scale, profile.table[y][x] );
		}
	}
	return true;
}

/*
====================
R_LampProfileImage

	Red: the root of the value, as the dim directions of a lamp need the finer steps. Squared again in LampProfile().
====================
*/
static void R_LampProfileImage( idImage *image ) {
	static byte data[LAMP_PROFILE_HEIGHT][LAMP_PROFILE_WIDTH][4];
	memset( data, 255, sizeof( data ) );
	for ( int i = 0; i < lampProfiles.Num(); i++ ) {
		const lampProfile_t &profile = *lampProfiles[i];
		if ( profile.imageName.Icmp( image->imgName ) ) {
			continue;
		}
		for ( int y = 0; y < LAMP_PROFILE_HEIGHT; y++ ) {
			for ( int x = 0; x < LAMP_PROFILE_WIDTH; x++ ) {
				const byte b = (byte)idMath::FtoiFast( idMath::Sqrt( profile.table[y][x] / profile.scale ) * 255.0f );
				data[y][x][0] = data[y][x][1] = data[y][x][2] = b;
			}
		}
		break;
	}
	image->GenerateImage( (byte *)data, LAMP_PROFILE_WIDTH, LAMP_PROFILE_HEIGHT, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

/*
====================
R_FindLampProfile

	A built-in name or a file. NULL for "none", "" and whatever can't be read, which is said once.
====================
*/
static const lampProfile_t *R_FindLampProfile( const char *name ) {
	if ( !name[0] || !idStr::Icmp( name, "none" ) ) {
		return NULL;
	}
	for ( int i = 0; i < lampProfiles.Num(); i++ ) {
		if ( !lampProfiles[i]->name.Icmp( name ) ) {
			return lampProfiles[i]->image ? lampProfiles[i] : NULL;
		}
	}
	lampProfile_t *profile = new lampProfile_t;
	profile->name = name;
	profile->imageName = va( "_lamp/%s", name );
	profile->imageName.BackSlashesToSlashes();
	profile->image = NULL;
	profile->scale = 1.0f;
	lampProfiles.Append( profile );		// a file that fails is remembered as well

	iesFile_t ies;
	float ( *candela )( float, float ) = NULL;
	bool asWritten = false;
	for ( int i = 0; i < (int)( sizeof( builtinProfiles ) / sizeof( builtinProfiles[0] ) ); i++ ) {
		if ( !idStr::Icmp( name, builtinProfiles[i].name ) ) {
			candela = builtinProfiles[i].candela;
			asWritten = builtinProfiles[i].asWritten;
		}
	}
	if ( !candela ) {
		void *buffer;
		if ( fileSystem->ReadFile( name, &buffer, NULL ) < 0 ) {
			common->Warning( "lamp profile '%s' not found", name );
			return NULL;
		}
		const char *error = "";
		const bool ok = IES_Parse( (const char *)buffer, ies, error );
		fileSystem->FreeFile( buffer );
		if ( !ok ) {
			common->Warning( "lamp profile '%s': %s", name, error );
			return NULL;
		}
	}
	for ( int y = 0; y < LAMP_PROFILE_HEIGHT; y++ ) {
		for ( int x = 0; x < LAMP_PROFILE_WIDTH; x++ ) {
			const float horizontal = x * 360.0f / ( LAMP_PROFILE_WIDTH - 1 );
			const float vertical = y * 180.0f / ( LAMP_PROFILE_HEIGHT - 1 );
			profile->table[y][x] = candela ? candela( horizontal, vertical ) : IES_Candela( ies, horizontal, vertical );
		}
	}
	if ( !Profile_Normalize( *profile, asWritten ) ) {
		common->Warning( "lamp profile '%s' has no light in it", name );
		return NULL;
	}
	profile->image = globalImages->ImageFromFunction( profile->imageName, R_LampProfileImage );
	return profile;
}

/*
================================================================================================

	Lamps named by hand (the .txt files in lamps/)

================================================================================================
*/

typedef struct {
	idStr					name;			// a model or a light material
	bool					hasShape;
	lampShape_t				shape;
	float					length, width;	// bulb: length is its diameter
	int						along, across;	// axis 0..2, -1: the longest ones
	bool					hasProfile;
	const lampProfile_t *	profile;
} lampDef_t;

static idList<lampDef_t> lampDefs;

// the glowing part of a model: its box in the model's space
typedef struct {
	const idRenderModel *	model;
	idBounds				box;
} lampGlow_t;

static idList<lampGlow_t> lampGlows;
static idHashIndex lampGlowHash;

/*
====================
ParseAxis
====================
*/
static int ParseAxis( idLexer &src ) {
	idToken token;
	if ( src.ReadToken( &token ) && token.Length() == 1 ) {
		const int axis = token[0] | 32;
		if ( axis >= 'x' && axis <= 'z' ) {
			return axis - 'x';
		}
	}
	src.Warning( "expected x, y or z" );
	return -1;
}

/*
====================
ParseLampFile
====================
*/
static void ParseLampFile( const char *fileName ) {
	idLexer src( fileName, LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS );
	idToken token;
	while ( src.IsLoaded() && src.ReadToken( &token ) ) {
		lampDef_t def;
		def.name = token;
		def.name.BackSlashesToSlashes();
		def.hasShape = def.hasProfile = false;
		def.shape = LAMP_BULB;
		def.length = def.width = 0.0f;
		def.along = def.across = -1;
		def.profile = NULL;
		if ( !src.ExpectTokenString( "{" ) ) {
			return;
		}
		while ( src.ReadToken( &token ) && token != "}" ) {
			if ( !token.Icmp( "shape" ) && src.ReadToken( &token ) ) {
				def.hasShape = true;
				if ( !token.Icmp( "tube" ) ) {
					def.shape = LAMP_TUBE;
				} else if ( !token.Icmp( "panel" ) ) {
					def.shape = LAMP_PANEL;
				} else if ( token.Icmp( "bulb" ) ) {
					src.Warning( "unknown lamp shape '%s'", token.c_str() );
					def.hasShape = false;
				}
				def.length = Max( src.ParseFloat(), 0.0f );
				if ( def.shape != LAMP_BULB ) {
					def.width = Max( src.ParseFloat(), 0.0f );
				}
			} else if ( !token.Icmp( "along" ) ) {
				def.along = ParseAxis( src );
			} else if ( !token.Icmp( "across" ) ) {
				def.across = ParseAxis( src );
			} else if ( !token.Icmp( "profile" ) && src.ReadToken( &token ) ) {
				def.hasProfile = true;
				def.profile = R_FindLampProfile( token );
			} else {
				src.Warning( "unknown lamp key '%s'", token.c_str() );
			}
		}
		lampDefs.Append( def );		// a later file wins, as with every other game file
	}
}

/*
====================
FindLampDef
====================
*/
static const lampDef_t *FindLampDef( const char *name ) {
	for ( int i = lampDefs.Num() - 1; i >= 0; i-- ) {
		if ( !lampDefs[i].name.Icmp( name ) ) {
			return &lampDefs[i];
		}
	}
	return NULL;
}

/*
====================
R_Lamps_BeginMap
====================
*/
void R_Lamps_BeginMap( void ) {
	lampDefs.Clear();
	lampGlows.Clear();
	lampGlowHash.Clear();
	idFileList *files = fileSystem->ListFiles( "lamps", ".txt", true, true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		ParseLampFile( files->GetFile( i ) );
	}
	fileSystem->FreeFileList( files );
	// while the level loads, not at the first look at a lamp
	for ( int i = 0; i < (int)( sizeof( builtinProfiles ) / sizeof( builtinProfiles[0] ) ); i++ ) {
		R_FindLampProfile( builtinProfiles[i].name );
	}
}

/*
================================================================================================

	The lamp of a light

================================================================================================
*/

const float LAMP_MOUNT_REACH	= 32.0f;	// a lamp hangs no further from its wall or ceiling
const float LAMP_FIXTURE_REACH	= 32.0f;	// nor from the glass of its fixture
const float LAMP_MAX_LENGTH		= 128.0f;
const float LAMP_MAX_RADIUS		= 12.0f;
const float LAMP_FIT			= 0.8f;		// of the way to a wall
const float LAMP_FIXTURE_NEAR	= 8.0f;		// a light this near to a lamp's glass is that lamp's, however small the glass
const float LAMP_SURE_AHEAD		= 4.0f;		// the glass of a lamp is no further than this on the room's side of its light
const float LAMP_MAX_GLASS		= 96.0f;	// a model with more glowing surface than this is a wall, a floor or a screen

/*
====================
R_Lamps_Clear

	A ball of the size R_LampRadius gives it, as bright in one direction as in another: what every lamp was
====================
*/
void R_Lamps_Clear( lamp_t &lamp ) {
	lamp.shape = LAMP_BULB;
	lamp.relative = false;
	lamp.radius = -1.0f;
	lamp.u.Set( 1.0f, 0.0f, 0.0f );
	lamp.v.Set( 0.0f, 1.0f, 0.0f );
	lamp.halfU = lamp.halfV = 0.0f;
	lamp.maxU = lamp.maxV = idMath::INFINITY;
	lamp.aim.Zero();
	lamp.side.Set( 1.0f, 0.0f, 0.0f );
	lamp.profile = NULL;
	lamp.profileScale = 1.0f;
}

/*
====================
StageGlows

	An added picture that takes no light: the way Doom 3's materials draw what shines by itself
====================
*/
static bool StageGlows( const shaderStage_t *stage ) {
	if ( stage->lighting != SL_AMBIENT || !stage->texture.image || stage->texture.cinematic || stage->texture.texgen != TG_EXPLICIT ) {
		return false;
	}
	return ( stage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS ) ) == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE );
}

/*
====================
GlowBox

	Cleared when nothing of the model glows
====================
*/
static const idBounds &GlowBox( const idRenderModel *model ) {
	const int key = lampGlowHash.GenerateKey( (int)( (uintptr_t)model >> 4 ), 0 );
	for ( int i = lampGlowHash.First( key ); i >= 0; i = lampGlowHash.Next( i ) ) {
		if ( lampGlows[i].model == model ) {
			return lampGlows[i].box;
		}
	}
	lampGlow_t glow;
	glow.model = model;
	glow.box.Clear();
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *surf = model->Surface( i );
		if ( !surf->shader || !surf->geometry || surf->geometry->numVerts < 3 ) {
			continue;
		}
		for ( int s = 0; s < surf->shader->GetNumStages(); s++ ) {
			if ( StageGlows( surf->shader->GetStage( s ) ) ) {
				glow.box.AddBounds( surf->geometry->bounds );
				break;
			}
		}
	}
	lampGlowHash.Add( key, lampGlows.Append( glow ) );
	return lampGlows[lampGlows.Num() - 1].box;
}

/*
====================
FindFixture

	The lamp model this light sits in: the one whose glowing part is nearest. Level geometry is one model per room and has no
	lamps to tell apart, so its lights go by their material.

	Most lights of a level are no lamp at all: mappers put them where a door, a floor or a face needed light, often a
	hand's width in front of it. Whatever glows near such a light (a sign, a screen, a wall panel with lit windows) must
	not become its lamp, or the light is aimed away from the very thing it was put there for. So a model counts only if
	a block in the lamps files names it, or if its name says it is a lamp and its glass has the size of one.
====================
*/
static bool IsLampModel( const idRenderModel *model, const idBounds &glow ) {
	if ( FindLampDef( model->Name() ) ) {
		return true;
	}
	if ( idStr::FindText( model->Name(), "light", false ) < 0 && idStr::FindText( model->Name(), "lamp", false ) < 0 ) {
		return false;
	}
	const idVec3 size = glow[1] - glow[0];
	return Max( size[0], Max( size[1], size[2] ) ) <= LAMP_MAX_GLASS;
}

static const idRenderEntityLocal *FindFixture( const idRenderLightLocal *light, idVec3 &glowCenter ) {
	const idRenderWorldLocal *world = light->world;
	const idVec3 &origin = light->globalLightOrigin;
	const idRenderEntityLocal *best = NULL;
	float bestDistance = LAMP_FIXTURE_REACH, nextDistance = idMath::INFINITY;
	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = world->entityDefs[i];
		if ( !def || !def->parms.hModel || def->parms.hModel->IsDynamicModel() != DM_STATIC ) {
			continue;
		}
		const float reach = def->referenceBounds.GetRadius() + LAMP_FIXTURE_REACH;
		if ( ( def->parms.origin - origin ).LengthSqr() > reach * reach || !idStr::Cmpn( def->parms.hModel->Name(), "_area", 5 ) ) {
			continue;
		}
		const idBounds &box = GlowBox( def->parms.hModel );
		if ( box.IsCleared() || !IsLampModel( def->parms.hModel, box ) ) {
			continue;
		}
		const idVec3 center = def->parms.origin + box.GetCenter() * def->parms.axis;
		// from the glass, not from the middle of a long tube
		const idVec3 local = ( origin - def->parms.origin ) * def->parms.axis.Transpose();
		idVec3 nearest;
		for ( int a = 0; a < 3; a++ ) {
			nearest[a] = idMath::ClampFloat( box[0][a], box[1][a], local[a] );
		}
		const float distance = ( local - nearest ).Length();
		// A light belongs to a lamp it sits at: no further from the glass than the glass is large. The lights in the
		// middle of a lift took one of the four small lamps in its corners for their own and shone away from the door.
		if ( distance > Max( ( box[1] - box[0] ).Length() * 0.5f, LAMP_FIXTURE_NEAR ) ) {
			nextDistance = Min( nextDistance, distance );
			continue;
		}
		if ( distance < bestDistance ) {
			nextDistance = Min( nextDistance, bestDistance );
			bestDistance = distance;
			best = def;
			glowCenter = center;
		} else {
			nextDistance = Min( nextDistance, distance );
		}
	}
	// between two lamps it belongs to neither
	if ( best && nextDistance < bestDistance * 2.0f + LAMP_FIXTURE_NEAR ) {
		return NULL;
	}
	return best;
}

/*
====================
FindMount

	The direction a lamp shines in is away from what it hangs on: the nearest wall, floor or ceiling of the level
====================
*/
static bool FindMount( const idRenderLightLocal *light, const idVec3 &origin, idVec3 &aim ) {
	float nearest = LAMP_MOUNT_REACH;
	bool found = false;
	for ( int i = 0; i < 26; i++ ) {
		const int n = i < 13 ? i : i + 1;	// the 26 neighbours of the middle of a 3x3x3 block
		idVec3 dir( (float)( n % 3 - 1 ), (float)( n / 3 % 3 - 1 ), (float)( n / 9 - 1 ) );
		dir.Normalize();
		modelTrace_t trace;
		if ( !light->world->FastWorldTrace( trace, origin, origin + dir * LAMP_MOUNT_REACH ) ) {
			continue;
		}
		// the distance to the surface, not along the ray, or a slanted ray into a wall would lose against a straight one
		// into a ceiling that is further away
		idVec3 normal = trace.normal;
		if ( normal * dir > 0.0f ) {
			normal = -normal;
		}
		const float distance = Max( ( origin - trace.point ) * normal, 0.0f );
		if ( distance < nearest ) {
			nearest = distance;
			aim = normal;
			found = true;
		}
	}
	return found && aim.Normalize() > 0.0f;
}

/*
====================
RoomAlong

	How far a lamp may reach from origin along dir and against it, without its ends standing in a wall
====================
*/
static float RoomAlong( const idRenderLightLocal *light, const idVec3 &dir ) {
	float room = LAMP_MAX_LENGTH;
	for ( int side = 0; side < 2; side++ ) {
		modelTrace_t trace;
		const idVec3 end = light->globalLightOrigin + dir * ( side ? -LAMP_MAX_LENGTH : LAMP_MAX_LENGTH );
		if ( light->world->FastWorldTrace( trace, light->globalLightOrigin, end ) ) {
			room = Min( room, trace.fraction * LAMP_MAX_LENGTH );
		}
	}
	return room * LAMP_FIT;
}

/*
====================
MaterialShape

	No model to measure: the words mappers gave their light materials. Sizes in lamp radii.
====================
*/
static void MaterialShape( const idRenderLightLocal *light, lamp_t &lamp ) {
	// not "square" or "long": lights/squarelight1 and its kind are the falloff pictures of half of all lights
	static const char *tubes[] = { "fluor", "tube", "strip" };
	static const char *panels[] = { "panel" };
	const char *name = light->lightShader->GetName();
	for ( int i = 0; i < (int)( sizeof( tubes ) / sizeof( tubes[0] ) ); i++ ) {
		if ( idStr::FindText( name, tubes[i], false ) >= 0 ) {
			lamp.shape = LAMP_TUBE;
			lamp.relative = true;
			lamp.halfU = 2.5f;
			return;
		}
	}
	for ( int i = 0; i < (int)( sizeof( panels ) / sizeof( panels[0] ) ); i++ ) {
		if ( idStr::FindText( name, panels[i], false ) >= 0 ) {
			lamp.shape = LAMP_PANEL;
			lamp.relative = true;
			lamp.halfU = 1.2f;
			lamp.halfV = 0.8f;
			return;
		}
	}
}

/*
====================
OrientShape

	u, v from three axes and their sizes: a tube runs along the longest axis that lies flat against the mount, a panel
	faces away from it
====================
*/
static void OrientShape( lamp_t &lamp, const idMat3 &axis, const idVec3 &size, int along, int across ) {
	float best = -1.0f;
	for ( int a = 0; a < 3 && along < 0; a++ ) {
		const float flat = 1.0f - idMath::Fabs( axis[a] * lamp.aim );	// 1 without a mount
		if ( size[a] * flat > best ) {
			best = size[a] * flat;
			lamp.u = axis[a];
		}
	}
	if ( along >= 0 ) {
		lamp.u = axis[along];
	}
	if ( across >= 0 ) {
		lamp.v = axis[across];
		return;
	}
	best = -1.0f;
	for ( int a = 0; a < 3; a++ ) {
		const float flat = ( 1.0f - idMath::Fabs( axis[a] * lamp.aim ) ) * ( 1.0f - idMath::Fabs( axis[a] * lamp.u ) );
		if ( size[a] * flat > best ) {
			best = size[a] * flat;
			lamp.v = axis[a];
		}
	}
}

/*
====================
R_Lamps_Resolve

	Sets light->lamp. Only for lights that have never moved: a swinging lamp, a muzzle flash or the flashlight would ask
	for the walls around it every frame, and stay the balls they were.
====================
*/
void R_Lamps_Resolve( idRenderLightLocal *light ) {
	lamp_t &lamp = light->lamp;
	R_Lamps_Clear( lamp );
	light->lampKnown = true;
	const idMaterial *shader = light->lightShader;
	if ( light->lightHasMoved || !light->world || light->parms.parallel || !shader
		|| shader->IsAmbientLight() || shader->IsFogLight() || shader->IsBlendLight() ) {
		return;
	}
	const idVec3 &origin = light->globalLightOrigin;
	if ( light->world->PointInArea( origin ) < 0 ) {
		return;		// in a wall: every direction would be a guess
	}

	idVec3 glowCenter = origin;
	const idRenderEntityLocal *fixture = FindFixture( light, glowCenter );
	const lampDef_t *def = fixture ? FindLampDef( fixture->parms.hModel->Name() ) : NULL;
	bool byMaterial = false;
	if ( !def ) {
		def = FindLampDef( shader->GetName() );
		byMaterial = def != NULL;
	}

	bool mounted;
	if ( !light->parms.pointLight ) {
		// a spot shines where it points. It keeps its size unless a block says otherwise: its beam is its picture.
		lamp.aim = light->parms.target * light->parms.axis;
		mounted = lamp.aim.Normalize() > 0.0f;
		if ( !def ) {
			lamp.aim.Zero();
			return;
		}
	} else {
		mounted = FindMount( light, origin, lamp.aim );
		if ( !mounted && fixture ) {
			// a lamp on a pole or a chain: out of its fixture
			lamp.aim = origin - glowCenter;
			mounted = lamp.aim.Normalize() > 1.0f;
		}
		if ( !mounted ) {
			lamp.aim.Zero();
		}
	}

	if ( def && def->hasShape ) {
		// "the longest": of the fixture's model, or of the light's own box
		const bool ofFixture = fixture && !byMaterial;
		const idMat3 &axis = ofFixture ? fixture->parms.axis : light->parms.axis;
		const idVec3 size = ofFixture ? fixture->referenceBounds[1] - fixture->referenceBounds[0] : light->parms.lightRadius;
		lamp.shape = def->shape;
		if ( def->shape == LAMP_BULB ) {
			lamp.radius = def->length * 0.5f;
		} else {
			OrientShape( lamp, axis, size, def->along, def->across );
			lamp.halfU = def->length * 0.5f;
			lamp.halfV = def->shape == LAMP_PANEL ? def->width * 0.5f : 0.0f;
			lamp.radius = def->shape == LAMP_TUBE ? def->width * 0.5f : 0.0f;
		}
	} else if ( fixture ) {
		// the glass of the fixture, as it is
		const idBounds &box = GlowBox( fixture->parms.hModel );
		const idVec3 size = ( box[1] - box[0] ) * 0.5f;
		int order[3] = { 0, 1, 2 };
		for ( int i = 0; i < 2; i++ ) {
			for ( int j = i + 1; j < 3; j++ ) {
				if ( size[order[j]] > size[order[i]] ) {
					const int swap = order[i];
					order[i] = order[j];
					order[j] = swap;
				}
			}
		}
		const float longest = size[order[0]], middle = size[order[1]], shortest = size[order[2]];
		if ( longest >= 2.5f * middle ) {
			lamp.shape = LAMP_TUBE;
			lamp.u = fixture->parms.axis[order[0]];
			lamp.halfU = longest;
			lamp.radius = Max( ( middle + shortest ) * 0.5f, 0.5f );
		} else if ( shortest <= 0.4f * middle ) {
			lamp.shape = LAMP_PANEL;
			lamp.u = fixture->parms.axis[order[0]];
			lamp.v = fixture->parms.axis[order[1]];
			lamp.halfU = longest;
			lamp.halfV = middle;
			lamp.radius = 0.0f;
		} else {
			lamp.radius = Max( ( longest + middle + shortest ) / 3.0f, 0.5f );
		}
	} else if ( light->parms.pointLight ) {
		MaterialShape( light, lamp );
		if ( lamp.shape != LAMP_BULB ) {
			OrientShape( lamp, light->parms.axis, light->parms.lightRadius, -1, -1 );
		}
	}

	if ( lamp.shape != LAMP_BULB ) {
		lamp.halfU = Min( lamp.halfU, LAMP_MAX_LENGTH * 0.5f );
		lamp.halfV = Min( lamp.halfV, LAMP_MAX_LENGTH * 0.5f );
		lamp.maxU = RoomAlong( light, lamp.u );
		lamp.maxV = lamp.shape == LAMP_PANEL ? RoomAlong( light, lamp.v ) : 0.0f;
		if ( lamp.shape == LAMP_PANEL && mounted ) {
			// it faces the room
			const idVec3 normal = lamp.u.Cross( lamp.v );
			if ( idMath::Fabs( normal * lamp.aim ) > 0.5f ) {
				lamp.aim = normal * lamp.aim > 0.0f ? normal : -normal;
				lamp.aim.Normalize();
			}
		}
	}
	if ( lamp.radius >= 0.0f ) {
		lamp.radius = Min( lamp.radius, LAMP_MAX_RADIUS );
	}

	// A profile takes light away from one side, so it needs a lamp we are sure of: a block in the lamps files, or a
	// lamp model with the light in front of it. A light that only has a wall near it shines all around, as does a lamp
	// hanging free: the wall may be the door it was put there to light.
	bool sure = def != NULL;
	if ( !sure && fixture && mounted ) {
		sure = ( glowCenter - origin ) * lamp.aim <= LAMP_SURE_AHEAD;
		// the lamp itself must hang on the same wall as its light: seen from its glass, the room lies the same way
		idVec3 glassAim;
		if ( sure && light->world->PointInArea( glowCenter ) >= 0 ) {
			sure = FindMount( light, glowCenter, glassAim ) && glassAim * lamp.aim > 0.7f;
		}
	}
	if ( !mounted || !sure ) {
		lamp.aim.Zero();
		return;
	}
	// the profile's horizontal zero runs along the lamp
	lamp.side = lamp.u - lamp.aim * ( lamp.u * lamp.aim );
	if ( lamp.shape == LAMP_BULB || lamp.side.Normalize() < 0.1f ) {
		idVec3 up;
		lamp.aim.NormalVectors( lamp.side, up );
	}
	const lampProfile_t *profile;
	if ( def && def->hasProfile ) {
		profile = def->profile;
	} else if ( !light->parms.pointLight ) {
		profile = NULL;
	} else {
		profile = R_FindLampProfile( lamp.shape == LAMP_TUBE ? "tube" : lamp.shape == LAMP_PANEL ? "panel" : "bulkhead" );
	}
	if ( profile ) {
		lamp.profile = profile->image;
		lamp.profileScale = profile->scale;
	}
}

/*
====================
R_ListLamps_f

	What R_Lamps_Resolve made of the lights that were in view so far, to check the files in lamps/ against a level
====================
*/
void R_ListLamps_f( const idCmdArgs &args ) {
	static const char *shapes[] = { "bulb", "tube", "panel" };
	const idRenderWorldLocal *world = tr.primaryWorld;
	if ( !world ) {
		return;
	}
	int counts[3] = { 0, 0, 0 }, profiles = 0;
	for ( int i = 0; i < world->lightDefs.Num(); i++ ) {
		const idRenderLightLocal *light = world->lightDefs[i];
		if ( !light || !light->lampKnown ) {
			continue;
		}
		const lamp_t &lamp = light->lamp;
		counts[lamp.shape]++;
		profiles += lamp.profile != NULL;
		if ( lamp.shape == LAMP_BULB && lamp.radius < 0.0f && !lamp.profile ) {
			continue;	// as it always was
		}
		const idVec3 &at = light->globalLightOrigin;
		common->Printf( "%4i at %6.0f %6.0f %6.0f %-5s %5.1f x %5.1f%s radius %4.1f aim %4.1f %4.1f %4.1f  %s  (%s)\n", i, at[0], at[1], at[2], shapes[lamp.shape],
			2.0f * Min( lamp.halfU, lamp.maxU ), 2.0f * Min( lamp.halfV, lamp.maxV ), lamp.relative ? " radii" : "", lamp.radius,
			lamp.aim[0], lamp.aim[1], lamp.aim[2], lamp.profile ? lamp.profile->imgName.c_str() : "no profile", light->lightShader->GetName() );
	}
	common->Printf( "%i bulbs, %i tubes, %i panels, %i with a profile\n", counts[0], counts[1], counts[2], profiles );
}
