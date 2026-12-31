// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	Strand hair, the front end's half: see StrandHair.h

	Reading a head's file:				idStrandHair::Load
	Moving its guides:					idStrandSim::Advance, once per frame from R_Strands_Update
	Handing a frame's hair over:		R_Strands_AddSurfaces, then Vulkan/vk_strands.cpp

===============================================================================
*/

#include <algorithm>
#include <atomic>
#include <memory>
#include <vector>

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/StrandHair.h"

idCVar r_strandHair( "r_strandHair", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"heads that have a file of strands get hair made of single strands when they are close. 0 = the layered strips of r_hair everywhere, at no cost" );
idCVar r_strandHairDistance( "r_strandHairDistance", "200", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"farther away than this many units the layered strips are enough; zooming in counts as coming closer", 0.0f, 100000.0f );
idCVar r_strandHairFull( "r_strandHairFull", "48", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"nearer than this many units every strand is drawn. Each doubling of the distance halves their number and makes them wider", 1.0f, 100000.0f );
idCVar r_strandHairMax( "r_strandHairMax", "20000", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"the most strands drawn for one part of a head's hair. A file with more draws its first ones wider", 100, 200000 );
idCVar r_strandHairMove( "r_strandHairMove", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"strands swing, fall and settle on their own. 0 = they keep the shape they were combed to" );

const float STRAND_STEP			= 1.0f / 90.0f;		// seconds
const int STRAND_MAX_STEPS		= 3;				// per frame, a slow frame moves the hair less far instead
const float STRAND_GRAVITY		= 386.0f;			// units (inches) per second squared
const float STRAND_TELEPORT		= 48.0f;			// a head that jumps this far in a frame was not moved but put there
const float STRAND_STILL		= 0.002f;			// a point moving less than this per frame is at rest
const int STRAND_STILL_FRAMES	= 12;
const int STRAND_GRID			= 16;				// cells along each axis
const float STRAND_FRICTION		= 0.25f;			// share of the speed of the guides around it that a guide takes over
const float STRAND_PUSH			= 0.06f;			// units a crowded guide is pushed towards room, per point too many
const float STRAND_FREE			= 6.0f;				// units of hair that hang freely; what is shorter holds its shape
const int STRAND_MOST_LEVELS	= 3;				// of fewer strands

static std::atomic<uint32_t>	strandGroupIds( 0 );
static const idRenderEntityLocal *strandsShown;

/*
====================
strandGroup_t::strandGroup_t
====================
*/
strandGroup_t::strandGroup_t() {
	shader = NULL;
	pointsPerStrand = numGuides = numStrands = 0;
	width = tipWidth = 0.0f;
	stiffness[0] = stiffness[1] = damping = gravity = 0.0f;
	center.Zero();
	centerJoint = 0;
	jointBounds.Clear();
	id = ++strandGroupIds;
	guideOffset = strandOffset = pointOffset = 0;
	poolFirst = poolCount = indexFirst = indexCount = 0;
	generation = 0;
}

/*
====================
strandGroup_t::~strandGroup_t
====================
*/
strandGroup_t::~strandGroup_t() {
	VK_Strands_FreeGroup( this );
}

/*
================================================================================================

	idStrandHair

	The file, all numbers little endian:

		"D3STRAND", int version
		int numJoints, a string each: the joints of the head that hair hangs on, by name
		int numGroups, each:
			string material
			int numReplaces, a string each: strip hair materials these strands stand in for
			int pointsPerStrand, numGuides, numStrands
			float width, tipWidth, stiffness of the root, of the tip, damping, gravity
			int joint, vec3: the middle of the head
			int numSpheres, each int joint, vec3 center, float radius
			numGuides times: int joint, pointsPerStrand vec3 in the space of that joint
			numStrands times: int guide, float u, v of the root on the scalp,
				pointsPerStrand times vec3 offset from the guide's point, float depth below the outer hair (0..1)

	tools/models/hair writes it. The strands come in an order in which any number of the first ones cover the whole head.

================================================================================================
*/

/*
====================
R_ReadStrandFloats
====================
*/
static bool R_ReadStrandFloats( idFile *file, float *out, int count ) {
	if ( file->Read( out, count * (int)sizeof( float ) ) != count * (int)sizeof( float ) ) {
		return false;
	}
	LittleRevBytes( out, sizeof( float ), count );
	for ( int i = 0; i < count; i++ ) {
		if ( FLOAT_IS_NAN( out[i] ) || FLOAT_IS_INF( out[i] ) ) {
			return false;
		}
	}
	return true;
}

/*
====================
R_StrandJointPoint

	A point of a joint's space in the space of the model
====================
*/
static idVec3 R_StrandJointPoint( const idJointMat &joint, const idVec3 &point ) {
	return joint * idVec4( point.x, point.y, point.z, 1.0f );
}

/*
====================
R_StrandNumber

	Between 0 and 1, the same for the same strand every time
====================
*/
static float R_StrandNumber( uint32_t strand ) {
	uint32_t h = strand * 747796405u + 2891336963u;
	h = ( ( h >> ( ( h >> 28 ) + 4 ) ) ^ h ) * 277803737u;
	h ^= h >> 22;
	return ( h >> 8 ) * ( 1.0f / 16777216.0f );
}

/*
====================
idStrandHair::Pack

	What strand_ribbons.comp reads: a word for every guide (its joint), four for every strand (its guide, a number of
	its own, where its root is on the scalp) and four for every point of every strand (its offset from the guide's
	point and how deep it lies in the hair).
====================
*/
void idStrandHair::Pack( strandGroup_t &group, const std::vector<int> &strandGuides, const std::vector<float> &strandRoots,
		const std::vector<idVec4> &strandPoints ) {
	const int points = group.pointsPerStrand;
	group.guideOffset = 0;
	group.strandOffset = (uint32_t)group.numGuides;
	group.pointOffset = group.strandOffset + (uint32_t)group.numStrands * 4;
	group.words.resize( group.pointOffset + (size_t)group.numStrands * points * 4 );
	uint32_t *words = group.words.data();
	for ( int i = 0; i < group.numGuides; i++ ) {
		words[i] = (uint32_t)group.guideJoints[i];
	}
	for ( int i = 0; i < group.numStrands; i++ ) {
		uint32_t *strand = words + group.strandOffset + i * 4;
		const float number = R_StrandNumber( (uint32_t)i + group.id * 7919u );
		strand[0] = (uint32_t)strandGuides[i];
		memcpy( &strand[1], &number, sizeof( float ) );
		memcpy( &strand[2], &strandRoots[i * 2], 2 * sizeof( float ) );
	}
	memcpy( words + group.pointOffset, strandPoints.data(), strandPoints.size() * sizeof( idVec4 ) );

	// a ribbon has two vertexes at every point
	group.indexes.resize( (size_t)group.numStrands * ( points - 1 ) * 6 );
	uint32_t *index = group.indexes.data();
	for ( int i = 0; i < group.numStrands; i++ ) {
		for ( int k = 0; k < points - 1; k++, index += 6 ) {
			const uint32_t a = (uint32_t)( i * points + k ) * 2;
			index[0] = a;
			index[1] = a + 1;
			index[2] = a + 2;
			index[3] = a + 1;
			index[4] = a + 3;
			index[5] = a + 2;
		}
	}
}

/*
====================
idStrandHair::ReadGroup
====================
*/
bool idStrandHair::ReadGroup( idFile *file, const char *fileName, const idList<int> &jointFor, strandGroup_t &group ) {
	idStr name;
	int count;
	file->ReadString( name );
	group.shader = declManager->FindMaterial( name );
	file->ReadInt( count );
	if ( count < 0 || count > 64 ) {
		return false;
	}
	for ( int i = 0; i < count; i++ ) {
		file->ReadString( name );
		group.replaces.Append( declManager->FindMaterial( name ) );
	}
	file->ReadInt( group.pointsPerStrand );
	file->ReadInt( group.numGuides );
	file->ReadInt( group.numStrands );
	if ( group.pointsPerStrand < STRAND_MIN_POINTS || group.pointsPerStrand > STRAND_MAX_POINTS || group.numGuides < 1
			|| group.numGuides > 65536 || group.numStrands < 1 || group.numStrands > 1000000 ) {
		return false;
	}
	float numbers[6];
	if ( !R_ReadStrandFloats( file, numbers, 6 ) ) {
		return false;
	}
	group.width = idMath::ClampFloat( 0.0001f, 4.0f, numbers[0] );
	group.tipWidth = idMath::ClampFloat( 0.0f, 1.0f, numbers[1] );
	group.stiffness[0] = idMath::ClampFloat( 0.0f, 1.0f, numbers[2] );
	group.stiffness[1] = idMath::ClampFloat( 0.0f, 1.0f, numbers[3] );
	group.damping = idMath::ClampFloat( 0.0f, 1.0f, numbers[4] );
	group.gravity = idMath::ClampFloat( -4.0f, 4.0f, numbers[5] );

	// the joints of the file that this group really uses, in the order they come up
	idList<int> slotFor;
	slotFor.AssureSize( jointFor.Num(), -1 );
	struct local_t {
		static int Slot( int fileJoint, const idList<int> &jointFor, idList<int> &slotFor, strandGroup_t &group ) {
			if ( fileJoint < 0 || fileJoint >= jointFor.Num() ) {
				return -1;
			}
			if ( slotFor[fileJoint] < 0 ) {
				slotFor[fileJoint] = (int)group.joints.size();
				group.joints.push_back( jointFor[fileJoint] );
			}
			return slotFor[fileJoint];
		}
	};

	int joint;
	file->ReadInt( joint );
	group.centerJoint = local_t::Slot( joint, jointFor, slotFor, group );
	if ( group.centerJoint < 0 || !R_ReadStrandFloats( file, group.center.ToFloatPtr(), 3 ) ) {
		return false;
	}
	file->ReadInt( count );
	if ( count < 0 || count > 64 ) {
		return false;
	}
	group.spheres.resize( count );
	for ( int i = 0; i < count; i++ ) {
		strandSphere_t &sphere = group.spheres[i];
		file->ReadInt( joint );
		sphere.joint = local_t::Slot( joint, jointFor, slotFor, group );
		if ( sphere.joint < 0 || !R_ReadStrandFloats( file, sphere.center.ToFloatPtr(), 3 ) || !R_ReadStrandFloats( file, &sphere.radius, 1 ) ) {
			return false;
		}
	}

	const int points = group.pointsPerStrand;
	group.guideJoints.resize( group.numGuides );
	group.guidePoints.resize( (size_t)group.numGuides * points );
	group.guideLengths.resize( (size_t)group.numGuides * points );
	float longest = 0.0f;
	for ( int i = 0; i < group.numGuides; i++ ) {
		file->ReadInt( joint );
		group.guideJoints[i] = local_t::Slot( joint, jointFor, slotFor, group );
		idVec3 *guide = &group.guidePoints[(size_t)i * points];
		if ( group.guideJoints[i] < 0 || !R_ReadStrandFloats( file, guide->ToFloatPtr(), points * 3 ) ) {
			return false;
		}
		float length = 0.0f;
		group.guideLengths[(size_t)i * points] = 0.0f;
		for ( int k = 1; k < points; k++ ) {
			const float segment = ( guide[k] - guide[k - 1] ).Length();
			group.guideLengths[(size_t)i * points + k] = segment;
			length += segment;
		}
		longest = Max( longest, length );
		for ( int k = 0; k < points; k++ ) {
			group.jointBounds.AddPoint( guide[k] );
		}
	}

	std::vector<int> strandGuides( group.numStrands );
	std::vector<float> strandRoots( (size_t)group.numStrands * 2 );
	std::vector<idVec4> strandPoints( (size_t)group.numStrands * points );
	float farthest = 0.0f;
	for ( int i = 0; i < group.numStrands; i++ ) {
		file->ReadInt( strandGuides[i] );
		idVec4 *strand = &strandPoints[(size_t)i * points];
		if ( strandGuides[i] < 0 || strandGuides[i] >= group.numGuides || !R_ReadStrandFloats( file, &strandRoots[(size_t)i * 2], 2 )
				|| !R_ReadStrandFloats( file, strand->ToFloatPtr(), points * 4 ) ) {
			return false;
		}
		for ( int k = 0; k < points; k++ ) {
			farthest = Max( farthest, strand[k].ToVec3().LengthSqr() );
			strand[k].w = idMath::ClampFloat( 0.0f, 1.0f, strand[k].w );
		}
	}
	// the strands around a guide, and how far the hair can swing out of the shape it was combed to
	group.jointBounds.ExpandSelf( idMath::Sqrt( farthest ) + 0.5f * longest );
	Pack( group, strandGuides, strandRoots, strandPoints );
	return true;
}

/*
====================
idStrandHair::Load
====================
*/
idStrandHair *idStrandHair::Load( const char *modelName, const idList<idMD5Joint> &joints ) {
	idStr fileName = modelName;
	fileName.SetFileExtension( "strands" );
	idFile *file = fileSystem->OpenFileRead( fileName );
	if ( !file ) {
		return NULL;
	}
	char magic[8];
	int version = 0, count = 0;
	file->Read( magic, sizeof( magic ) );
	file->ReadInt( version );
	file->ReadInt( count );
	if ( memcmp( magic, "D3STRAND", sizeof( magic ) ) != 0 || version != STRAND_FILE_VERSION || count < 1 || count > 256 ) {
		common->Warning( "%s: not a file of strands of version %d", fileName.c_str(), STRAND_FILE_VERSION );
		fileSystem->CloseFile( file );
		return NULL;
	}
	idList<int> jointFor;
	jointFor.SetNum( count );
	for ( int i = 0; i < count; i++ ) {
		idStr name;
		file->ReadString( name );
		jointFor[i] = -1;
		for ( int j = 0; j < joints.Num() && jointFor[i] < 0; j++ ) {
			if ( !joints[j].name.Icmp( name ) ) {
				jointFor[i] = j;
			}
		}
		if ( jointFor[i] < 0 ) {
			common->Warning( "%s: no joint '%s' in %s, the strands are left out", fileName.c_str(), name.c_str(), modelName );
			fileSystem->CloseFile( file );
			return NULL;
		}
	}
	file->ReadInt( count );
	idStrandHair *hair = new idStrandHair;
	bool good = count >= 1 && count <= 16;
	for ( int i = 0; good && i < count; i++ ) {
		std::shared_ptr<strandGroup_t> group = std::make_shared<strandGroup_t>();
		good = ReadGroup( file, fileName, jointFor, *group );
		if ( good && !group->shader->IsStrandHair() ) {
			common->Warning( "%s: material '%s' has no 'strandHair'", fileName.c_str(), group->shader->GetName() );
			good = false;
		}
		hair->groups.push_back( group );
	}
	fileSystem->CloseFile( file );
	if ( !good ) {
		common->Warning( "%s: damaged, the strands are left out", fileName.c_str() );
		delete hair;
		return NULL;
	}
	return hair;
}

/*
====================
idStrandHair::Memory
====================
*/
int idStrandHair::Memory( void ) const {
	size_t total = sizeof( *this );
	for ( size_t i = 0; i < groups.size(); i++ ) {
		const strandGroup_t &group = *groups[i];
		total += sizeof( group ) + ( group.words.size() + group.indexes.size() ) * sizeof( uint32_t )
			+ group.guidePoints.size() * sizeof( idVec3 ) + group.guideLengths.size() * sizeof( float );
	}
	return (int)total;
}

/*
================================================================================================

	idStrandSim

================================================================================================
*/

/*
====================
idStrandSim::idStrandSim
====================
*/
idStrandSim::idStrandSim( void ) {
	madeFor = NULL;
	lastTime = 0;
	unspent = 0.0f;
	stillFrames = 0;
	lastOrigin.Zero();
}

/*
====================
idStrandSim::Comb

	Where every point of the guides belongs with the head as it stands now
====================
*/
void idStrandSim::Comb( const strandGroup_t &group, const renderEntity_t &ent, std::vector<idVec3> &combed ) const {
	const int points = group.pointsPerStrand;
	combed.resize( group.guidePoints.size() );
	for ( int i = 0; i < group.numGuides; i++ ) {
		const int joint = group.joints[group.guideJoints[i]];
		if ( joint >= ent.numJoints ) {
			continue;
		}
		const idJointMat &mat = ent.joints[joint];
		for ( int k = 0; k < points; k++ ) {
			const size_t at = (size_t)i * points + k;
			combed[at] = ent.origin + R_StrandJointPoint( mat, group.guidePoints[at] ) * ent.axis;
		}
	}
}

/*
====================
idStrandSim::Reset
====================
*/
void idStrandSim::Reset( const idStrandHair &hair, const renderEntity_t &ent ) {
	madeFor = &hair;
	groups.resize( hair.groups.size() );
	for ( size_t i = 0; i < groups.size(); i++ ) {
		Comb( *hair.groups[i], ent, groups[i].combed );
		groups[i].points = groups[i].combed;
		groups[i].last = groups[i].combed;
	}
	unspent = 0.0f;
	stillFrames = 0;
	lastOrigin = ent.origin;
}

/*
====================
idStrandSim::Crowd

	The strands of a real head rub on each other and take up room. With a tenth of them moved that is too much to work
	out guide against guide, and the guides are too far apart to touch anyway: a grid around the hair holds how many
	points are in each cell and how fast they are on average. A point takes over a share of that speed, which keeps a
	lock together, and where more points crowd into a cell than were combed into it, they are pushed to where there is room.
====================
*/
void idStrandSim::Crowd( const strandGroup_t &group, group_t &state, float seconds ) {
	const int points = group.pointsPerStrand;
	idBounds bounds;
	bounds.Clear();
	for ( size_t i = 0; i < state.points.size(); i++ ) {
		bounds.AddPoint( state.points[i] );
		bounds.AddPoint( state.combed[i] );
	}
	bounds.ExpandSelf( 0.01f );
	const idVec3 size = bounds[1] - bounds[0];
	const idVec3 scale( STRAND_GRID / size.x, STRAND_GRID / size.y, STRAND_GRID / size.z );
	const int numCells = STRAND_GRID * STRAND_GRID * STRAND_GRID;
	cells.assign( numCells, vec4_zero );
	restCells.assign( numCells, vec4_zero );

	struct local_t {
		static int Cell( const idVec3 &p, const idBounds &bounds, const idVec3 &scale, int offset[3] ) {
			int at[3];
			for ( int i = 0; i < 3; i++ ) {
				at[i] = idMath::ClampInt( 0, STRAND_GRID - 1, (int)( ( p[i] - bounds[0][i] ) * scale[i] ) + ( offset ? offset[i] : 0 ) );
			}
			return ( at[2] * STRAND_GRID + at[1] ) * STRAND_GRID + at[0];
		}
	};

	for ( size_t i = 0; i < state.points.size(); i++ ) {
		idVec4 &cell = cells[local_t::Cell( state.points[i], bounds, scale, NULL )];
		const idVec3 speed = state.points[i] - state.last[i];
		cell.x += speed.x;
		cell.y += speed.y;
		cell.z += speed.z;
		cell.w += 1.0f;
		restCells[local_t::Cell( state.combed[i], bounds, scale, NULL )].w += 1.0f;
	}
	const float friction = 1.0f - idMath::Pow( 1.0f - STRAND_FRICTION, seconds * 60.0f );
	const float push = STRAND_PUSH * seconds * 60.0f;
	for ( size_t i = 0; i < state.points.size(); i++ ) {
		if ( i % points == 0 ) {
			continue;		// a root
		}
		idVec3 &p = state.points[i];
		const idVec4 &cell = cells[local_t::Cell( p, bounds, scale, NULL )];
		if ( cell.w > 1.0f ) {
			const idVec3 speed = p - state.last[i];
			const idVec3 shared = cell.ToVec3() * ( 1.0f / cell.w );
			state.last[i] = p - ( speed + ( shared - speed ) * friction );
		}
		// towards the neighbouring cells that have fewer points too many
		idVec3 room;
		for ( int axis = 0; axis < 3; axis++ ) {
			int before[3] = { 0, 0, 0 }, after[3] = { 0, 0, 0 };
			before[axis] = -1;
			after[axis] = 1;
			const int a = local_t::Cell( p, bounds, scale, before ), b = local_t::Cell( p, bounds, scale, after );
			room[axis] = Max( cells[a].w - restCells[a].w, 0.0f ) - Max( cells[b].w - restCells[b].w, 0.0f );
		}
		const float most = 0.25f * Min( size.x, Min( size.y, size.z ) ) / STRAND_GRID;
		p += ( room * push ).Truncate( most );
	}
}

/*
====================
idStrandSim::Step

	Returns how far the point that moved most went
====================
*/
float idStrandSim::Step( const strandGroup_t &group, group_t &state, const renderEntity_t &ent, float seconds ) {
	const int points = group.pointsPerStrand;
	const float per60 = seconds * 60.0f;
	const float keep = idMath::Pow( 1.0f - group.damping, per60 );
	const idVec3 fall( 0.0f, 0.0f, -STRAND_GRAVITY * group.gravity * seconds * seconds );

	// the head and shoulders where they are now
	idVec4 *spheres = (idVec4 *)_alloca16( ( group.spheres.size() + 1 ) * sizeof( idVec4 ) );
	for ( size_t i = 0; i < group.spheres.size(); i++ ) {
		const int joint = group.joints[group.spheres[i].joint];
		const idVec3 center = joint < ent.numJoints ? ent.origin + R_StrandJointPoint( ent.joints[joint], group.spheres[i].center ) * ent.axis : ent.origin;
		spheres[i].Set( center.x, center.y, center.z, group.spheres[i].radius );
	}

	// a point pulls back to its place the harder the nearer it is to the root: stubble is all root
	float *pull = (float *)_alloca16( points * sizeof( float ) );
	for ( int k = 0; k < points; k++ ) {
		const float along = (float)k / ( points - 1 );
		float stiffness = group.stiffness[0] + ( group.stiffness[1] - group.stiffness[0] ) * along;
		if ( k == 1 ) {
			stiffness = Max( stiffness, 0.8f );		// a hair leaves the skin in the direction it grows in
		}
		pull[k] = 1.0f - idMath::Pow( 1.0f - Min( stiffness, 0.9999f ), per60 );
	}

	float farthest = 0.0f;
	for ( int i = 0; i < group.numGuides; i++ ) {
		idVec3 *p = &state.points[(size_t)i * points];
		idVec3 *last = &state.last[(size_t)i * points];
		const idVec3 *combed = &state.combed[(size_t)i * points];
		const float *lengths = &group.guideLengths[(size_t)i * points];
		p[0] = last[0] = combed[0];
		float reach = 0.0f;
		for ( int k = 1; k < points; k++ ) {
			const idVec3 before = p[k];
			idVec3 at = before + ( before - last[k] ) * keep + fall;
			at += ( combed[k] - at ) * pull[k];
			// a hair bends under its own weight with the fourth power of its length: a short one stands as it was combed
			// however soft the hair is, and only what is longer than STRAND_FREE hangs and swings as the stiffness lets it
			reach += lengths[k];
			if ( reach < STRAND_FREE ) {
				const float most = reach * Square( reach / STRAND_FREE );
				at = combed[k] + ( at - combed[k] ).Truncate( most );
			}
			// as far from the point before it as it was combed. Root to tip only: the tip follows, the root never gives
			idVec3 along = at - p[k - 1];
			if ( along.Normalize() < 1e-6f ) {
				along = combed[k] - combed[k - 1];
				along.Normalize();
			}
			at = p[k - 1] + along * lengths[k];
			for ( size_t s = 0; s < group.spheres.size(); s++ ) {
				idVec3 out = at - spheres[s].ToVec3();
				const float distance = out.LengthSqr();
				// a head is no ball: hair combed closer to its middle than the ball is wide lies on the skin there,
				// and pushing it out to the ball would crumple it against its own length
				const float radius = Min( spheres[s].w, ( combed[k] - spheres[s].ToVec3() ).Length() );
				if ( distance < radius * radius && distance > 1e-8f ) {
					at = spheres[s].ToVec3() + out * ( radius * idMath::InvSqrt( distance ) );
				}
			}
			last[k] = before;
			p[k] = at;
			farthest = Max( farthest, ( at - before ).LengthSqr() );
		}
	}
	return idMath::Sqrt( farthest );
}

/*
====================
idStrandSim::Advance
====================
*/
bool idStrandSim::Advance( const idStrandHair &hair, const renderEntity_t &ent, int time ) {
	bool fresh = madeFor != &hair || groups.size() != hair.groups.size();
	for ( size_t i = 0; !fresh && i < groups.size(); i++ ) {
		fresh = groups[i].points.size() != hair.groups[i]->guidePoints.size();
	}
	if ( fresh || ( ent.origin - lastOrigin ).LengthSqr() > STRAND_TELEPORT * STRAND_TELEPORT || time < lastTime ) {
		Reset( hair, ent );
		lastTime = time;
		return true;
	}
	const float elapsed = ( time - lastTime ) * 0.001f;
	lastTime = time;
	if ( elapsed <= 0.0f ) {
		return false;		// paused, or a second view of the same moment
	}
	// how far the head itself went, which is not the hair moving
	const idVec3 carried = ent.origin - lastOrigin;
	lastOrigin = ent.origin;

	if ( !r_strandHairMove.GetBool() ) {
		float moved = 0.0f;
		for ( size_t i = 0; i < groups.size(); i++ ) {
			std::vector<idVec3> &combed = groups[i].combed;
			const idVec3 was = combed.empty() ? vec3_origin : combed.back();
			Comb( *hair.groups[i], ent, combed );
			moved = Max( moved, combed.empty() ? 0.0f : ( combed.back() - was ).LengthSqr() );
			groups[i].points = groups[i].last = combed;
		}
		return moved > STRAND_STILL * STRAND_STILL;
	}

	unspent = Min( unspent + elapsed, STRAND_MAX_STEPS * STRAND_STEP );
	float farthest = 0.0f;
	bool stepped = false;
	for ( ; unspent >= STRAND_STEP; unspent -= STRAND_STEP ) {
		for ( size_t i = 0; i < groups.size(); i++ ) {
			const strandGroup_t &group = *hair.groups[i];
			if ( !stepped ) {
				Comb( group, ent, groups[i].combed );
			}
			// the push first: the step after it puts every point back at its length and within the shape it holds
			if ( group.numGuides > 8 ) {
				Crowd( group, groups[i], STRAND_STEP );
			}
			farthest = Max( farthest, Step( group, groups[i], ent, STRAND_STEP ) );
		}
		stepped = true;
	}
	if ( !stepped ) {
		return stillFrames < STRAND_STILL_FRAMES;	// a frame shorter than a step
	}
	// hair that rides along on a walking head lies still on it
	farthest = Max( farthest - carried.Length(), 0.0f );
	stillFrames = farthest > STRAND_STILL ? 0 : stillFrames + 1;
	return stillFrames < STRAND_STILL_FRAMES;
}

/*
====================
idStrandSim::GuidePoints
====================
*/
void idStrandSim::GuidePoints( const idStrandHair &hair, int group, const renderEntity_t &ent, std::vector<float> &points ) const {
	const std::vector<idVec3> &world = groups[group].points;
	const idMat3 toEntity = ent.axis.Transpose();
	points.resize( world.size() * 4 );
	for ( size_t i = 0; i < world.size(); i++ ) {
		const idVec3 local = ( world[i] - ent.origin ) * toEntity;
		points[i * 4 + 0] = local.x;
		points[i * 4 + 1] = local.y;
		points[i * 4 + 2] = local.z;
		points[i * 4 + 3] = 0.0f;
	}
}

/*
================================================================================================

	A head in a frame

================================================================================================
*/

/*
====================
R_StrandsOf
====================
*/
static const idStrandHair *R_StrandsOf( const idRenderEntityLocal *def ) {
	const idRenderModelMD5 *model = dynamic_cast<const idRenderModelMD5 *>( def->parms.hModel );
	return model ? model->StrandHair() : NULL;
}

/*
====================
R_Strands_FreeSim
====================
*/
void R_Strands_FreeSim( idRenderEntityLocal *def ) {
	delete def->strandSim;
	def->strandSim = NULL;
}

/*
====================
R_Strands_Update

	Like R_Hair_Update(): the first view of a frame decides for all of them, and it is also the one that moves the hair.
	A head whose strands still swing gets a new snapshot although nothing else about it changed.
====================
*/
bool R_Strands_Update( idRenderEntityLocal *def ) {
	if ( !tr.viewDef || tr.viewDef->isSubview || !def->parms.joints || def->strandFrame == tr.frameCount ) {
		return false;
	}
	def->strandFrame = tr.frameCount;
	const idStrandHair *hair = r_strandHair.GetBool() && VK_Strands_Generation() != 0 ? R_StrandsOf( def ) : NULL;
	bool show = false;
	int level = 0;
	if ( hair ) {
		// from the head, not from the feet the entity stands on
		const strandGroup_t &first = *hair->groups[0];
		const int joint = first.joints[first.centerJoint];
		idVec3 head = def->parms.origin;
		if ( joint < def->parms.numJoints ) {
			head += R_StrandJointPoint( def->parms.joints[joint], first.center ) * def->parms.axis;
		}
		// 1.33: a field of view of 90 degrees, 4:3
		const float zoom = tr.viewDef->projectionMatrix[5] / 1.333f;
		const float distance = ( head - tr.viewDef->renderView.vieworg ).LengthFast() / Max( zoom, 0.01f );
		// a head right at a limit must not flicker
		show = distance < r_strandHairDistance.GetFloat() * ( def->strandsShown ? 1.1f : 1.0f );
		float full = r_strandHairFull.GetFloat();
		for ( level = 0; level < STRAND_MOST_LEVELS && distance > full * ( level < def->strandLevel ? 0.9f : 1.0f ); level++ ) {
			full *= 2.0f;
		}
	}
	bool changed = show != def->strandsShown || ( show && level != def->strandLevel );
	def->strandsShown = show;
	def->strandLevel = level;
	if ( !show ) {
		R_Strands_FreeSim( def );
		return changed;
	}
	if ( !def->strandSim ) {
		def->strandSim = new idStrandSim;
	}
	if ( def->strandSim->Advance( *hair, def->parms, tr.viewDef->renderView.time ) ) {
		changed = true;
	}
	return changed;
}

/*
====================
R_Strands_Show
====================
*/
void R_Strands_Show( const idRenderEntityLocal *def ) {
	strandsShown = def && def->strandsShown && def->strandSim ? def : NULL;
}

/*
====================
R_Strands_Shown
====================
*/
const idRenderEntityLocal *R_Strands_Shown( void ) {
	return strandsShown;
}

/*
====================
R_Strands_Replace
====================
*/
bool R_Strands_Replace( const idStrandHair *hair, const idMaterial *stripShader ) {
	if ( !hair || !strandsShown || !strandsShown->strandSim->IsFor( *hair ) ) {
		return false;
	}
	for ( size_t i = 0; i < hair->groups.size(); i++ ) {
		if ( hair->groups[i]->replaces.FindIndex( stripShader ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
R_Strands_FreePose
====================
*/
void R_Strands_FreePose( srfTriangles_t *tri ) {
	delete tri->strands;
	tri->strands = NULL;
}

/*
====================
R_Strands_AddSurfaces

	A strand surface has nothing a processor could draw, cut or hit: one triangle without area stands in for it, like
	for the blood the graphics card makes, and srfTriangles_t::strands says what the ribbons are made from.
====================
*/
void R_Strands_AddSurfaces( idRenderModelStatic *snapshot, const idStrandHair *hair, const renderEntity_t *ent, int firstId ) {
	if ( !hair ) {
		return;
	}
	const idRenderEntityLocal *def = strandsShown;
	const bool shown = def && def->strandSim->IsFor( *hair );
	for ( size_t g = 0; g < hair->groups.size(); g++ ) {
		const std::shared_ptr<strandGroup_t> &group = hair->groups[g];
		const int id = firstId + (int)g;
		const idMaterial *shader = shown ? R_RemapShaderBySkin( group->shader, ent->customSkin, ent->customShader ) : NULL;
		if ( !shader || !shader->IsStrandHair() || !shader->IsDrawn() ) {
			snapshot->DeleteSurfaceWithId( id );
			continue;
		}
		int surfaceNum;
		modelSurface_t *surf;
		if ( snapshot->FindSurfaceWithId( id, surfaceNum ) ) {
			surf = &snapshot->surfaces[surfaceNum];
		} else {
			idRenderModelOverlay::RemoveOverlaySurfacesFromModel( snapshot );
			surf = &snapshot->surfaces.Alloc();
			surf->geometry = NULL;
			surf->id = id;
		}
		surf->shader = shader;
		srfTriangles_t *tri = surf->geometry;
		if ( !tri || !tri->strands ) {
			if ( tri ) {
				R_FreeStaticTriSurf( tri );
			}
			tri = surf->geometry = R_AllocStaticTriSurf();
			R_AllocStaticTriSurfVerts( tri, 3 );
			R_AllocStaticTriSurfIndexes( tri, 3 );
			tri->numVerts = tri->numIndexes = 3;
			tri->strands = new strandPose_t;
		}
		strandPose_t &pose = *tri->strands;
		pose.group = group;
		pose.frame = tr.frameCount;
		def->strandSim->GuidePoints( *hair, (int)g, *ent, pose.guides );
		pose.joints.resize( group->joints.size() * 12 );
		for ( size_t j = 0; j < group->joints.size(); j++ ) {
			const int joint = Min( group->joints[j], ent->numJoints - 1 );
			memcpy( &pose.joints[j * 12], ent->joints[joint].ToFloatPtr(), 12 * sizeof( float ) );
		}
		// fewer strands farther away, each one standing for the ones left out
		const int most = Min( group->numStrands, r_strandHairMax.GetInteger() );
		pose.numStrands = Max( most >> def->strandLevel, Min( most, 64 ) );
		pose.widthScale = Min( (float)group->numStrands / pose.numStrands, 16.0f );

		tri->bounds.Clear();
		for ( size_t j = 0; j < group->joints.size(); j++ ) {
			const idJointMat &mat = ent->joints[Min( group->joints[j], ent->numJoints - 1 )];
			idBounds box;
			box.FromTransformedBounds( group->jointBounds, mat.ToVec3(), mat.ToMat3() );
			tri->bounds.AddBounds( box );
		}
		const idVec3 middle = tri->bounds.GetCenter();
		for ( int i = 0; i < 3; i++ ) {
			idDrawVert &v = tri->verts[i];
			v.Clear();
			v.xyz = middle;
			v.normal.Set( 0.0f, 0.0f, 1.0f );
			v.tangents[0].Set( 1.0f, 0.0f, 0.0f );
			v.tangents[1].Set( 0.0f, 1.0f, 0.0f );
			v.color[0] = v.color[1] = v.color[2] = v.color[3] = 255;
			tri->indexes[i] = i;
		}
		tri->tangentsCalculated = true;
		snapshot->bounds.AddBounds( tri->bounds );
	}
}
