/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include <algorithm>
#include <atomic>
#include <vector>

#include "sys/platform.h"
#include "framework/Session.h"
#include "renderer/tr_local.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/Model_local.h"

#include "renderer/DecalVolumes.h"
#include "renderer/Vulkan/vk_public.h"

// The front end's half of the decal volumes, see DecalVolumes.h.

idCVar r_decalVolumes( "r_decalVolumes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"bullet holes and blood as boxes that the graphics card sorts into blocks of the view (0 = as pieces cut from the meshes below them, as before)" );
idCVar r_decalVolumesMax( "r_decalVolumesMax", "16384", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"decals kept at once with r_decalVolumes. When it is full, far away ones that are out of sight go first. 128 bytes each", 256, 65536 );
idCVar r_decalVolumesPerBody( "r_decalVolumesPerBody", "256", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"blood stains one body can have with r_decalVolumes, the oldest go first", 8, 4096 );

static const int NEVER_ENDS = 0x7fffffff;

static std::atomic<uint64_t> decalVolumesSent( 0 );

/*
====================
R_DecalVolumes_SetSent
====================
*/
void R_DecalVolumes_SetSent( uint32_t store, uint32_t serial ) {
	decalVolumesSent = ( (uint64_t)store << 32 ) | serial;
}

/*
====================
R_DecalVolumeMode

	Lit decals keep to the rules of the G-buffer decals. Of the unlit ones only those that multiply what is below them can
	go into the G-buffer: that is what Doom 3's bullet holes and scorch marks do.
====================
*/
decalMode_t R_DecalVolumeMode( const idMaterial *material ) {
	if ( !material || !material->IsDrawn() ) {
		return DECALMODE_NONE;
	}
	if ( R_MeshDecals_IsDecalMaterial( material ) ) {
		for ( int i = 0; i < material->GetNumStages(); i++ ) {
			if ( material->GetStage( i )->lighting == SL_AMBIENT ) {
				return DECALMODE_NONE;		// something that glows on top, drawn with the mesh
			}
		}
		return R_DecalTransmits( material ) ? DECALMODE_LIQUID : ( R_DecalJoins( material ) ? DECALMODE_JOINED : DECALMODE_STACKED );
	}
	if ( material->ReceivesLighting() || material->GetNumStages() != 1 || material->Deform() != DFRM_NONE || material->HasGui()
			|| material->Spectrum() != 0 || material->GetSort() >= SS_POST_PROCESS || material->GetSort() == SS_SUBVIEW ) {
		return DECALMODE_NONE;
	}
	const shaderStage_t *stage = material->GetStage( 0 );
	if ( stage->lighting != SL_AMBIENT || stage->newStage || stage->texture.cinematic || !stage->texture.image
			|| stage->texture.texgen != TG_EXPLICIT || stage->hasAlphaTest ) {
		return DECALMODE_NONE;
	}
	const int blend = stage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
	if ( blend == ( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE_MINUS_SRC_COLOR ) || blend == ( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_SRC_COLOR )
			|| blend == ( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO ) ) {
		return DECALMODE_FILTER;
	}
	return DECALMODE_NONE;
}

/*
====================
idDecalVolumes
====================
*/
idDecalVolumes::idDecalVolumes() {
	static uint32_t lastId;
	id = ++lastId;
	serial = 0;
	lastOrder = 0;
	keptBody = -1;
	viewOrigin.Zero();
	viewCount = 0;
	wasEnabled = true;
	Clear();
}

/*
====================
idDecalVolumes::Enabled
====================
*/
bool idDecalVolumes::Enabled( void ) {
#ifdef D3_VULKAN
	// a demo records the pieces of the meshes
	return r_decalVolumes.GetBool() && VK_Decals_Available() && !session->writeDemo && !session->readDemo;
#else
	return false;
#endif
}

/*
====================
idDecalVolumes::Clear
====================
*/
void idDecalVolumes::Clear( void ) {
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( slots[i].used ) {
			FreeSlot( i );
		}
	}
	numUsed = 0;
	nextExpiry = NEVER_ENDS;
	entityDecals.Clear();
	materials.Clear();
	requests.Clear();
	spaces.Clear();
	space_t world;
	memset( &world, 0, sizeof( world ) );
	world.entity = world.joint = -1;
	world.users = 1;
	spaces.Append( world );
}

/*
====================
idDecalVolumes::FindMaterial
====================
*/
int idDecalVolumes::FindMaterial( const idMaterial *material ) {
	const int found = materials.FindIndex( material );
	if ( found >= 0 ) {
		return found;
	}
	if ( materials.Num() < MAX_DECAL_MATERIALS ) {
		return materials.Append( material );
	}
	// all taken: one whose decals are all gone
	bool used[MAX_DECAL_MATERIALS] = {};
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( slots[i].used ) {
			used[volumes[i].info & 255] = true;
		}
	}
	for ( int i = 0; i < MAX_DECAL_MATERIALS; i++ ) {
		if ( !used[i] ) {
			materials[i] = material;
			return i;
		}
	}
	return -1;
}

/*
====================
idDecalVolumes::FindSpace
====================
*/
int idDecalVolumes::FindSpace( int entity, int joint ) {
	int unused = -1;
	for ( int i = 0; i < spaces.Num(); i++ ) {
		if ( spaces[i].users <= 0 ) {
			unused = i;
		} else if ( spaces[i].entity == entity && spaces[i].joint == joint ) {
			return i;
		}
	}
	if ( unused < 0 ) {
		unused = spaces.Num();
		spaces.SetNum( unused + 1, false );
	}
	space_t &space = spaces[unused];
	memset( &space, 0, sizeof( space ) );
	space.entity = entity;
	space.joint = joint;
	return unused;
}

/*
====================
idDecalVolumes::FreeSlot
====================
*/
void idDecalVolumes::FreeSlot( int slot ) {
	slotInfo_t &info = slots[slot];
	info.used = false;
	info.serial = ++serial;
	volumes[slot].info = DECAL_FREE;
	if ( info.space > 0 ) {
		spaces[info.space].users--;
	}
	if ( info.entity >= 0 && info.entity < entityDecals.Num() ) {
		entityDecals[info.entity]--;
	}
	freeSlots.Append( slot );
	numUsed--;
}

/*
====================
idDecalVolumes::Evict

	A ring buffer would drop the oldest decals, which may be the pool the player stands in. Decals out of sight are worth
	less the farther away they are, and one in sight goes only when there is nothing else. Makes room for many at once, so
	that a long fight does this rarely.
====================
*/
void idDecalVolumes::Evict( void ) {
	std::vector<std::pair<float, int>> order;
	order.reserve( slots.Num() );
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( !slots[i].used ) {
			continue;
		}
		idVec3 place( boxes[i].center[0], boxes[i].center[1], boxes[i].center[2] );
		bool seen = false;
		if ( slots[i].entity >= 0 ) {
			const idRenderEntityLocal *def = tr.primaryWorld ? static_cast<idRenderWorldLocal *>( tr.primaryWorld )->entityDefs.Num() > slots[i].entity
				? static_cast<idRenderWorldLocal *>( tr.primaryWorld )->entityDefs[slots[i].entity] : NULL : NULL;
			if ( def ) {
				place = def->parms.origin;
				seen = def->viewCount == viewCount;
			}
		} else if ( slots[i].area >= 0 && tr.primaryWorld ) {
			const idRenderWorldLocal *world = static_cast<idRenderWorldLocal *>( tr.primaryWorld );
			seen = slots[i].area < world->numPortalAreas && world->portalAreas[slots[i].area].viewCount == viewCount;
		}
		const float worth = ( place - viewOrigin ).LengthFast();
		order.push_back( std::make_pair( seen ? worth - 1e6f : worth, i ) );
	}
	const size_t count = Min( order.size(), (size_t)Max( 1, r_decalVolumesMax.GetInteger() / 16 ) );
	std::nth_element( order.begin(), order.begin() + ( count - 1 ), order.end(), std::greater<std::pair<float, int>>() );
	for ( size_t i = 0; i < count; i++ ) {
		FreeSlot( order[i].second );
	}
}

/*
====================
idDecalVolumes::AllocSlot
====================
*/
int idDecalVolumes::AllocSlot( void ) {
	if ( numUsed >= r_decalVolumesMax.GetInteger() ) {
		Evict();
	}
	if ( freeSlots.Num() > 0 ) {
		const int slot = freeSlots[freeSlots.Num() - 1];
		freeSlots.SetNum( freeSlots.Num() - 1, false );
		return slot;
	}
	const int slot = slots.Num();
	if ( slot == 0 ) {
		slots.SetGranularity( 1024 );
		volumes.SetGranularity( 1024 );
		boxes.SetGranularity( 1024 );
	}
	slots.SetNum( slot + 1, false );
	volumes.SetNum( slot + 1, false );
	boxes.SetNum( slot + 1, false );
	return slot;
}

/*
====================
idDecalVolumes::Add
====================
*/
int idDecalVolumes::Add( const decalVolume_t &volume, const decalBox_t &box, int entity, int endTime, int decalId ) {
	const int slot = AllocSlot();
	volumes[slot] = volume;
	boxes[slot] = box;
	slotInfo_t &info = slots[slot];
	info.serial = ++serial;
	info.used = true;
	info.body = false;
	info.entity = entity;
	info.decalId = decalId;
	info.endTime = endTime;
	info.area = -1;
	info.space = (int)box.space;
	if ( box.space > 0 ) {
		spaces[box.space].users++;
	}
	if ( entity >= 0 ) {
		while ( entityDecals.Num() <= entity ) {
			entityDecals.Append( 0 );
		}
		entityDecals[entity]++;
	}
	nextExpiry = Min( nextExpiry, endTime );
	numUsed++;
	return slot;
}

/*
====================
idDecalVolumes::BeginDecal

	The winding lies behind the surface, the origin in front of it. Texture coordinates and depth are linear in space, with
	one division for decals that spread from a point.
====================
*/
bool idDecalVolumes::BeginDecal( const idFixedWinding &winding, const idVec3 &origin, bool parallel, float fadeDepth,
		const idMaterial *material, int startTime, int decalId ) {
	if ( R_DecalVolumeMode( material ) == DECALMODE_NONE || winding.GetNumPoints() != 4 ) {
		return false;
	}
	// a rectangle that shows the whole picture once, which is all the game ever makes
	const idVec3 *corner[4] = {};
	idVec3 points[4];
	for ( int i = 0; i < 4; i++ ) {
		const float s = winding[i].s, t = winding[i].t;
		points[i] = winding[i].ToVec3();
		const int sideS = s > 0.5f, sideT = t > 0.5f;
		if ( idMath::Fabs( s - sideS ) > 0.001f || idMath::Fabs( t - sideT ) > 0.001f ) {
			return false;
		}
		corner[sideS + sideT * 2] = &points[i];
	}
	if ( !corner[0] || !corner[1] || !corner[2] || !corner[3] ) {
		return false;
	}
	const idVec3 edgeS = *corner[1] - *corner[0], edgeT = *corner[2] - *corner[0];
	const float lengthS = edgeS.LengthSqr(), lengthT = edgeT.LengthSqr();
	const float tolerance = 0.01f * idMath::Sqrt( lengthS * lengthT );
	if ( lengthS < 0.0001f || lengthT < 0.0001f || idMath::Fabs( edgeS * edgeT ) > tolerance
			|| ( *corner[0] + edgeS + edgeT - *corner[3] ).LengthSqr() > tolerance ) {
		return false;
	}
	idPlane plane;
	winding.GetPlane( plane );
	const float depth = plane.Distance( origin );
	if ( depth < 0.01f ) {
		return false;
	}
	const int slot = FindMaterial( material );
	if ( slot < 0 ) {
		return false;
	}

	decalVolume_t &volume = pending.volume;
	const idVec3 gradientS = edgeS * ( 1.0f / lengthS ), gradientT = edgeT * ( 1.0f / lengthT );
	idVec4 z( 0, 0, 0, 1.0f - plane[3] / depth );
	z.ToVec3() = plane.Normal() * ( -1.0f / depth );
	const idVec3 *gradients[2] = { &gradientS, &gradientT };
	float *rows[2] = { volume.s, volume.t };
	for ( int i = 0; i < 2; i++ ) {
		const idVec3 &g = *gradients[i];
		if ( parallel ) {
			for ( int k = 0; k < 3; k++ ) {
				rows[i][k] = g[k];
			}
			rows[i][3] = -( g * *corner[0] );
		} else {
			// where the line from the origin through a point reaches the winding: st( origin ) + g * ( point - origin ) / z
			const float atOrigin = g * ( origin - *corner[0] );
			for ( int k = 0; k < 3; k++ ) {
				rows[i][k] = g[k] + atOrigin * z[k];
			}
			rows[i][3] = atOrigin * z[3] - g * origin;
		}
	}
	for ( int k = 0; k < 4; k++ ) {
		volume.z[k] = z[k];
	}
	const float fade = idMath::ClampFloat( 0.001f, 1.0f, fadeDepth / depth );
	volume.info = (uint32_t)slot | ( parallel ? 0 : DECAL_PERSPECTIVE ) | ( (uint32_t)idMath::FtoiFast( fade * 65535.0f ) << 16 );
	volume.startTime = startTime;
	volume.order = ++lastOrder;
	volume.receiver = 0;

	pending.center = ( *corner[0] + *corner[3] ) * 0.5f + plane.Normal() * ( depth * 0.5f );
	pending.axis[0] = edgeS * 0.5f;
	pending.axis[1] = edgeT * 0.5f;
	pending.axis[2] = plane.Normal() * ( depth * 0.5f );
	const decalInfo_t info = material->GetDecalInfo();
	pending.endTime = startTime + info.stayTime + info.fadeTime;
	pending.decalId = decalId;
	return true;
}

/*
====================
idDecalVolumes::MakeVolume

	The decal from BeginDecal() in the space of an entity
====================
*/
void idDecalVolumes::MakeVolume( const idVec3 &origin, const idMat3 &axis, decalVolume_t &volume, decalBox_t &box ) const {
	volume = pending.volume;
	const float *from[3] = { pending.volume.s, pending.volume.t, pending.volume.z };
	float *to[3] = { volume.s, volume.t, volume.z };
	for ( int i = 0; i < 3; i++ ) {
		const idVec3 g( from[i][0], from[i][1], from[i][2] );
		for ( int k = 0; k < 3; k++ ) {
			to[i][k] = axis[k] * g;
		}
		to[i][3] = from[i][3] + g * origin;
	}
	memset( &box, 0, sizeof( box ) );
	for ( int k = 0; k < 3; k++ ) {
		const float scale = 1.0f / axis[k].LengthSqr();	// models can be scaled
		box.center[k] = ( axis[k] * ( pending.center - origin ) ) * scale;
		for ( int i = 0; i < 3; i++ ) {
			box.axis[i][k] = ( axis[k] * pending.axis[i] ) * scale;
		}
	}
}

/*
====================
idDecalVolumes::AddToLevel
====================
*/
void idDecalVolumes::AddToLevel( const idRenderWorldLocal *world ) {
	decalVolume_t volume;
	decalBox_t box;
	MakeVolume( vec3_origin, mat3_identity, volume, box );
	const int slot = Add( volume, box, -1, pending.endTime, pending.decalId );
	slots[slot].area = world->PointInArea( pending.center );
}

/*
====================
idDecalVolumes::AddToEntity
====================
*/
void idDecalVolumes::AddToEntity( const idRenderEntityLocal *def ) {
	decalVolume_t volume;
	decalBox_t box;
	MakeVolume( def->parms.origin, def->parms.axis, volume, box );
	// the caller compares boxes in world space, which are much too large for anything that isn't parallel to the axes
	idBounds bounds;
	for ( int k = 0; k < 3; k++ ) {
		const float extent = idMath::Fabs( box.axis[0][k] ) + idMath::Fabs( box.axis[1][k] ) + idMath::Fabs( box.axis[2][k] );
		bounds[0][k] = box.center[k] - extent;
		bounds[1][k] = box.center[k] + extent;
	}
	if ( !bounds.IntersectsBounds( def->parms.hModel->Bounds( &def->parms ) ) ) {
		return;
	}
	volume.receiver = (uint32_t)def->index + 1;
	box.space = (uint32_t)FindSpace( def->index, -1 );
	Add( volume, box, def->index, pending.endTime, pending.decalId );
}

/*
====================
R_JoinRows

	A * b, both rows of 3x4 matrices
====================
*/
static void R_JoinRows( const float a[12], const float b[12], float out[12] ) {
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 4; c++ ) {
			out[r * 4 + c] = a[r * 4] * b[c] + a[r * 4 + 1] * b[4 + c] + a[r * 4 + 2] * b[8 + c] + ( c == 3 ? a[r * 4 + 3] : 0.0f );
		}
	}
}

/*
====================
R_RestToPose

	From the rest pose to where a joint has its vertexes now: pose * inverse( rest )
====================
*/
static void R_RestToPose( const idJointMat &joint, const float rest[12], float out[12] ) {
	float inverse[12];
	for ( int r = 0; r < 3; r++ ) {
		for ( int c = 0; c < 3; c++ ) {
			inverse[r * 4 + c] = rest[c * 4 + r];
		}
		inverse[r * 4 + 3] = -( rest[r] * rest[3] + rest[4 + r] * rest[7] + rest[8 + r] * rest[11] );
	}
	R_JoinRows( joint.ToFloatPtr(), inverse, out );
}

/*
====================
idDecalVolumes::PutOnSkin

	One stain on the skin around a point, stored in the rest pose of the joint that moves the skin there
====================
*/
void idDecalVolumes::PutOnSkin( const idRenderEntityLocal *def, const idRenderModelMD5 *model, const idPlane axis[2], int material, const idVec3 &point,
		const idVec3 &inward, int joint, float halfDepth, uint32_t flags, uint32_t order, int startTime, int endTime, int decalId ) {
	const int space = FindSpace( def->index, joint );
	if ( spaces[space].users == 0 ) {
		model->RestJoint( joint, spaces[space].rest );
	}
	float restToPose[12];
	R_RestToPose( def->parms.joints[joint], spaces[space].rest, restToPose );

	decalVolume_t volume;
	decalBox_t box;
	memset( &box, 0, sizeof( box ) );
	const idVec3 z = inward * ( 0.5f / halfDepth );
	const idVec4 rows[3] = {
		idVec4( axis[0][0], axis[0][1], axis[0][2], axis[0][3] ), idVec4( axis[1][0], axis[1][1], axis[1][2], axis[1][3] ),
		idVec4( z.x, z.y, z.z, 0.5f - z * point ) };
	float *to[3] = { volume.s, volume.t, volume.z };
	for ( int i = 0; i < 3; i++ ) {
		for ( int c = 0; c < 4; c++ ) {
			to[i][c] = rows[i][0] * restToPose[c] + rows[i][1] * restToPose[4 + c] + rows[i][2] * restToPose[8 + c] + ( c == 3 ? rows[i][3] : 0.0f );
		}
	}
	volume.info = (uint32_t)material | DECAL_BODY | flags | ( 16384u << 16 );
	volume.startTime = startTime;
	volume.order = order;
	volume.receiver = (uint32_t)def->index + 1;

	// the box, larger than it is: skin at its rim may hang on another joint that bends away
	const idVec3 gradientS = axis[0].Normal() * ( 1.0f / axis[0].Normal().LengthSqr() ), gradientT = axis[1].Normal() * ( 1.0f / axis[1].Normal().LengthSqr() );
	const idVec3 center = gradientS * ( 0.5f - axis[0][3] ) + gradientT * ( 0.5f - axis[1][3] ) + inward * ( inward * point );
	const idVec3 sides[3] = { gradientS * 0.75f, gradientT * 0.75f, inward * ( halfDepth * 1.5f ) };
	for ( int r = 0; r < 3; r++ ) {
		const idVec3 column( restToPose[r], restToPose[4 + r], restToPose[8 + r] );
		box.center[r] = column * ( center - idVec3( restToPose[3], restToPose[7], restToPose[11] ) );
		for ( int i = 0; i < 3; i++ ) {
			box.axis[i][r] = column * sides[i];
		}
	}
	box.space = (uint32_t)space;
	slots[Add( volume, box, def->index, endTime, decalId )].body = true;
}

/*
====================
idDecalVolumes::LimitBody
====================
*/
void idDecalVolumes::LimitBody( int entity ) {
	while ( entityDecals.Num() > entity && entityDecals[entity] > r_decalVolumesPerBody.GetInteger() ) {
		int oldest = -1;
		for ( int i = 0; i < slots.Num(); i++ ) {
			if ( slots[i].used && slots[i].entity == entity && ( oldest < 0 || volumes[i].order < volumes[oldest].order ) ) {
				oldest = i;
			}
		}
		FreeSlot( oldest );
	}
}

/*
====================
idDecalVolumes::AddToBody

	An overlay goes through the whole body along a line. Where the line enters and where it leaves, a stain is put onto the
	skin, in the rest pose of the model. The skin under it stretches and bends with the body, and no vertex has to be read:
	the traces work from the joints, so this never waits for the render thread.
====================
*/
bool idDecalVolumes::AddToBody( idRenderEntityLocal *def, const idPlane axis[2], const idMaterial *material, int startTime ) {
	if ( R_DecalVolumeMode( material ) == DECALMODE_NONE || !def->parms.joints ) {
		return false;
	}
	const idRenderModelMD5 *model = dynamic_cast<const idRenderModelMD5 *>( def->parms.hModel );
	if ( !model || def->parms.numJoints != model->NumJoints() ) {
		return false;
	}
	const float lengthS = axis[0].Normal().Length(), lengthT = axis[1].Normal().Length();
	idVec3 dir = axis[0].Normal().Cross( axis[1].Normal() );
	if ( lengthS < 1e-4f || lengthT < 1e-4f || dir.Normalize() < 1e-10f ) {
		return false;
	}
	const int slot = FindMaterial( material );
	if ( slot < 0 ) {
		return false;
	}

	const idBounds bounds = model->Bounds( &def->parms );
	const float reach = bounds.GetRadius() + ( bounds.GetCenter() ).Length() + 64.0f;
	const float halfDepth = idMath::ClampFloat( 1.0f, 32.0f, 0.5f / Max( lengthS, lengthT ) );
	const uint32_t order = ++lastOrder;
	const uint32_t flags = ( startTime > 0 ? DECAL_DRIES : 0 ) | ( def->parms.weaponDepthHack ? DECAL_WEAPON : 0 );
	const decalInfo_t times = material->GetDecalInfo();
	const int endTime = startTime > 0 ? startTime + times.stayTime + times.fadeTime : NEVER_ENDS;
	// the middle may go past the body, or through a hole in it, while the stain does not
	static const float places[5][2] = { { 0.5f, 0.5f }, { 0.3f, 0.5f }, { 0.7f, 0.5f }, { 0.5f, 0.3f }, { 0.5f, 0.7f } };
	const idVec3 gradientS = axis[0].Normal() * ( 1.0f / ( lengthS * lengthS ) ), gradientT = axis[1].Normal() * ( 1.0f / ( lengthT * lengthT ) );
	bool hit = false;
	for ( int place = 0; place < 5 && !hit; place++ ) {
		const idVec3 through = gradientS * ( places[place][0] - axis[0][3] ) + gradientT * ( places[place][1] - axis[1][3] );
		const idVec3 middle = through + dir * ( dir * bounds.GetCenter() );
		for ( int side = 0; side < 2; side++ ) {
			const idVec3 inward = side ? -dir : dir;
			modelTrace_t trace;
			const idVec3 start = def->parms.origin + ( middle - inward * reach ) * def->parms.axis;
			const idVec3 end = def->parms.origin + ( middle + inward * reach ) * def->parms.axis;
			if ( !def->world->ModelTrace( trace, def->index, start, end, 0.0f ) || trace.jointNumber < 0 || trace.jointNumber >= def->parms.numJoints ) {
				continue;
			}
			hit = true;
			const idVec3 point = middle + inward * ( reach * ( 2.0f * trace.fraction - 1.0f ) );

			PutOnSkin( def, model, axis, slot, point, inward, (int)trace.jointNumber, halfDepth, flags, order, startTime, endTime, 0 );
		}
	}

	LimitBody( def->index );
	return true;
}

/*
====================
idDecalVolumes::AddToSkin
====================
*/
bool idDecalVolumes::AddToSkin( idRenderEntityLocal *def, const idPlane axis[2], const idMaterial *material, const idVec3 &point, const idVec3 &inward, int joint, int shape, int id ) {
	if ( R_DecalVolumeMode( material ) == DECALMODE_NONE || !def->parms.joints || joint < 0 || joint >= def->parms.numJoints ) {
		return false;
	}
	const idRenderModelMD5 *model = dynamic_cast<const idRenderModelMD5 *>( def->parms.hModel );
	const float lengthS = axis[0].Normal().Length(), lengthT = axis[1].Normal().Length();
	if ( !model || def->parms.numJoints != model->NumJoints() || lengthS < 1e-4f || lengthT < 1e-4f ) {
		return false;
	}
	const int slot = FindMaterial( material );
	if ( slot < 0 ) {
		return false;
	}
	const int decalId = id ? -id : 0;		// the game's own ids are positive
	for ( int i = 0; decalId && i < slots.Num(); i++ ) {
		if ( slots[i].used && slots[i].decalId == decalId ) {
			FreeSlot( i );
			break;
		}
	}
	uint32_t flags = def->parms.weaponDepthHack ? DECAL_WEAPON : 0;
	const bool patch = shape == idRenderWorld::SKIN_PATCH;
	flags |= patch ? DECAL_SOAKED | DECAL_PATCH : ( shape == idRenderWorld::SKIN_SOAKED ? DECAL_SOAKED : ( shape == idRenderWorld::SKIN_BEAD ? DECAL_BEAD : 0 ) );
	// deep enough for skin that curves away over the longer side, not for the arm next to it
	const float halfDepth = idMath::ClampFloat( 1.0f, patch ? 6.0f : 4.0f, 0.4f / Min( lengthS, lengthT ) );
	PutOnSkin( def, model, axis, slot, point, inward, joint, halfDepth, flags, ++lastOrder, 0, NEVER_ENDS, decalId );
	LimitBody( def->index );
	return true;
}

/*
====================
idDecalVolumes::AddPool
====================
*/
bool idDecalVolumes::AddPool( const idRenderWorldLocal *world, const idVec3 &origin, const idVec3 &normal, float radius, float depth, const idMaterial *material, int startTime, int id ) {
	idVec3 s, t;
	normal.NormalVectors( s, t );
	// the same two directions every time, or the pool would turn while it grows
	const idVec3 center = origin - normal * depth;
	idFixedWinding winding;
	winding += idVec5( center + ( s + t ) * radius, idVec2( 1, 1 ) );
	winding += idVec5( center + ( t - s ) * radius, idVec2( 0, 1 ) );
	winding += idVec5( center - ( s + t ) * radius, idVec2( 0, 0 ) );
	winding += idVec5( center + ( s - t ) * radius, idVec2( 1, 0 ) );
	idPlane plane;
	winding.GetPlane( plane );
	if ( plane.Distance( origin ) < 0.0f ) {
		winding.ReverseSelf();
	}
	if ( !BeginDecal( winding, origin + normal * depth, true, depth * 0.5f, material, startTime, -id ) ) {
		return false;
	}
	Expire( -id );
	pending.volume.info |= DECAL_POOL;
	AddToLevel( world );
	return true;
}

/*
===============================================================================

	Decals that go

===============================================================================
*/

/*
====================
idDecalVolumes::Expire
====================
*/
void idDecalVolumes::Expire( int decalId ) {
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( slots[i].used && slots[i].decalId == decalId ) {
			FreeSlot( i );
		}
	}
	for ( int i = requests.Num() - 1; i >= 0; i-- ) {
		if ( requests[i].decalId == decalId ) {
			requests.RemoveIndex( i );
			break;
		}
	}
}

/*
====================
idDecalVolumes::RemoveFromEntity
====================
*/
void idDecalVolumes::RemoveFromEntity( int entity, bool body ) {
	if ( entity >= entityDecals.Num() || entityDecals[entity] <= 0 || ( body && entity == keptBody ) ) {
		return;
	}
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( slots[i].used && slots[i].entity == entity && slots[i].body == body ) {
			FreeSlot( i );
		}
	}
}

/*
====================
idDecalVolumes::ChangeModel
====================
*/
void idDecalVolumes::ChangeModel( const idRenderEntityLocal *def, const idRenderModel *next ) {
	keptBody = -1;
	if ( def && next && def->index < entityDecals.Num() && entityDecals[def->index] > 0 && !idStr::Icmp( def->parms.hModel->Name(), next->Name() )
			&& dynamic_cast<const idRenderModelMD5 *>( next ) && next->NumJoints() >= def->parms.hModel->NumJoints() ) {
		keptBody = def->index;
	}
}

/*
====================
idDecalVolumes::RemoveExpired
====================
*/
void idDecalVolumes::RemoveExpired( int time ) {
	if ( time < nextExpiry ) {
		return;
	}
	nextExpiry = NEVER_ENDS;
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( !slots[i].used ) {
			continue;
		}
		if ( slots[i].endTime <= time ) {
			FreeSlot( i );
		} else {
			nextExpiry = Min( nextExpiry, slots[i].endTime );
		}
	}
}

/*
===============================================================================

	The switch

	r_decalVolumes can be turned in the middle of a game to compare the two ways: the decals
	that are on the level are made again. Blood on bodies stays with the way that made it, a
	body has moved since.

===============================================================================
*/

/*
====================
idDecalVolumes::Note
====================
*/
void idDecalVolumes::Note( const decalRequest_t &request ) {
	const int maxRequests = 4096;
	if ( requests.Num() >= maxRequests ) {
		int kept = 0;
		for ( int i = 0; i < requests.Num(); i++ ) {
			if ( requests[i].endTime > request.startTime && requests[i].startTime <= request.startTime ) {
				requests[kept++] = requests[i];
			}
		}
		if ( kept >= maxRequests ) {	// drop the older half, not one by one
			const int drop = kept / 2;
			for ( int i = drop; i < kept; i++ ) {
				requests[i - drop] = requests[i];
			}
			kept -= drop;
		}
		requests.SetNum( kept, false );
	}
	if ( requests.Num() == 0 ) {
		requests.SetGranularity( 256 );
	}
	requests.Append( request );
}

/*
====================
idDecalVolumes::FollowSwitch
====================
*/
void idDecalVolumes::FollowSwitch( idRenderWorldLocal *world ) {
	const bool enabled = Enabled();
	if ( enabled == wasEnabled ) {
		return;
	}
	wasEnabled = enabled;
	idList<decalRequest_t> again;
	again.Swap( requests );
	for ( int i = 0; i < world->entityDefs.Num(); i++ ) {
		if ( world->entityDefs[i] ) {
			R_FreeEntityDefDecals( world->entityDefs[i] );
		}
	}
	for ( int i = 0; i < slots.Num(); i++ ) {
		if ( slots[i].used && !slots[i].body ) {
			FreeSlot( i );
		}
	}
	world->joinedDecals.Clear();
	for ( int i = 0; i < again.Num(); i++ ) {
		const decalRequest_t &r = again[i];
		if ( r.entity < 0 ) {
			world->ProjectDecalOntoWorld( r.winding, r.origin, r.parallel, r.fadeDepth, r.material, r.startTime );
		} else if ( r.entity < world->entityDefs.Num() && world->entityDefs[r.entity] ) {
			world->ProjectDecal( r.entity, r.winding, r.origin, r.parallel, r.fadeDepth, r.material, r.startTime );
		}
	}
}

/*
====================
idDecalVolumes::AddView

	Runs after the animated models of the view have their joints. Costs a pass over the slots and a matrix per receiver.
====================
*/
decalVolumesView_t *idDecalVolumes::AddView( const viewDef_t *view ) {
	if ( !view->isSubview ) {
		viewOrigin = view->renderView.vieworg;
		viewCount = tr.viewCount;
	}
	RemoveExpired( view->renderView.time );
	if ( numUsed <= 0 ) {
		return NULL;
	}

	decalVolumesView_t *out = (decalVolumesView_t *)R_ClearedFrameAlloc( sizeof( *out ) );
	out->store = id;
	out->serial = serial;
	out->time = view->renderView.time;
	out->numSlots = slots.Num();

	const uint64_t sent = decalVolumesSent;
	const uint32_t sentSerial = (uint32_t)( sent >> 32 ) == id ? (uint32_t)sent : 0;
	int numUpdates = 0;
	for ( int i = 0; i < slots.Num(); i++ ) {
		numUpdates += slots[i].serial > sentSerial;
	}
	if ( numUpdates > 0 ) {
		out->updateSlots = (int *)R_FrameAlloc( numUpdates * sizeof( int ) );
		out->updateVolumes = (decalVolume_t *)R_FrameAlloc( numUpdates * sizeof( decalVolume_t ) );
		out->updateBoxes = (decalBox_t *)R_FrameAlloc( numUpdates * sizeof( decalBox_t ) );
		for ( int i = 0; i < slots.Num(); i++ ) {
			if ( slots[i].serial > sentSerial ) {
				out->updateSlots[out->numUpdates] = i;
				out->updateVolumes[out->numUpdates] = volumes[i];
				out->updateBoxes[out->numUpdates] = boxes[i];
				out->numUpdates++;
			}
		}
	}

	const idList<idRenderEntityLocal *> &defs = view->renderWorld->entityDefs;
	out->numSpaces = spaces.Num();
	out->spaces = (float (*)[12])R_ClearedFrameAlloc( spaces.Num() * sizeof( out->spaces[0] ) );
	out->spaces[0][0] = out->spaces[0][5] = out->spaces[0][10] = 1.0f;
	idList<decalRestMesh_t> meshes;
	int lastBody = -1;
	for ( int i = 1; i < spaces.Num(); i++ ) {
		const space_t &space = spaces[i];
		const idRenderEntityLocal *def = space.users > 0 && space.entity < defs.Num() ? defs[space.entity] : NULL;
		if ( !def ) {
			continue;
		}
		float rows[12];
		for ( int r = 0; r < 3; r++ ) {
			for ( int c = 0; c < 3; c++ ) {
				rows[r * 4 + c] = def->parms.axis[c][r];
			}
			rows[r * 4 + 3] = def->parms.origin[r];
		}
		if ( space.joint < 0 ) {
			memcpy( out->spaces[i], rows, sizeof( rows ) );
			continue;
		}
		const idRenderModelMD5 *model = dynamic_cast<const idRenderModelMD5 *>( def->parms.hModel );
		if ( !model || !def->parms.joints || space.joint >= def->parms.numJoints ) {
			continue;
		}
		float restToPose[12];
		R_RestToPose( def->parms.joints[space.joint], space.rest, restToPose );
		R_JoinRows( rows, restToPose, out->spaces[i] );
		if ( space.entity != lastBody ) {	// its joints mostly follow each other in the list; a mesh found twice does no harm
			lastBody = space.entity;
			model->RestMeshes( meshes );
		}
	}
	if ( meshes.Num() > 0 ) {
		out->numRestMeshes = meshes.Num();
		out->restMeshes = (decalRestMesh_t *)R_FrameAlloc( meshes.Num() * sizeof( decalRestMesh_t ) );
		memcpy( out->restMeshes, meshes.Ptr(), meshes.Num() * sizeof( decalRestMesh_t ) );
	}

	// what a decal's drawSurf would have had
	static const float noParms[MAX_ENTITY_SHADER_PARMS] = { 1.0f, 1.0f, 1.0f, 1.0f };
	out->numMaterials = materials.Num();
	out->materials = (const idMaterial **)R_FrameAlloc( materials.Num() * sizeof( out->materials[0] ) );
	out->registers = (const float **)R_FrameAlloc( materials.Num() * sizeof( out->registers[0] ) );
	for ( int i = 0; i < materials.Num(); i++ ) {
		out->materials[i] = materials[i];
		out->registers[i] = materials[i]->ConstantRegisters();
		if ( !out->registers[i] ) {
			float *registers = (float *)R_FrameAlloc( materials[i]->GetNumRegisters() * sizeof( float ) );
			materials[i]->EvaluateRegisters( registers, noParms, view, NULL );
			out->registers[i] = registers;
		}
	}
	return out;
}

/*
====================
idDecalVolumes::PrintStats
====================
*/
void idDecalVolumes::PrintStats( void ) const {
	int bodies = 0, entities = 0;
	for ( int i = 0; i < slots.Num(); i++ ) {
		bodies += slots[i].used && slots[i].body;
		entities += slots[i].used && !slots[i].body && slots[i].entity >= 0;
	}
	common->Printf( "decal volumes: %d (%d on bodies, %d on doors and props), %d slots of %d, %d materials, %d spaces\n",
		numUsed, bodies, entities, slots.Num(), r_decalVolumesMax.GetInteger(), materials.Num(), spaces.Num() );
}

/*
====================
R_DecalVolumesInfo_f
====================
*/
void R_DecalVolumesInfo_f( const idCmdArgs &args ) {
	if ( tr.primaryWorld ) {
		static_cast<idRenderWorldLocal *>( tr.primaryWorld )->decalVolumes.PrintStats();
		static_cast<idRenderWorldLocal *>( tr.primaryWorld )->levelDecals.PrintStats();
	}
}
