/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

The rest of this file:
Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).
Gas_ForParticles is adapted from id Software's renderer/Model_prt.cpp.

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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

//
// Front end of the volumetric gas (see vk_gas.cpp): which particle effects become gas, and what they emit.
//
// The game's particle files stay as they are. A stage whose material is smoke, steam, dust or fire is taken over while it
// is near enough: each newborn particle injects a puff of gas at the place, with
// the speed and size that the particle would have had. Mass comes from the sprite's opacity, so the smoke is
// about as thick as the original; how long it stays comes from the particle's life. From then on the
// simulation moves it, so it goes round corners where the sprite went through the wall.
//
// The original quads are drawn too (r_vkGasSprites), because gas alone has none of the detail of id's flame and smoke
// pictures. They are carried by the gas: the GPU follows every particle through it and reports how far it has drifted
// from its scripted path, so the pictures bend, swirl and part together with the volume. The report is two or
// three frames old, which nobody sees in a drift that builds up over many frames.
//
// Sparks, blood, gore, insects, water, glass and energy effects stay sprites. Mirrors and the view weapon too.
//
// Embers rise from fires that burn in place. Never from anything on or near a body, alive or dead, nor from
// the game's smoke emitters (gibs use those): the user doesn't want killed enemies to give off embers.

#include <nvrhi/nvrhi.h>
#include <algorithm>
#include <mutex>

#include "sys/platform.h"
#include "cm/CollisionModel.h"
#include "framework/GameProfile.h"
#include "framework/JobSystem.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/RenderWorld_local.h"

#include "renderer/Vulkan/vk_local.h"
#include "renderer/Vulkan/vk_particles.h"
#include "renderer/Vulkan/vk_gas.h"

idCVar r_vkVolumetricParticles( "r_vkVolumetricParticles", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"smoke, steam, dust and fire as live gas that flows around the level (0 = the original sprites, no cost)" );
static idCVar r_vkQuake4Gas( "r_vkQuake4Gas", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"allow r_vkVolumetricParticles in Quake 4 too" );
idCVar r_vkFireEmbers( "r_vkFireEmbers", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"embers that rise from burning fires (never from bodies): scale of their number, 0 = none", 0.0f, 8.0f );
idCVar r_vkGasSprites( "r_vkGasSprites", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how much of the original smoke and fire pictures is drawn in the volumetric gas, carried by it (0 = gas alone)", 0.0f, 1.0f );
static idCVar r_vkGasPush( "r_vkGasPush", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"how hard the player, monsters and moving things push volumetric gas, 0 = not at all", 0.0f, 4.0f );
static idCVar r_vkGasHalfRate( "r_vkGasHalfRate", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"volumetric gas moves in every second frame, twice as far, and the picture blends in between: about 40% less work for moving it. 0 = in every frame" );
static idCVar r_vkGasDistance( "r_vkGasDistance", "1600", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"particle effects further away than this stay sprites (units)", 128.0f, 2000.0f );

std::atomic<int> vkGasQuality( 0 );
std::atomic<bool> vkGasReady( false );

typedef enum {
	GAS_CLASS_NONE,
	GAS_CLASS_SMOKE,
	GAS_CLASS_FIRE
} gasClass_t;

// an effect stage of the level that was looked at
typedef struct {
	const idRenderModel *	model;
	idVec3					origin;
	int						stillSince;		// msec
	int						lastSeen;		// msec, when it was last in view
	int						lastFrame;		// gasf.turn
	bool					owned;
	bool					wasOwned;		// in the frame before
	bool					filled;			// its living particles were put in when it was taken over
	bool					moved;			// it is on something loose: a thrown barrel, a piece of a body
	float					emberDebt;
	idVec3					gust;			// wind of what moved past, dies down in about a second
} gasStage_t;

typedef struct {
	const renderEntity_t *	ent;
	const idParticleStage *	stage;
	int						stageNum;
	gasClass_t				type;
	int						level;
	float					distance;
	int						blocks;
	uint64_t				key;			// of its particles, see Gas_SpriteKey()
	gasStage_t *			state;
} gasCandidate_t;

typedef struct {
	std::shared_ptr<const idVkGasMesh>	mesh;	// null: nothing solid in it
	int									signature;	// surfaces and indexes: a freed model's address can come back as another one
	int									changes;
} gasModel_t;

typedef struct {
	idVec3		origin;
	int			time;
	idVec3		velocity;
} gasBodyState_t;

typedef struct {
	int			slot;
	uint32_t	id;
	int			lastFrame;
} gasSprite_t;

// the newest drift of the particles, from the back end
static struct vkGasOffsets_s {
	std::mutex				lock;
	std::vector<float>		values;
	bool					fresh;
} gasOffsets;

static struct vkGasFront_s {
	vkGasFrame_t											frames[4];
	vkGasFrame_t *											open;		// takes the game's smoke until the next frame
	int														level;
	int														builtLevel;
	int														lastTime;	// msec
	int														waited;		// msec that the gas hasn't moved by yet
	float													waitedStep;	// the same in seconds, without the excess of slow frames
	int														stepMsec;	// what the effects feed in this frame, 0 = the gas doesn't move
	bool													halfStep;	// this frame ends the last one's step
	int														turn;		// counts these frames: without a 3D view (a menu, loading) the gas stands still
	std::shared_ptr<const idVkGasMesh>						world;
	std::unordered_map<const idRenderModel *, gasModel_t>	models;
	std::unordered_map<uint64_t, gasStage_t>				stages;
	std::unordered_map<int, gasBodyState_t>					bodies;
	std::unordered_map<const idParticleStage *, gasClass_t>	classes;
	std::vector<gasCandidate_t>								candidates;
	std::vector<idBounds>									bodyBounds;
	std::unordered_map<uint64_t, gasSprite_t>				sprites;
	std::vector<int>										freeSprites;
	uint32_t												nextSprite;
	std::vector<float>										offsets;
	std::unordered_set<uint64_t>							fillBlocks;	// that this frame's newly seen effects need
	idRandom2												random;
} gasf;

/*
================================================================================================

	Which stages are gas

================================================================================================
*/

/*
====================
Gas_HasWord
====================
*/
static bool Gas_HasWord( const char *name, const char *const *words ) {
	for ( int i = 0; words[i]; i++ ) {
		if ( idStr::FindText( name, words[i], false ) >= 0 ) {
			return true;
		}
	}
	return false;
}

/*
====================
Gas_Classify
====================
*/
static gasClass_t Gas_Classify( const idParticleStage *stage ) {
	static const char *const never[] = { "spark", "blood", "gore", "ember", "bug", "moth", "fly", "water", "drop", "splash",
		"glass", "plasma", "bfg", "laser", "electric", "lightning", "beam", "blue", "green", "soul", "teleport", "shell", "maggot",
		"debris", "chunk", "ring", "shock", "heat", "flare", "glow", "decal", "scorch", "tracer", "bubble", NULL };
	static const char *const smoke[] = { "smoke", "steam", "dust", "vapor", "vapour", "mist", "fog", "cloud", "barrelpoof",
		"puff", NULL };
	static const char *const fire[] = { "fire", "flame", "boomboom", "explo", "burn", NULL };
	if ( !stage->material || stage->material->TestMaterialFlag( MF_DEFAULTED ) || stage->particleLife <= 0.0f || stage->totalParticles <= 0 ) {
		return GAS_CLASS_NONE;
	}
	idStr name = stage->material->GetName();
	name.StripPath();	// "textures/particles/..." says nothing
	if ( Gas_HasWord( name, never ) ) {
		return GAS_CLASS_NONE;
	}
	const gasClass_t type = Gas_HasWord( name, smoke ) ? GAS_CLASS_SMOKE : Gas_HasWord( name, fire ) ? GAS_CLASS_FIRE : GAS_CLASS_NONE;
	if ( type == GAS_CLASS_FIRE && stage->orientation != POR_VIEW && stage->orientation != POR_AIMED ) {
		return GAS_CLASS_NONE;		// a flat picture on the floor
	}
	return type;
}

/*
====================
Gas_Class
====================
*/
static gasClass_t Gas_Class( const idParticleStage *stage ) {
	auto it = gasf.classes.find( stage );
	if ( it != gasf.classes.end() ) {
		return it->second;
	}
	const gasClass_t type = Gas_Classify( stage );
	gasf.classes[stage] = type;
	return type;
}

/*
====================
Gas_IsFlat

	Smoke pictures that lie flat along a wall, floor or ceiling were the artists' way to have smoke crawl over it. The gas
	does that for real, and the pictures would only show as a sliding texture
====================
*/
static bool Gas_IsFlat( const idParticleStage *stage ) {
	return stage->orientation != POR_VIEW && stage->orientation != POR_AIMED;
}

/*
====================
Gas_PictureShare

	How much of a stage's original pictures is drawn. Smoke is mostly the gas itself; fire needs their detail
====================
*/
static float Gas_PictureShare( const idParticleStage *stage, gasClass_t type ) {
	return Gas_IsFlat( stage ) ? 0.0f : r_vkGasSprites.GetFloat() * ( type == GAS_CLASS_SMOKE ? 0.5f : 1.0f );
}

/*
====================
Gas_IsAdditive
====================
*/
static bool Gas_IsAdditive( const idMaterial *material ) {
	for ( int i = 0; i < material->GetNumStages(); i++ ) {
		const shaderStage_t *s = material->GetStage( i );
		if ( s->lighting == SL_AMBIENT ) {
			return ( s->drawStateBits & GLS_DSTBLEND_BITS ) == GLS_DSTBLEND_ONE;
		}
	}
	return false;
}

/*
====================
Gas_ListStages_f

	Lists every particle stage with what becomes of it, for judging the word lists above
====================
*/
static void Gas_ListStages_f( const idCmdArgs &args ) {
	static const char *const names[] = { "sprite", "smoke", "fire" };
	int counts[3] = { 0, 0, 0 };
	for ( int i = 0; i < declManager->GetNumDecls( DECL_PARTICLE ); i++ ) {
		const idDeclParticle *decl = static_cast<const idDeclParticle *>( declManager->DeclByIndex( DECL_PARTICLE, i, true ) );
		for ( int j = 0; j < decl->stages.Num(); j++ ) {
			const gasClass_t type = Gas_Classify( decl->stages[j] );
			counts[type]++;
			common->Printf( "%-7s %s %d  %s\n", names[type], decl->GetName(), j, decl->stages[j]->material ? decl->stages[j]->material->GetName() : "-" );
		}
	}
	common->Printf( "%d smoke, %d fire, %d stay sprites\n", counts[GAS_CLASS_SMOKE], counts[GAS_CLASS_FIRE], counts[GAS_CLASS_NONE] );
}

/*
====================
VK_Gas_InitCommands
====================
*/
void VK_Gas_InitCommands( void ) {
	cmdSystem->AddCommand( "vkGasListStages", Gas_ListStages_f, CMD_FL_RENDERER, "lists which particle stages become volumetric gas" );
}

/*
====================
VK_Gas_Wanted
====================
*/
bool VK_Gas_Wanted( void ) {
	return r_vkVolumetricParticles.GetBool() && !r_skipParticles.GetBool() && ( !Com_IsQuake4() || r_vkQuake4Gas.GetBool() );
}

/*
================================================================================================

	What the gas collides with

================================================================================================
*/

/*
====================
idVkGasMesh::Finish
====================
*/
void idVkGasMesh::Finish( void ) {
	bounds.Clear();
	std::vector<std::pair<uint64_t, uint32_t>> all;
	const uint32_t count = (uint32_t)( verts.size() / 3 );
	all.reserve( count * 2 );
	for ( uint32_t t = 0; t < count; t++ ) {
		const idVec3 *v = &verts[t * 3];
		idBounds b;
		b.Clear();
		for ( int i = 0; i < 3; i++ ) {
			b.AddPoint( v[i] );
		}
		bounds.AddBounds( b );
		b.ExpandSelf( 4.0f );	// a face of a cell in here may belong to a cell center next door
		idVec3 n = ( v[2] - v[0] ).Cross( v[1] - v[0] );
		const bool flat = n.Normalize() > 0.0f;
		const float reach = 4.0f + 0.5f * CELL * ( idMath::Fabs( n.x ) + idMath::Fabs( n.y ) + idMath::Fabs( n.z ) );
		int lo[3], hi[3];
		for ( int a = 0; a < 3; a++ ) {
			lo[a] = (int)idMath::Floor( b[0][a] / CELL );
			hi[a] = (int)idMath::Floor( b[1][a] / CELL );
		}
		for ( int z = lo[2]; z <= hi[2]; z++ ) {
			for ( int y = lo[1]; y <= hi[1]; y++ ) {
				for ( int x = lo[0]; x <= hi[0]; x++ ) {
					const idVec3 center( ( x + 0.5f ) * CELL, ( y + 0.5f ) * CELL, ( z + 0.5f ) * CELL );
					if ( flat && idMath::Fabs( ( center - v[0] ) * n ) > reach ) {
						continue;
					}
					all.push_back( std::make_pair( Key( x, y, z ), t ) );
				}
			}
		}
	}
	std::sort( all.begin(), all.end() );
	lists.resize( all.size() );
	for ( size_t i = 0; i < all.size(); ) {
		size_t j = i;
		while ( j < all.size() && all[j].first == all[i].first ) {
			lists[j] = all[j].second;
			j++;
		}
		cells[all[i].first] = std::make_pair( (uint32_t)i, (uint32_t)( j - i ) );
		i = j;
	}
}

/*
====================
idVkGasMesh::Blocks
====================
*/
bool idVkGasMesh::Blocks( const idVec3 &from, const idVec3 &to ) const {
	const idVec3 d = to - from;
	const float length = d.Length();
	const int steps = (int)( length / ( CELL * 0.25f ) ) + 1;
	uint64_t last = ~0ull;
	for ( int i = 0; i <= steps; i++ ) {
		const idVec3 p = from + d * ( (float)i / steps );
		const uint64_t key = Key( (int)idMath::Floor( p.x / CELL ), (int)idMath::Floor( p.y / CELL ), (int)idMath::Floor( p.z / CELL ) );
		if ( key == last ) {
			continue;
		}
		last = key;
		auto it = cells.find( key );
		if ( it == cells.end() ) {
			continue;
		}
		for ( uint32_t k = 0; k < it->second.second; k++ ) {
			const idVec3 *v = &verts[lists[it->second.first + k] * 3];
			const idVec3 e1 = v[1] - v[0], e2 = v[2] - v[0];
			const idVec3 h = d.Cross( e2 );
			const float det = e1 * h;
			if ( idMath::Fabs( det ) < 1e-6f ) {
				continue;
			}
			const idVec3 s = from - v[0];
			const float u = ( s * h ) / det;
			const idVec3 q = s.Cross( e1 );
			const float w = ( d * q ) / det;
			const float t = ( e2 * q ) / det;
			// effects often start a little inside the wall or floor they sit on
			if ( u >= 0.0f && w >= 0.0f && u + w <= 1.0f && t <= 1.0f && t * length > 6.0f ) {
				return true;
			}
		}
	}
	return false;
}

/*
====================
Gas_IsWall

	Gas goes through grates and fences, and through what the player goes through
====================
*/
static bool Gas_IsWall( const idMaterial *material ) {
	return material && ( material->GetContentFlags() & CONTENTS_SOLID ) && material->Coverage() != MC_PERFORATED;
}

/*
====================
Gas_AddRenderModel

	Adds the solid triangles of a render model. Like the collision models, a model with an invisible collision surface is
	only as solid as that surface, which also keeps models of half a million triangles out of this
====================
*/
static void Gas_AddRenderModel( const idRenderModel *model, std::vector<idVec3> &verts ) {
	const int MAX_TRIANGLES = 60000;
	bool collision = false;
	int triangles = 0;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *s = model->Surface( i );
		if ( s->geometry && Gas_IsWall( s->shader ) ) {
			collision |= !s->shader->IsDrawn();
			triangles += s->geometry->numIndexes / 3;
		}
	}
	if ( !collision && triangles > MAX_TRIANGLES ) {
		return;
	}
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const modelSurface_t *s = model->Surface( i );
		const srfTriangles_t *tri = s->geometry;
		if ( !tri || !tri->verts || !tri->indexes || !Gas_IsWall( s->shader ) || ( collision && s->shader->IsDrawn() ) ) {
			continue;
		}
		for ( int j = 0; j < tri->numIndexes; j++ ) {
			verts.push_back( tri->verts[tri->indexes[j]].xyz );
		}
	}
}

/*
====================
Gas_WorldMesh
====================
*/
static std::shared_ptr<const idVkGasMesh> Gas_WorldMesh( const idRenderWorldLocal *world ) {
	std::shared_ptr<idVkGasMesh> mesh = std::make_shared<idVkGasMesh>();
	// the collision world: simple, and the same whatever the walls are dressed up with
	int numPoints = 0;
	const int count = collisionModelManager->GetModelTriangles( 0, CONTENTS_SOLID, numPoints, NULL, 0, NULL, NULL, 0 );
	if ( count > 0 && numPoints > 0 ) {
		std::vector<float> points( numPoints * 3 );
		std::vector<int> indexes( count * 3 );
		std::vector<const idMaterial *> materials( count );
		const int maxPoints = numPoints;
		const int got = Min( count, collisionModelManager->GetModelTriangles( 0, CONTENTS_SOLID, numPoints, points.data(), maxPoints,
			indexes.data(), materials.data(), count ) );
		mesh->verts.reserve( got * 3 );
		for ( int i = 0; i < got; i++ ) {
			if ( materials[i] && materials[i]->Coverage() == MC_PERFORATED ) {
				continue;
			}
			for ( int j = 0; j < 3; j++ ) {
				const float *p = &points[indexes[i * 3 + j] * 3];
				mesh->verts.push_back( idVec3( p[0], p[1], p[2] ) );
			}
		}
	} else {
		for ( int i = 0; i < world->localModels.Num(); i++ ) {
			if ( !idStr::Icmpn( world->localModels[i]->Name(), "_area", 5 ) ) {
				Gas_AddRenderModel( world->localModels[i], mesh->verts );
			}
		}
	}
	mesh->Finish();
	return mesh;
}

/*
====================
Gas_ModelMesh
====================
*/
static const std::shared_ptr<const idVkGasMesh> &Gas_ModelMesh( const idRenderModel *model ) {
	gasModel_t &m = gasf.models[model];
	int signature = model->NumSurfaces() + 1;
	for ( int i = 0; i < model->NumSurfaces(); i++ ) {
		const srfTriangles_t *tri = model->Surface( i )->geometry;
		signature = signature * 31 + ( tri ? tri->numIndexes : 0 );
	}
	if ( m.signature != signature && m.changes < 4 ) {
		m.signature = signature;
		m.changes++;
		m.mesh.reset();
		std::vector<idVec3> verts;
		// one that keeps changing (fluid, torn flesh) is nothing for smoke to lean on, and would cost time every frame
		if ( m.changes < 4 ) {
			Gas_AddRenderModel( model, verts );
		}
		if ( !verts.empty() ) {
			std::shared_ptr<idVkGasMesh> mesh = std::make_shared<idVkGasMesh>();
			mesh->verts.swap( verts );
			mesh->Finish();
			m.mesh = mesh;
		}
	}
	return m.mesh;
}

/*
================================================================================================

	Puffs

================================================================================================
*/

/*
====================
Gas_BirthTime
====================
*/
static float Gas_BirthTime( const idParticleStage *stage ) {
	return idMath::ClampFloat( 0.03f, 0.2f, stage->particleLife * 0.25f );
}

static const float GAS_MAX_RADIUS = 96.0f;	// of a puff

/*
====================
Gas_Puff

	The puff of one particle for this frame. g is at the particle's current age; all: the effect was just taken over, so
	the particle is put in whole, where it is now
====================
*/
static void Gas_Puff( const idParticleStage *stage, const particleGen_t &g, const renderEntity_t *ent, bool gameSmoke, gasClass_t type,
	int level, float dt, bool all ) {
	vkGasFrame_t &f = *gasf.open;
	if ( (int)f.puffs.size() >= VK_GAS_MAX_PUFFS ) {
		return;
	}
	const float life = stage->particleLife;
	const float birth = Gas_BirthTime( stage );
	float at, share;
	if ( all ) {
		at = g.age;
		share = idMath::Exp( -2.3f * at / life );
	} else {
		const float t0 = Max( 0.0f, g.age - dt ), t1 = Min( birth, g.age );
		if ( t1 <= t0 ) {
			return;
		}
		at = 0.5f * ( t0 + t1 );
		share = ( t1 - t0 ) / birth;
	}
	// the path the sprite would have taken, at two moments
	const float h = 0.02f;
	idVec3 p[2];
	for ( int i = 0; i < 2; i++ ) {
		particleGen_t c = g;
		c.random = g.originalRandom;
		c.age = Min( at + i * h, life * 0.999f );
		c.frac = c.age / life;
		stage->ParticleOrigin( &c, p[i] );
		if ( !gameSmoke ) {
			p[i] = ent->origin + p[i] * ent->axis;
		}
	}
	const idVec3 velocity = ( p[1] - p[0] ) * ( 1.0f / h );
	// the sprites went through walls: what is behind one stays out
	if ( !gameSmoke && gasf.world->Blocks( ent->origin, p[0] ) ) {
		return;
	}
	if ( all ) {
		for ( const vkGasMover_t &m : f.movers ) {
			const idMat3 inverse = m.axis.Transpose();
			if ( m.bounds.LineIntersection( ent->origin, p[0] )
				&& m.mesh->Blocks( ( ent->origin - m.origin ) * inverse, ( p[0] - m.origin ) * inverse ) ) {
				return;
			}
		}
	}

	idRandom unused( 0 );
	const float cell = VK_Gas_CellSize( level );
	const float middle = Max( 0.5f, idMath::Fabs( stage->size.Eval( 0.5f, unused ) ) );
	float radius = idMath::ClampFloat( cell * 1.5f, GAS_MAX_RADIUS, idMath::Fabs( stage->size.Eval( Min( at / life, 1.0f ), unused ) ) );

	idVec4 color = stage->color;
	if ( stage->entityColor ) {
		color.Set( ent->shaderParms[0], ent->shaderParms[1], ent->shaderParms[2], ent->shaderParms[3] );
	}
	const float bright = Max( color.x, Max( color.y, color.z ) );

	vkGasPuff_t puff;
	memset( &puff, 0, sizeof( puff ) );
	for ( int i = 0; i < 3; i++ ) {
		puff.place[i] = p[0][i];
		puff.velocity[i] = idMath::ClampFloat( -1500.0f, 1500.0f, velocity[i] );
	}
	puff.place[3] = radius;
	puff.velocity[3] = all ? 1.0f : 1.0f - idMath::Exp( -dt * 25.0f );
	puff.heat[1] = 2.3f / life;		// a tenth is left at the end of the sprite's life
	// ParticleOrigin() adds gravity * age^2; negative gravity floats up
	puff.heat[2] = idMath::ClampFloat( -200.0f, 200.0f, -2.0f * stage->gravity );
	if ( type == GAS_CLASS_FIRE ) {
		const float fill = Min( 1.0f, middle * middle * middle / ( radius * radius * radius ) );
		puff.heat[0] = share * 2.5f * Max( fill, 0.6f ) * Min( 1.0f, bright );
		// a burning fire is fed all the time and has to reach as high as its sprites did; a fireball is hot all through and
		// has to be gone when they were
		puff.heat[1] = ( stage->cycles == 0.0f ? 0.8f : 2.0f ) / life;
		puff.heat[2] = 0.0f;		// its heat lifts it
	} else {
		const bool additive = Gas_IsAdditive( stage->material );
		// optical depth of the sprite: the pictures cover about half of what the color says
		const float opacity = idMath::ClampFloat( 0.0f, 0.95f, ( additive ? bright : color.w ) * 0.5f );
		// the original pictures carry a part of the smoke when they are drawn too
		float mass = -idMath::Log( 1.0f - opacity ) * idMath::PI * middle * middle * 0.6f * ( 1.0f - 0.5f * Gas_PictureShare( stage, type ) );
		// pictures larger than the largest puff overlap far beyond it: all of their smoke in it would be a wall instead of a veil
		mass *= Min( 1.0f, GAS_MAX_RADIUS / middle );
		// the sprites start small and grow; all of their smoke in the starting size would be a black lump at the nozzle
		radius = Min( GAS_MAX_RADIUS, Max( radius, idMath::Pow( mass / ( 0.957f * 0.1f ), 1.0f / 3.0f ) ) );
		puff.place[3] = radius;
		const float extinction = mass * share / ( 0.957f * radius * radius * radius );
		const bool dark = idStr::FindText( stage->material->GetName(), "black", false ) >= 0;
		for ( int i = 0; i < 3; i++ ) {
			const float tint = additive ? color[i] / Max( bright, 0.01f ) : color[i];
			puff.density[i] = extinction * idMath::ClampFloat( 0.03f, 0.9f, tint * ( dark ? 0.12f : 0.75f ) );
		}
		puff.density[3] = extinction;
		if ( extinction <= 0.0f ) {
			return;
		}
	}
	f.puffs.push_back( puff );
	f.puffLevels.push_back( (uint8_t)level );
}

/*
================================================================================================

	The original pictures, carried by the gas

================================================================================================
*/

/*
====================
VK_Gas_SetSpriteOffsets
====================
*/
void VK_Gas_SetSpriteOffsets( const float *offsets ) {
	std::lock_guard<std::mutex> guard( gasOffsets.lock );
	gasOffsets.values.assign( offsets, offsets + VK_GAS_MAX_SPRITES * 4 );
	gasOffsets.fresh = true;
}

/*
====================
Gas_SpriteKey
====================
*/
static uint64_t Gas_SpriteKey( uint64_t stageKey, int index, int cycle ) {
	return ( stageKey << 36 ) | ( (uint64_t)( index & 4095 ) << 24 ) | (uint64_t)( cycle & 0xffffff );
}

/*
====================
Gas_BeginSprites
====================
*/
static void Gas_BeginSprites( void ) {
	if ( gasf.nextSprite == 0 ) {
		gasf.nextSprite = 1;
		for ( int i = VK_GAS_MAX_SPRITES - 1; i >= 0; i-- ) {
			gasf.freeSprites.push_back( i );
		}
	}
	for ( auto it = gasf.sprites.begin(); it != gasf.sprites.end(); ) {
		if ( it->second.lastFrame < tr.frameCount - 2 ) {
			gasf.freeSprites.push_back( it->second.slot );
			it = gasf.sprites.erase( it );
		} else {
			++it;
		}
	}
	std::lock_guard<std::mutex> guard( gasOffsets.lock );
	if ( gasOffsets.fresh ) {
		gasOffsets.fresh = false;
		gasf.offsets.swap( gasOffsets.values );
	}
}

/*
====================
Gas_TrackSprite

	Has the GPU follow a particle through the gas. origin and velocity are the script's, in the world
====================
*/
static void Gas_TrackSprite( uint64_t key, const idVec3 &origin, const idVec3 &velocity ) {
	auto it = gasf.sprites.find( key );
	if ( it == gasf.sprites.end() ) {
		if ( gasf.freeSprites.empty() ) {
			return;		// it stays on its scripted path
		}
		gasSprite_t n;
		n.slot = gasf.freeSprites.back();
		n.id = gasf.nextSprite++;
		if ( gasf.nextSprite >= 0x7f000000u ) {
			gasf.nextSprite = 1;	// ids travel as the bits of a float and must not become a NaN
		}
		gasf.freeSprites.pop_back();
		it = gasf.sprites.emplace( key, n ).first;
	}
	it->second.lastFrame = tr.frameCount;
	vkGasSprite_t s;
	for ( int i = 0; i < 3; i++ ) {
		s.place[i] = origin[i];
		s.velocity[i] = velocity[i];
	}
	s.id = it->second.id;
	s.slot = (uint32_t)it->second.slot;
	gasf.open->sprites.push_back( s );
}

/*
====================
Gas_MoveSprite

	Moves a finished particle by its drift and thins smoke that the volume shows as well. axis: of the space of the
	vertexes, NULL = the world
====================
*/
static void Gas_MoveSprite( uint64_t key, const idParticleStage *stage, const idMat3 *axis, idDrawVert *verts, int numVerts ) {
	auto it = gasf.sprites.find( key );
	if ( it != gasf.sprites.end() && !gasf.offsets.empty() ) {
		const float *o = &gasf.offsets[it->second.slot * 4];
		uint32_t id;
		memcpy( &id, &o[3], sizeof( id ) );
		if ( id == it->second.id ) {	// else the report is about the slot's last particle
			idVec3 offset( o[0], o[1], o[2] );
			if ( axis ) {
				offset = offset * axis->Transpose();
			}
			for ( int i = 0; i < numVerts; i++ ) {
				verts[i].xyz += offset;
			}
		}
	}
	// towards the faded out color, which is right for every way of blending
	const float share = Gas_PictureShare( stage, Gas_Class( stage ) );
	if ( share < 1.0f ) {
		for ( int i = 0; i < numVerts; i++ ) {
			for ( int j = 0; j < 4; j++ ) {
				const float faded = idMath::ClampFloat( 0.0f, 1.0f, stage->fadeColor[j] ) * 255.0f;
				verts[i].color[j] = (byte)idMath::ClampInt( 0, 255, idMath::Ftoi( faded + ( verts[i].color[j] - faded ) * share + 0.5f ) );
			}
		}
	}
}

/*
====================
Gas_ScriptedPath

	Where the script has a particle, and how fast it goes there
====================
*/
static void Gas_ScriptedPath( const idParticleStage *stage, const particleGen_t &g, float at, const renderEntity_t *ent, idVec3 &origin, idVec3 &velocity ) {
	const float h = 0.02f;
	idVec3 p[2];
	for ( int i = 0; i < 2; i++ ) {
		particleGen_t c = g;
		c.random = g.originalRandom;
		c.age = Min( at, stage->particleLife * 0.97f ) + i * h;
		c.frac = c.age / stage->particleLife;
		stage->ParticleOrigin( &c, p[i] );
		if ( ent ) {
			p[i] = ent->origin + p[i] * ent->axis;
		}
	}
	origin = p[0];
	velocity = ( p[1] - p[0] ) * ( 1.0f / h );
}

/*
====================
Gas_ForParticles

	The live particles of a stage, as idRenderModelPrt::InstantiateDynamicModel goes through them
====================
*/
template<typename F>
static void Gas_ForParticles( const idParticleStage *stage, const renderEntity_t *ent, const renderView_t *view, F func ) {
	const int stageAge = (int)( view->time + ent->shaderParms[SHADERPARM_TIMEOFFSET] * 1000 - stage->timeOffset * 1000 );
	const int stageCycle = stageAge / stage->cycleMsec;
	idRandom random, random2;
	const int diversity = (int)( ent->shaderParms[SHADERPARM_DIVERSITY] * idRandom::MAX_RAND );
	random.SetSeed( ( ( stageCycle << 10 ) & idRandom::MAX_RAND ) ^ diversity );
	random2.SetSeed( ( ( ( stageCycle - 1 ) << 10 ) & idRandom::MAX_RAND ) ^ diversity );
	particleGen_t g;
	g.renderEnt = ent;
	g.renderView = view;
	g.origin.Zero();
	g.axis.Identity();
	g.animationFrameFrac = 0.0f;
	for ( int index = 0; index < stage->totalParticles; index++ ) {
		g.index = index;
		random.RandomInt();
		random2.RandomInt();
		const int particleAge = stageAge - (int)( stage->particleLife * 1000 * stage->spawnBunching * index / stage->totalParticles );
		const int cycle = particleAge / stage->cycleMsec;
		if ( particleAge < 0 || ( stage->cycles && cycle >= stage->cycles ) ) {
			continue;
		}
		const int inCycle = particleAge - cycle * stage->cycleMsec;
		if ( ent->shaderParms[SHADERPARM_PARTICLE_STOPTIME] && view->time - inCycle >= ent->shaderParms[SHADERPARM_PARTICLE_STOPTIME] * 1000 ) {
			continue;
		}
		g.frac = (float)inCycle / ( stage->particleLife * 1000 );
		if ( g.frac > 1.0f ) {
			continue;
		}
		g.random = cycle == stageCycle ? random : random2;
		g.originalRandom = g.random;
		g.age = g.frac * stage->particleLife;
		func( g, cycle );
	}
}

/*
====================
Gas_Blast

	The pressure wave of an explosion, in its first tenth of a second
====================
*/
static void Gas_Blast( const idParticleStage *stage, const renderEntity_t *ent, const renderView_t *view, int level ) {
	const idRandom unused( 0 );
	const float size = Max( idMath::Fabs( stage->size.from ), idMath::Fabs( stage->size.to ) );
	if ( stage->cycles <= 0.0f || stage->cycles > 1.01f || size < 20.0f ) {
		return;
	}
	const float age = view->time * 0.001f + ent->shaderParms[SHADERPARM_TIMEOFFSET] - stage->timeOffset;
	if ( age < 0.0f || age > 0.1f ) {
		return;
	}
	vkGasPuff_t puff;
	memset( &puff, 0, sizeof( puff ) );
	const idVec3 at = ent->origin + stage->offset * ent->axis;
	for ( int i = 0; i < 3; i++ ) {
		puff.place[i] = at[i];
	}
	puff.place[3] = idMath::ClampFloat( 12.0f, 48.0f, size * 0.6f );
	puff.heat[3] = 90.0f * ( 1.0f - age * 10.0f );
	gasf.open->puffs.push_back( puff );
	gasf.open->puffLevels.push_back( (uint8_t)level );
	if ( level == 1 ) {
		// the smoke around it is in the other grid
		puff.place[3] = Max( puff.place[3], 16.0f );
		gasf.open->puffs.push_back( puff );
		gasf.open->puffLevels.push_back( 0 );
	}
}

/*
====================
Gas_NearBody
====================
*/
static bool Gas_NearBody( const idVec3 &p ) {
	for ( const idBounds &b : gasf.bodyBounds ) {
		if ( b.ContainsPoint( p ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
Gas_FillFits

	A newly seen effect puts all its living smoke in at once. Only a limited number of blocks is made per frame, and what
	lies in a refused block is lost: the smoke would end at a flat, straight edge until it has flowed on. So the
	effects that come into view together take turns, nearest first. false: this one waits for the next frame
====================
*/
static bool Gas_FillFits( size_t firstPuff ) {
	const vkGasFrame_t &f = *gasf.open;
	const size_t before = gasf.fillBlocks.size();
	std::vector<uint64_t> added;
	for ( size_t i = firstPuff; i < f.puffs.size(); i++ ) {
		const vkGasPuff_t &p = f.puffs[i];
		const float size = VK_Gas_CellSize( f.puffLevels[i] ) * VK_GAS_BLOCK;
		int lo[3], hi[3];
		for ( int a = 0; a < 3; a++ ) {
			lo[a] = (int)idMath::Floor( ( p.place[a] - p.place[3] ) / size );
			hi[a] = (int)idMath::Floor( ( p.place[a] + p.place[3] ) / size );
		}
		for ( int z = lo[2]; z <= hi[2]; z++ ) {
			for ( int y = lo[1]; y <= hi[1]; y++ ) {
				for ( int x = lo[0]; x <= hi[0]; x++ ) {
					const uint64_t key = ( (uint64_t)f.puffLevels[i] << 63 ) | idVkGasMesh::Key( x, y, z );
					if ( gasf.fillBlocks.insert( key ).second ) {
						added.push_back( key );
					}
				}
			}
		}
	}
	if ( before > 0 && gasf.fillBlocks.size() > (size_t)VK_GAS_FILL_PER_FRAME ) {
		for ( uint64_t key : added ) {
			gasf.fillBlocks.erase( key );
		}
		return false;
	}
	return true;
}

/*
====================
Gas_UpdateGust

	The wind that a passing body leaves at an effect. A fire or a steam pipe makes new gas all the time, which would cover up
	at once what the body did to the old: the new gas starts with this wind, so the flame leans over and recovers slowly
====================
*/
static void Gas_UpdateGust( const gasCandidate_t &c, float dt ) {
	idVec3 &gust = c.state->gust;
	gust *= idMath::Exp( -dt * 1.6f );
	const idVec3 at = c.ent->origin + c.stage->offset * c.ent->axis;
	const float half = 0.5f * idMath::ClampFloat( 8.0f, 160.0f, c.stage->bounds[1][2] - c.stage->bounds[0][2] );
	for ( const vkGasBody_t &b : gasf.open->bodies ) {
		const idVec3 velocity( b.velocity[0], b.velocity[1], b.velocity[2] );
		const float speed = velocity.LengthFast();
		// a fire that is carried by the body itself goes with it as it is
		if ( speed < 20.0f || ( c.state->moved && b.extents[3] == 0.0f ) ) {
			continue;
		}
		const float x = ( at.x - b.center[0] ) / b.extents[0], y = ( at.y - b.center[1] ) / b.extents[1];
		const float z = Max( 0.0f, idMath::Fabs( at.z + half - b.center[2] ) - half ) / b.extents[2];
		const float closeness = idMath::ClampFloat( 0.0f, 1.0f, ( 3.5f - idMath::Sqrt( x * x + y * y + z * z ) ) / 2.0f );
		if ( closeness * speed > gust.LengthFast() ) {
			gust += ( velocity * closeness - gust ) * ( 1.0f - idMath::Exp( -dt * 14.0f ) );
		}
	}
}

/*
====================
Gas_Emit
====================
*/
static void Gas_Emit( const gasCandidate_t &c, const renderView_t *view, float dt ) {
	Gas_UpdateGust( c, dt );
	const bool all = !c.state->wasOwned || !c.state->filled;
	// a frame without a step (paused, first frame, more frames than game steps) loses its puffs. What is filled stays
	// filled: its gas only stands still, and filling it again would double the smoke
	c.state->filled = !all || dt > 0.0f;
	const int births = (int)gasf.open->puffs.size();
	Gas_ForParticles( c.stage, c.ent, view, [&]( const particleGen_t &g, int cycle ) {
		Gas_Puff( c.stage, g, c.ent, false, c.type, c.level, dt, all );
		if ( Gas_PictureShare( c.stage, c.type ) > 0.0f ) {
			idVec3 origin, velocity;
			Gas_ScriptedPath( c.stage, g, g.age, c.ent, origin, velocity );
			Gas_TrackSprite( Gas_SpriteKey( c.key, g.index, cycle ), origin, velocity );
		}
	} );
	for ( size_t i = births; i < gasf.open->puffs.size(); i++ ) {
		for ( int a = 0; a < 3; a++ ) {
			gasf.open->puffs[i].velocity[a] += c.state->gust[a];
		}
	}
	if ( all && dt > 0.0f && !Gas_FillFits( births ) ) {
		gasf.open->puffs.resize( births );
		gasf.open->puffLevels.resize( births );
		c.state->filled = false;
		return;
	}
	if ( c.type != GAS_CLASS_FIRE ) {
		return;
	}
	if ( c.level == 1 ) {
		// the fire's draft carries the smoke above it, which lives in the coarse grid
		const size_t end = gasf.open->puffs.size();
		if ( (int)end > births && (int)end < VK_GAS_MAX_PUFFS ) {
			vkGasPuff_t draft = gasf.open->puffs[births];
			memset( draft.density, 0, sizeof( draft.density ) );
			draft.place[3] = Max( draft.place[3], VK_Gas_CellSize( 0 ) * 1.5f );
			draft.velocity[2] += 60.0f;
			draft.velocity[3] *= 0.5f;
			memset( draft.heat, 0, sizeof( draft.heat ) );
			gasf.open->puffs.push_back( draft );
			gasf.open->puffLevels.push_back( 0 );
		}
	}
	Gas_Blast( c.stage, c.ent, view, c.level );

	// embers: only from a fire that has burned in one place from the start, for two seconds, and away from every body.
	// Killed enemies and their pieces never give off embers (the user's rule), and those are never still from the start
	const float amount = r_vkFireEmbers.GetFloat();
	if ( amount <= 0.0f || dt <= 0.0f || c.stage->cycles != 0.0f || c.distance > 900.0f || c.state->moved || view->time - c.state->stillSince < 2000
		|| Gas_NearBody( c.ent->origin ) || (int)gasf.open->puffs.size() <= births || (int)gasf.open->embers.size() >= 64 ) {
		return;
	}
	const vkGasPuff_t &source = gasf.open->puffs[births];
	const float size = source.place[3];
	c.state->emberDebt = Min( 4.0f, c.state->emberDebt + dt * amount * idMath::ClampFloat( 4.0f, 24.0f, size * 0.8f ) );
	while ( c.state->emberDebt >= 1.0f ) {
		c.state->emberDebt -= 1.0f;
		vkGasEmber_t e;
		for ( int i = 0; i < 3; i++ ) {
			e.place[i] = source.place[i] + gasf.random.CRandomFloat() * size * 0.6f;
			e.velocity[i] = source.velocity[i] * 0.5f + gasf.random.CRandomFloat() * 45.0f;	// some leave the flame, or its light hides them
		}
		e.place[2] += size * 0.5f;
		e.velocity[2] += 60.0f;
		e.place[3] = 0.0f;
		e.velocity[3] = 1.6f + 2.4f * gasf.random.RandomFloat();
		gasf.open->embers.push_back( e );
	}
}

/*
================================================================================================

	The frame

================================================================================================
*/

/*
====================
VK_Gas_Frame
====================
*/
const vkGasFrame_t *VK_Gas_Frame( int frameCount ) {
	const vkGasFrame_t &f = gasf.frames[frameCount & 3];
	return f.active && f.frameCount == frameCount ? &f : NULL;
}

/*
====================
VK_Gas_LevelChanged

	A map is about to be loaded: models may go away
====================
*/
void VK_Gas_LevelChanged( void ) {
	gasf.level++;
	gasf.world.reset();
	gasf.models.clear();
	gasf.stages.clear();
	gasf.bodies.clear();
	gasf.classes.clear();
	for ( const auto &sprite : gasf.sprites ) {
		gasf.freeSprites.push_back( sprite.second.slot );
	}
	gasf.sprites.clear();
	gasf.open = NULL;
}

static const float GAS_SOLIDS_REACH = 2100.0f + 1024.0f;

typedef struct {
	const idRenderWorldLocal *	world;
	idVec3						eye;
	std::vector<byte>			nearby;		// of each entityDef
} gasNearby_t;

/*
====================
Gas_FindNearbyJob

	Nearly all of a level's entities are out of reach, and only finding that out was most of the work
====================
*/
static void Gas_FindNearbyJob( void *data, int begin, int end ) {
	gasNearby_t &search = *(gasNearby_t *)data;
	for ( int i = begin; i < end; i++ ) {
		const idRenderEntityLocal *def = search.world->entityDefs[i];
		search.nearby[i] = def && def->parms.hModel && !def->parms.weaponDepthHack && def->wallPanelArea < 0
			&& ( def->parms.origin - search.eye ).LengthSqr() <= Square( GAS_SOLIDS_REACH );
	}
}

/*
====================
Gas_CollectSolids

	Doors, lifts and props the gas goes round; bodies that push it
====================
*/
static void Gas_CollectSolids( const idRenderWorldLocal *world, const idVec3 &eye, int viewID, int time ) {
	vkGasFrame_t &f = *gasf.open;
	typedef struct { vkGasBody_t body; float distance; } nearBody_t;
	std::vector<nearBody_t> bodies;
	gasf.bodyBounds.clear();
	bool player = false;
	f.playerSpeed = -1.0f;
	// velocity comes from the origin's way since the last step. slowest: below this speed it isn't one
	const auto addBody = [&]( int id, const idVec3 &origin, const idVec3 &center, const idVec3 &extents, float slowest ) {
		gasBodyState_t &s = gasf.bodies[id];
		if ( time != s.time ) {
			const float dt = ( time - s.time ) * 0.001f;
			const idVec3 way = origin - s.origin;
			// one that wasn't there before, or was moved by a teleporter, has no speed
			s.velocity = dt > 0.0f && dt < 0.2f && way.LengthSqr() < Square( 64.0f + 1500.0f * dt ) ? way * ( 1.0f / dt ) : vec3_origin;
			s.velocity.Truncate( 800.0f );
			s.origin = origin;
			s.time = time;
		}
		if ( slowest > 0.0f && s.velocity.LengthSqr() < Square( slowest ) ) {
			return;
		}
		nearBody_t n;
		memset( &n.body, 0, sizeof( n.body ) );
		for ( int a = 0; a < 3; a++ ) {
			n.body.center[a] = center[a];
			n.body.extents[a] = idMath::ClampFloat( 5.0f, 96.0f, extents[a] );
			n.body.velocity[a] = s.velocity[a] * r_vkGasPush.GetFloat();
		}
		n.body.extents[3] = id < 0 ? 1.0f : 0.0f;	// the player: pictures of smoke and fire give way too, see gas_sprites.comp
		n.distance = ( center - eye ).LengthSqr();
		bodies.push_back( n );
	};
	static gasNearby_t search;
	search.world = world;
	search.eye = eye;
	search.nearby.resize( world->entityDefs.Num() );
	jobSystem->ParallelFor( "gas solids", Gas_FindNearbyJob, &search, world->entityDefs.Num(), 256 );
	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		if ( !search.nearby[i] ) {
			continue;
		}
		const idRenderEntityLocal *def = world->entityDefs[i];
		const renderEntity_t &ent = def->parms;
		if ( ent.joints && ent.numJoints > 0 ) {
			idBounds b;
			b.FromTransformedBounds( def->referenceBounds, ent.origin, ent.axis );
			if ( ent.suppressSurfaceInViewID && ent.suppressSurfaceInViewID == viewID && ( b.GetCenter() - eye ).LengthSqr() < Square( 96.0f ) ) {
				player = true;		// the head is a second one: one body for both, below
				continue;
			}
			gasf.bodyBounds.push_back( b.Expand( 48.0f ) );
			// the animation bounds are generous
			const idVec3 half = ( b[1] - b[0] ) * 0.5f;
			addBody( i, ent.origin, b.GetCenter(), idVec3( half.x * 0.9f, half.y * 0.9f, half.z * 0.95f ), 0.0f );
			continue;
		}
		if ( ent.hModel->IsDynamicModel() != DM_STATIC || !idStr::Icmpn( ent.hModel->Name(), "_", 1 ) ) {
			continue;	// particles, and the level itself (_area)
		}
		if ( def->referenceBounds.GetRadius() > 2.0f && def->referenceBounds.GetRadius() < 128.0f && ( ent.origin - eye ).LengthSqr() < Square( 800.0f ) ) {
			// what is thrown, shot or falls stirs the gas while it moves
			idBounds b;
			b.FromTransformedBounds( def->referenceBounds, ent.origin, ent.axis );
			addBody( i, ent.origin, b.GetCenter(), ( b[1] - b[0] ) * 0.5f, 30.0f );
		}
		if ( def->referenceBounds.GetRadius() < 10.0f ) {
			continue;	// a bottle doesn't stop smoke
		}
		const std::shared_ptr<const idVkGasMesh> &mesh = Gas_ModelMesh( ent.hModel );
		if ( !mesh ) {
			continue;
		}
		vkGasMover_t m;
		m.id = i;
		m.mesh = mesh;
		m.origin = ent.origin;
		m.axis = ent.axis;
		m.bounds.FromTransformedBounds( mesh->bounds, ent.origin, ent.axis );
		f.movers.push_back( m );
	}
	if ( player ) {
		// wider than the player's own box: from inside, the smoke has to part before it reaches the eye. The place comes from
		// the camera, the model of the player can be a frame behind it
		addBody( -1, eye, eye - idVec3( 0.0f, 0.0f, 26.0f ), idVec3( 26.0f, 26.0f, 44.0f ), 0.0f );
		f.playerSpeed = gasf.bodies[-1].velocity.Length();
	}
	std::sort( bodies.begin(), bodies.end(), []( const nearBody_t &a, const nearBody_t &b ) { return a.distance < b.distance; } );
	for ( size_t i = 0; i < bodies.size() && i < VK_GAS_MAX_BODIES && r_vkGasPush.GetFloat() > 0.0f; i++ ) {
		f.bodies.push_back( bodies[i].body );
	}
}

/*
====================
Gas_ChooseEffects

	Takes over the nearest smoke and fire effects, as many as fit in the grid
====================
*/
static void Gas_ChooseEffects( const idRenderWorldLocal *world, const viewDef_t *view, int quality ) {
	static const float reach[VK_GAS_QUALITIES] = { 1.0f, 1.0f, 1.0f, 0.85f, 0.75f, 0.6f, 0.4f };
	const float maxDistance = r_vkGasDistance.GetFloat() * reach[quality];
	const idVec3 &eye = view->renderView.vieworg;
	const int time = view->renderView.time;
	gasf.candidates.clear();
	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		const idRenderEntityLocal *def = world->entityDefs[i];
		if ( !def || !def->parms.hModel || def->parms.hModel->IsDynamicModel() != DM_CONTINUOUS || def->parms.weaponDepthHack ) {
			continue;
		}
		const idRenderModelPrt *prt = dynamic_cast<const idRenderModelPrt *>( def->parms.hModel );
		if ( !prt || !prt->ParticleSystem() ) {
			continue;
		}
		const renderEntity_t &ent = def->parms;
		if ( ent.suppressSurfaceInViewID && ent.suppressSurfaceInViewID == view->renderView.viewID ) {
			continue;
		}
		const float distance = ( ent.origin - eye ).Length();
		if ( distance > maxDistance * 1.2f ) {
			continue;
		}
		const idList<idParticleStage *> &stages = prt->ParticleSystem()->stages;
		for ( int j = 0; j < stages.Num(); j++ ) {
			const idParticleStage *stage = stages[j];
			if ( !stage->cycleMsec || stage->hidden ) {
				continue;
			}
			const gasClass_t type = Gas_Class( stage );
			if ( type == GAS_CLASS_NONE ) {
				continue;
			}
			gasStage_t &s = gasf.stages[( (uint64_t)i << 8 ) | (uint64_t)( j & 255 )];
			if ( s.model != ent.hModel || s.lastFrame < gasf.turn - 60 || ( s.origin - ent.origin ).LengthSqr() > 1.0f ) {
				if ( s.model != ent.hModel ) {
					s.gust.Zero();
					s.owned = false;	// the slot has another effect now
					s.lastSeen = -100000;
					s.emberDebt = 0.0f;
					s.moved = false;
				} else {
					s.moved |= ( s.origin - ent.origin ).LengthSqr() > 1.0f;
				}
				s.model = ent.hModel;
				s.origin = ent.origin;
				s.stillSince = time;
			}
			s.wasOwned = s.owned && s.lastFrame == gasf.turn - 1;
			s.owned = false;
			s.lastFrame = gasf.turn;
			if ( def->viewCount == tr.viewCount ) {
				s.lastSeen = time;
			}
			// what is out of sight keeps going for a moment, so it doesn't start over when the player looks back
			if ( distance > 400.0f && time - s.lastSeen > 4000 ) {
				continue;
			}
			gasCandidate_t c;
			c.ent = &ent;
			c.stage = stage;
			c.stageNum = j;
			c.type = type;
			c.level = 0;
			const float size = Max( idMath::Fabs( stage->size.from ), idMath::Fabs( stage->size.to ) );
			if ( distance < 900.0f && idMath::Fabs( ent.origin.z - eye.z ) < 200.0f && quality < 5 && ( type == GAS_CLASS_FIRE || size < 5.0f ) ) {
				c.level = 1;
			}
			c.distance = distance * ( s.wasOwned ? 0.8f : 1.0f );
			const float block = VK_Gas_CellSize( c.level ) * VK_GAS_BLOCK;
			float blocks = 0.12f;	// of the box around the stage; with the constant below about what test effects used
			for ( int a = 0; a < 3; a++ ) {
				blocks *= idMath::ClampFloat( 8.0f, 512.0f, stage->bounds[1][a] - stage->bounds[0][a] ) / block + 1.0f;
			}
			c.blocks = 40 + (int)blocks;
			c.key = ( (uint64_t)i << 8 ) | (uint64_t)( j & 255 );
			c.state = &s;
			gasf.candidates.push_back( c );
		}
	}
	std::sort( gasf.candidates.begin(), gasf.candidates.end(), []( const gasCandidate_t &a, const gasCandidate_t &b ) { return a.distance < b.distance; } );
	int budget = VK_Gas_MaxBlocks() * 3 / 4;
	size_t kept = 0;
	for ( const gasCandidate_t &c : gasf.candidates ) {
		if ( c.distance > maxDistance ) {
			break;
		}
		if ( c.blocks > budget ) {
			continue;
		}
		budget -= c.blocks;
		c.state->owned = true;
		gasf.candidates[kept++] = c;
	}
	gasf.candidates.resize( kept );
}

// slower frames than this take a whole step each: a step of two of them would smear
static const int GAS_HALF_RATE_MSEC = 28;

/*
====================
Gas_ScheduleStep

	Does the gas move in this frame? At half rate a step takes in the time of two frames, and so do the effects that feed
	it: the smoke is as fast and as thick as at the full rate
====================
*/
static void Gas_ScheduleStep( vkGasFrame_t &f, int passed ) {
	gasf.waited += passed;
	gasf.waitedStep += Min( passed * 0.001f, 1.0f / 30.0f );	// longer steps smear; slow frames slow the smoke down a little
	gasf.stepMsec = 0;
	f.step = 0.0f;
	f.spread = false;
	if ( gasf.halfStep ) {
		gasf.halfStep = false;
		return;
	}
	f.step = gasf.waitedStep;
	f.spread = r_vkGasHalfRate.GetBool() && f.step > 0.0f && passed <= GAS_HALF_RATE_MSEC;
	gasf.halfStep = f.spread;
	gasf.stepMsec = gasf.waited;
	gasf.waited = 0;
	gasf.waitedStep = 0.0f;
}

/*
====================
VK_Gas_FrontEnd

	The main view, before its models are made: what is gas this frame is decided here
====================
*/
void VK_Gas_FrontEnd( const viewDef_t *view ) {
	if ( view->isSubview || !view->viewEntitys || ( gasf.open && gasf.open->frameCount == tr.frameCount ) ) {
		return;
	}
	const idRenderWorldLocal *world = static_cast<const idRenderWorldLocal *>( view->renderWorld );
	if ( world->mapName.Length() == 0 || ( view->renderView.q4.viewFlags & Q4VIEW_PORTAL_SKY ) ) {
		return;		// a model in a menu
	}
	gasf.open = NULL;
	vkGasFrame_t &f = gasf.frames[tr.frameCount & 3];
	f.active = false;
	f.puffs.clear();
	f.puffLevels.clear();
	f.movers.clear();
	f.bodies.clear();
	f.embers.clear();
	f.sprites.clear();
	if ( !VK_Gas_Wanted() || !VK_IsActive() || !vkGasReady.load() ) {
		gasf.stages.clear();
		gasf.halfStep = false;
		return;
	}
	const int time = view->renderView.time;
	if ( gasf.builtLevel != gasf.level || !gasf.world ) {
		const int start = Sys_Milliseconds();
		gasf.builtLevel = gasf.level;
		gasf.world = Gas_WorldMesh( world );
		gasf.lastTime = time;
		common->DPrintf( "volumetric gas: %d wall triangles in %d ms\n", (int)( gasf.world->verts.size() / 3 ), Sys_Milliseconds() - start );
	}
	int passed = time - gasf.lastTime;
	if ( passed < 0 || passed > 1000 ) {
		passed = 0;		// a new game, or a long stop
	}
	gasf.lastTime = time;
	Gas_ScheduleStep( f, passed );
	f.frameCount = tr.frameCount;
	f.level = gasf.level;
	f.time = time * 0.001f;
	f.dt = passed * 0.001f;
	f.viewOrigin = view->renderView.vieworg;
	for ( int i = 0; i < 5; i++ ) {
		f.frustum[i] = view->frustum[i];
	}
	f.seenAreas.resize( world->numPortalAreas );
	for ( int i = 0; i < world->numPortalAreas; i++ ) {
		f.seenAreas[i] = world->portalAreas[i].viewCount == tr.viewCount;
	}
	f.world = gasf.world;
	gasf.open = &f;
	gasf.turn++;
	Gas_BeginSprites();
	Gas_CollectSolids( world, f.viewOrigin, view->renderView.viewID, time );
	Gas_ChooseEffects( world, view, idMath::ClampInt( 0, VK_GAS_QUALITIES - 1, vkGasQuality.load() ) );
	gasf.fillBlocks.clear();
	for ( const gasCandidate_t &c : gasf.candidates ) {
		Gas_Emit( c, &view->renderView, gasf.stepMsec * 0.001f );
	}
	if ( gasf.stages.size() > 8192 ) {
		for ( auto it = gasf.stages.begin(); it != gasf.stages.end(); ) {
			it = it->second.lastFrame < gasf.turn - 300 ? gasf.stages.erase( it ) : std::next( it );
		}
	}
	f.active = true;
}

/*
====================
VK_Gas_Stage

	idRenderModelPrt: what becomes of the quads of a stage in this view. VK_GAS_STAGE_SPRITES: nothing happens to them;
	VK_GAS_STAGE_HIDDEN: the gas shows it instead; else VK_Gas_MoveStageSprite() wants them, with this number
====================
*/
int VK_Gas_Stage( int stageNum, const renderEntity_t *ent, const viewDef_t *view ) {
	if ( !gasf.open || gasf.open->frameCount != tr.frameCount || !view || view->isSubview ) {
		return VK_GAS_STAGE_SPRITES;
	}
	for ( size_t i = 0; i < gasf.candidates.size(); i++ ) {
		if ( gasf.candidates[i].ent == ent && gasf.candidates[i].stageNum == stageNum ) {
			return Gas_PictureShare( gasf.candidates[i].stage, gasf.candidates[i].type ) > 0.0f ? (int)i : VK_GAS_STAGE_HIDDEN;
		}
	}
	return VK_GAS_STAGE_SPRITES;
}

/*
====================
VK_Gas_MoveStageSprite
====================
*/
void VK_Gas_MoveStageSprite( int gasStage, int index, int cycle, idDrawVert *verts, int numVerts ) {
	const gasCandidate_t &c = gasf.candidates[gasStage];
	Gas_MoveSprite( Gas_SpriteKey( c.key, index, cycle ), c.stage, &c.ent->axis, verts, numVerts );
}

/*
====================
Gas_SmokeKey

	Of a particle of idSmokeParticles: its emitter's place, its number and its random seed stay the same all its life
====================
*/
static uint64_t Gas_SmokeKey( const idParticleStage *stage, const particleGen_t *g ) {
	uint64_t h = 1469598103934665603ull;
	uint32_t v[6] = { 0, 0, 0, (uint32_t)g->index, (uint32_t)g->originalRandom.GetSeed(), (uint32_t)(uintptr_t)stage };
	memcpy( v, &g->origin, 12 );
	for ( uint32_t x : v ) {
		h = ( h ^ x ) * 1099511628211ull;
	}
	return h | ( 1ull << 63 );
}

/*
====================
VK_Gas_TakeSmoke

	idParticleStage::CreateParticle: smoke of the game's own emitters (guns, gibs, projectiles, idSmokeParticles) becomes
	gas here. Returns what VK_Gas_Stage() returns, 0 when VK_Gas_MoveSmokeSprite() wants the quad
====================
*/
int VK_Gas_TakeSmoke( const idParticleStage *stage, const particleGen_t *g ) {
	if ( !gasf.open || gasf.open->frameCount != tr.frameCount || !tr.viewDef || tr.viewDef->isSubview || !g->renderEnt || !g->renderEnt->hModel ) {
		return VK_GAS_STAGE_SPRITES;
	}
	if ( idStr::Cmp( g->renderEnt->hModel->Name(), "_SmokeParticle_Snapshot_" ) ) {
		return VK_GAS_STAGE_SPRITES;
	}
	const gasClass_t type = Gas_Class( stage );
	if ( type == GAS_CLASS_NONE ) {
		return VK_GAS_STAGE_SPRITES;
	}
	const float distance = ( g->origin - gasf.open->viewOrigin ).LengthFast();
	if ( distance > r_vkGasDistance.GetFloat() * 0.75f ) {
		return VK_GAS_STAGE_SPRITES;
	}
	const float size = Max( idMath::Fabs( stage->size.from ), idMath::Fabs( stage->size.to ) );
	const int level = distance < 700.0f && vkGasQuality.load() < 5 && ( type == GAS_CLASS_FIRE || size < 5.0f ) ? 1 : 0;
	Gas_Puff( stage, *g, g->renderEnt, true, type, level, gasf.stepMsec * 0.001f, false );
	if ( Gas_PictureShare( stage, type ) <= 0.0f ) {
		return VK_GAS_STAGE_HIDDEN;
	}
	idVec3 origin, velocity;
	Gas_ScriptedPath( stage, *g, g->age, NULL, origin, velocity );
	Gas_TrackSprite( Gas_SmokeKey( stage, g ), origin, velocity );
	return 0;
}

/*
====================
VK_Gas_MoveSmokeSprite
====================
*/
void VK_Gas_MoveSmokeSprite( const idParticleStage *stage, const particleGen_t *g, idDrawVert *verts, int numVerts ) {
	Gas_MoveSprite( Gas_SmokeKey( stage, g ), stage, NULL, verts, numVerts );
}
