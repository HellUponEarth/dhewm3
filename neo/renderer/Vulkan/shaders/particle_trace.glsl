// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// ray traced particle motion shared by particle_collide.comp
// (the Doom 3 particles that bounce) and spark_sim.comp (the GPU sparks). Needs scene.glsl, the samplers,
// the bindless table and rt_shadow.glsl (CandidateBlocks) before it.

const uint RT_MASK_SOLID = 4u;		// vk_raytrace.cpp: opaque and alpha tested, not the weapon
const uint MAX_BACK_FACE_SKIPS = 2u;
// rays reach this far past their segment, so a sample lying exactly on a surface is caught by the segment
// that ends there (a ray starting on a surface may not see it)
const float SEGMENT_OVERLAP = 0.01;

/*
====================
TraceSolid

	Closest front facing hit on the solid scene between origin and origin + dir * tMax: distance and the
	geometric normal facing the ray. Back faces of one sided surfaces are passed through, so particles
	that start inside a model or behind a wall don't stick to it.
====================
*/
bool TraceSolid( vec3 origin, vec3 dir, float tMax, out float tHit, out vec3 normal ) {
	float start = 0.0;
	for ( uint attempt = 0u; attempt <= MAX_BACK_FACE_SKIPS; attempt++ ) {
		rayQueryEXT q;
		rayQueryInitializeEXT( q, tlas, RT_CLOSEST_HIT_FLAGS, RT_MASK_SOLID, origin, start, dir, tMax );
		while ( rayQueryProceedEXT( q ) ) {
			if ( rayQueryGetIntersectionTypeEXT( q, false ) == gl_RayQueryCandidateIntersectionTriangleEXT && CandidateBlocks( q ) ) {
				rayQueryConfirmIntersectionEXT( q );
			}
		}
		if ( rayQueryGetIntersectionTypeEXT( q, true ) == gl_RayQueryCommittedIntersectionNoneEXT ) {
			return false;
		}
		float t = rayQueryGetIntersectionTEXT( q, true );
		uint instanceIndex = rayQueryGetIntersectionInstanceCustomIndexEXT( q, true );
		uint prim = uint( rayQueryGetIntersectionPrimitiveIndexEXT( q, true ) );
		Instance inst = instances[instanceIndex];
		Geometry geo = geometries[inst.geometry];
		bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
		uint first = geo.firstIndex + prim * 3u;
		vec3 p[3];
		for ( uint c = 0u; c < 3u; c++ ) {
			uint v = ( dynamicPool ? dynamicIndexes[first + c] : staticIndexes[first + c] ) + geo.firstVertex;
			uint f = v * SCENE_VERTEX_WORDS;
			vec3 local = dynamicPool ? vec3( dynamicVertices[f], dynamicVertices[f + 1u], dynamicVertices[f + 2u] )
				: vec3( staticVertices[f], staticVertices[f + 1u], staticVertices[f + 2u] );
			p[c] = TransformPoint( inst.model, local );
		}
		// Doom 3's front side is clockwise seen from the front: the front normal is ( p2 - p0 ) x ( p1 - p0 )
		vec3 gn = cross( p[2] - p[0], p[1] - p[0] );
		float len = length( gn );
		gn = len > 1e-12 ? gn / len : -dir;
		bool facing = dot( gn, dir ) < 0.0;
		bool twoSided = ( inst.flags & INSTANCE_TWO_SIDED ) != 0u;
		bool backSided = ( inst.flags & INSTANCE_BACK_SIDED ) != 0u;
		bool backFace = !twoSided && ( backSided ? facing : !facing );
		if ( !backFace ) {
			tHit = t;
			normal = facing ? gn : -gn;
			return true;
		}
		start = t + 0.05;
		if ( start >= tMax ) {
			return false;
		}
	}
	return false;
}

/*
====================
BounceWith

	A bounce: the speed into the surface is reversed and scaled by bounce, the speed along it loses friction
====================
*/
vec3 BounceWith( vec3 velocity, vec3 normal, float bounce, float friction ) {
	vec3 vn = dot( velocity, normal ) * normal;
	vec3 vt = velocity - vn;
	return -vn * bounce + vt * ( 1.0 - friction );
}

/*
====================
FlyWith

	Flies a bounced particle on for the given time under its gravity in steps, bouncing again up to
	maxBounces (the first bounce counts); a particle too slow to leave the surface rests on it
====================
*/
vec3 FlyWith( vec3 position, vec3 velocity, vec3 normal, float remaining, vec3 accel, float lift, uint steps,
			  uint maxBounces, float bounce, float friction, float restSpeedBase ) {
	uint bounces = 1u;
	steps = max( steps, 1u );
	float dt = remaining / float( steps );
	float restSpeed = restSpeedBase + length( accel ) * dt;
	bool resting = length( velocity ) <= restSpeed && dot( accel, normal ) <= 0.0;
	for ( uint i = 0u; i < steps * 2u && !resting && remaining > 1e-5; i++ ) {
		float h = min( dt, remaining );
		vec3 next = position + velocity * h + 0.5 * accel * h * h;
		vec3 d = next - position;
		float len = length( d );
		float tHit;
		vec3 n;
		if ( len > 1e-4 && TraceSolid( position, d / len, len + SEGMENT_OVERLAP, tHit, n ) ) {
			// the time of the hit along the chord, close enough for one step
			float f = min( tHit / len, 1.0 );
			float th = h * f;
			velocity += accel * th;
			position = position + d * f + n * lift;
			remaining -= th;
			if ( bounces >= maxBounces ) {
				break;
			}
			bounces++;
			velocity = BounceWith( velocity, n, bounce, friction );
			resting = length( velocity ) <= restSpeed && dot( accel, n ) <= 0.0;
			continue;
		}
		position = next;
		velocity += accel * h;
		remaining -= h;
	}
	return position;
}
