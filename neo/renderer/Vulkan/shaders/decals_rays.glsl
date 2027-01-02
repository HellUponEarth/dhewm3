// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Blood and bullet holes where a ray ends, so that they are in the reflections and give the bounce light their color.
// Included by gi_trace.glsl.
//
// The rays have no pixel, so they can't use the blocks of the view: they look into the cubes around the camera instead,
// which hold fewer decals each. Everything is found through one address in the constants of the bounce light, which keeps
// the binding sets of the nine ray passes as they are. The address is 0 without decals, and then a hit costs one comparison.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
#include "decal_blend.glsl"
#include "decals_common.glsl"

layout( buffer_reference, std430, buffer_reference_align = 16 ) readonly buffer RayDecalVolumes { DecalVolume volumes[]; };
layout( buffer_reference, std430, buffer_reference_align = 16 ) readonly buffer RayDecalMaterials { DecalMaterial materials[]; };
layout( buffer_reference, std430, buffer_reference_align = 8 ) readonly buffer RayDecalBlocks { uvec2 blocks[]; };
layout( buffer_reference, std430, buffer_reference_align = 4 ) readonly buffer RayDecalIndexes { uint indexes[]; };
layout( buffer_reference, std430, buffer_reference_align = 4 ) readonly buffer RayDecalRest { float xyz[]; };

// vkDecalRays_t in vk_decals.cpp
layout( buffer_reference, std430, buffer_reference_align = 16 ) readonly buffer RayDecals {
	DecalConstants		dc;
	RayDecalVolumes		volumes;
	RayDecalMaterials	materials;
	RayDecalBlocks		blocks;
	RayDecalIndexes		indexes;
	RayDecalRest		rest;
};

// not a function: a parameter can't be a readonly reference
#define RayDecalRestVertex( rest, index ) vec3( rest.xyz[( index ) * 3u], rest.xyz[( index ) * 3u + 1u], rest.xyz[( index ) * 3u + 2u] )

/*
====================
DecalsAtHit

	Albedo and emissive: linear. p0 - p2: the triangle in the space of its entity, w: barycentrics, width: of the ray in units,
	< 0: the ray stands for a whole cone, take a blurred color
====================
*/
void DecalsAtHit( uint instanceIndex, uvec3 vi, vec3 p0, vec3 p1, vec3 p2, vec3 w, vec3 worldPosition, float width, inout vec3 albedo, inout vec3 emissive ) {
	if ( ( gc.decals.x | gc.decals.y ) == 0u || ( instances[instanceIndex].flags & INSTANCE_NO_DECALS ) != 0u ) {
		return;
	}
	RayDecals rd = RayDecals( gc.decals.xy );
	uint side = rd.dc.worldSize.x;
	vec3 cube = ( worldPosition - rd.dc.worldGrid.xyz ) / rd.dc.worldGrid.w;
	if ( any( lessThan( cube, vec3( 0.0 ) ) ) || any( greaterThanEqual( cube, vec3( float( side ) ) ) ) ) {
		return;
	}
	uvec3 at = uvec3( cube );
	uvec2 block = rd.blocks.blocks[( at.z * side + at.y ) * side + at.x];
	if ( block.y == 0u ) {
		return;
	}
	bool level = ( instances[instanceIndex].flags & INSTANCE_LEVEL ) != 0u;
	uint receiver = level ? 0u : instances[instanceIndex].entity;
	if ( !level && receiver == 0u ) {
		return;
	}
	uint geometry = instances[instanceIndex].geometry;
	uint restVertex = geometries[geometry].restVertex;
	if ( restVertex != 0u ) {
		uvec3 r = vi - geometries[geometry].firstVertex + ( restVertex - 1u );
		p0 = RayDecalRestVertex( rd.rest, r.x );
		p1 = RayDecalRestVertex( rd.rest, r.y );
		p2 = RayDecalRestVertex( rd.rest, r.z );
	}
	vec3 p = p0 * w.x + p1 * w.y + p2 * w.z;
	vec3 face = cross( p2 - p0, p1 - p0 );
	face /= max( length( face ), 1e-12 );

	DecalLayer layers[3];
	for ( int i = 0; i < 3; i++ ) {
		layers[i].albedo = layers[i].normal = layers[i].specular = layers[i].rough = vec4( 0.0 );
	}
	vec3 left = vec3( 1.0 );
	bool changed = false;
	// the same as in decals_apply.comp, without the gloss and the bumps
	for ( uint i = block.y; i > 0u; i-- ) {
		DecalVolume v = rd.volumes.volumes[rd.indexes.indexes[block.x + i - 1u]];
		if ( v.receiver != receiver || ( ( v.info & DECAL_BODY ) != 0u ) != ( restVertex != 0u ) ) {
			continue;
		}
		uint m = v.info & DECAL_MATERIAL_MASK;
		vec2 st;
		vec4 covers = vec4( 0.0, 0.0, 1.0, 1.0 );
		if ( ( v.info & ( DECAL_BODY | DECAL_LEVEL ) ) == DECAL_LEVEL ) {
			covers = unpackUnorm4x8( uint( v.startTime ) );
			v.startTime = rd.dc.time;
		}
		vec4 color = DecalColor( v, rd.materials.materials[m].start, rd.materials.materials[m].end, rd.materials.materials[m].stayTime,
			rd.materials.materials[m].fadeTime, p, -dot( face, v.z.xyz / max( length( v.z.xyz ), 1e-12 ) ), rd.dc.slices.z, rd.dc.time, st );
		if ( st.x < 0.0 || any( lessThan( st, covers.xy ) ) || any( greaterThan( st, covers.zw ) ) ) {
			continue;
		}
		uint flags = rd.materials.materials[m].surface.flags;
		uint mode = rd.materials.materials[m].mode;
		bool body = ( v.info & DECAL_BODY ) != 0u;
		vec4 vertexScale = body || ( flags & SURFACE_VERTEX_COLOR ) != 0u ? color
			: ( ( flags & SURFACE_INVERSE_VERTEX_COLOR ) != 0u ? 1.0 - color : vec4( 1.0 ) );
		uint code = rd.materials.materials[m].surface.diffuseTexture;
		float lod = GI_ALBEDO_LOD;
		if ( width >= 0.0 ) {
			vec2 size = vec2( textureSize( textures2D[nonuniformEXT( code & 0xffffffu )], 0 ) );
			lod = clamp( log2( max( width * max( length( v.s.xyz ) * size.x, length( v.t.xyz ) * size.y ), 1e-3 ) ), 0.0, 12.0 );
		}
		vec4 row0 = rd.materials.materials[m].surface.diffuseMatrix[0], row1 = rd.materials.materials[m].surface.diffuseMatrix[1];
		vec2 uv = vec2( dot( row0.xy, st ) + row0.w, dot( row1.xy, st ) + row1.w );
		vec4 diffuseMap = SampleLod( code, uv, lod ) * rd.materials.materials[m].surface.diffuseColor;
		vec4 diffuse = diffuseMap * vertexScale;
		if ( ( v.info & ( DECAL_SOAKED | DECAL_BEAD | DECAL_POOL ) ) != 0u ) {
			vec2 slope;
			diffuseMap = vec4( 1.0 );
			diffuse = vec4( DecalShape( v, st, p, slope ) * color.a );
		}
		if ( mode == DECALMODE_FILTER ) {
			vec3 texel = clamp( diffuse.rgb, 0.0, 1.0 );
			if ( rd.materials.materials[m].filterSource != 0u ) {
				left *= 1.0 - texel;
			} else {
				left *= body ? mix( vec3( 1.0 ), clamp( diffuseMap.rgb, 0.0, 1.0 ), color.a ) : texel;
			}
			changed = true;
			continue;
		}
		if ( diffuse.a <= 0.0 ) {
			continue;
		}
		DecalTexels texels;
		texels.diffuse = diffuse;
		texels.specular = texels.liquidSpecular = vec3( 0.0 );
		texels.normal = vec3( 0.0, 0.0, 1.0 );
		texels.roughness = -1.0;
		texels.metalness = 0.0;
		texels.thickness = diffuseMap.rgb;
		texels.opticalDepth = rd.materials.materials[m].surface.layerScale.rgb;
		texels.adds = ( flags & SURFACE_ADDS ) != 0u;
		texels.addsLight = ( flags & SURFACE_ADDS_LINEAR ) != 0u;
		DecalLayer layer = MakeDecalLayer( texels, mode );
		if ( mode == DECALMODE_STACKED ) {
			layers[0].albedo = layers[0].albedo * ( 1.0 - layer.albedo.a ) + layer.albedo;
			layers[0].rough = layers[0].rough * ( 1.0 - layer.rough.a ) + layer.rough;
		} else {
			layers[mode].albedo = vec4( layers[mode].albedo.rgb + layer.albedo.rgb, max( layers[mode].albedo.a, layer.albedo.a ) );
			layers[mode].normal += layer.normal;	// has the weights
			layers[mode].rough = min( layers[mode].rough + layer.rough, vec4( 1.0 ) );
		}
		changed = true;
	}
	if ( !changed ) {
		return;
	}
	// the look of the blood is made for the texels of the G-buffer, which are display values
	DecalSurface surface;
	surface.albedo = vec4( ToDisplay( albedo ), 1.0 );
	surface.normal = vec3( 0.0, 0.0, 1.0 );
	surface.specular = surface.params = vec4( 0.0 );
	ApplyDecalLayer( layers[0], 0u, 0.0, 0.0, surface );
	ApplyDecalLayer( layers[1], 1u, rd.dc.joinDeepen, 0.0, surface );
	ApplyDecalLayer( layers[2], 2u, rd.dc.liquidDeepen, rd.dc.liquidBody, surface );
	albedo = ToLinear( clamp( surface.albedo.rgb * left, 0.0, 1.0 ) );
	emissive = any( lessThan( left, vec3( 1.0 ) ) ) ? ToLinear( ToDisplay( emissive ) * left ) : emissive;
}
