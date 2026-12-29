// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// what the compute material passes share: the scene's
// vertex data, the material inputs, bindless texture sampling with explicit gradients, and the
// reconstruction of a visibility buffer pixel (triangle, perspective correct barycentrics and their
// screen space derivatives). Compute shaders have no hardware derivatives, so the texture gradients come
// from the triangle itself.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require

#include "visbuffer_common.glsl"

layout( std430, set = 0, binding = 3 ) readonly buffer MeshletVertices { uint meshletVertices[]; };
layout( std430, set = 0, binding = 4 ) readonly buffer MeshletTriangles { uint meshletTriangles[]; };
layout( std430, set = 0, binding = 5 ) readonly buffer StaticVertices { float staticVertices[]; };
layout( std430, set = 0, binding = 6 ) readonly buffer DynamicVertices { float dynamicVertices[]; };
layout( std430, set = 0, binding = 7 ) readonly buffer StaticIndexes { uint staticIndexes[]; };
layout( std430, set = 0, binding = 8 ) readonly buffer DynamicIndexes { uint dynamicIndexes[]; };
layout( std430, set = 0, binding = 9 ) readonly buffer Clusters { Cluster clusters[]; };
layout( std430, set = 0, binding = 10 ) readonly buffer Surfaces { Surface surfaces[]; };

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];

#include "vertex_format.glsl"

struct Vertex {
	vec3	position;	// object space
	vec2	st;
	vec3	normal;
	vec3	tangent0;	// along s
	vec3	tangent1;	// along t
	vec4	color;
};

/*
====================
VertexFloat
====================
*/
float VertexFloat( bool dynamicPool, uint index ) {
	return dynamicPool ? dynamicVertices[index] : staticVertices[index];
}

/*
====================
GeometryIndex
====================
*/
uint GeometryIndex( bool dynamicPool, uint index ) {
	return dynamicPool ? dynamicIndexes[index] : staticIndexes[index];
}

/*
====================
LoadVertex
====================
*/
Vertex LoadVertex( bool dynamicPool, uint vertexIndex ) {
	uint b = vertexIndex * SCENE_VERTEX_WORDS;
	Vertex v;
	v.position = vec3( VertexFloat( dynamicPool, b ), VertexFloat( dynamicPool, b + 1u ), VertexFloat( dynamicPool, b + 2u ) );
	v.st = vec2( VertexFloat( dynamicPool, b + 3u ), VertexFloat( dynamicPool, b + 4u ) );
	if ( PACKED_SCENE ) {
		v.normal = UnpackDirection( VertexFloat( dynamicPool, b + 5u ) );
		v.tangent0 = UnpackDirection( VertexFloat( dynamicPool, b + 6u ) );
		v.tangent1 = UnpackDirection( VertexFloat( dynamicPool, b + 7u ) );
	} else {
		v.normal = vec3( VertexFloat( dynamicPool, b + 5u ), VertexFloat( dynamicPool, b + 6u ), VertexFloat( dynamicPool, b + 7u ) );
		v.tangent0 = vec3( VertexFloat( dynamicPool, b + 8u ), VertexFloat( dynamicPool, b + 9u ), VertexFloat( dynamicPool, b + 10u ) );
		v.tangent1 = vec3( VertexFloat( dynamicPool, b + 11u ), VertexFloat( dynamicPool, b + 12u ), VertexFloat( dynamicPool, b + 13u ) );
	}
	v.color = unpackUnorm4x8( floatBitsToUint( VertexFloat( dynamicPool, b + SCENE_COLOR_WORD ) ) );
	return v;
}

/*
====================
TriangleVertexes

	the three vertexes (pool indexes) of triangle tri of a visibility buffer cluster entry
====================
*/
uvec3 TriangleVertexes( Cluster cluster, Geometry geo, uint tri ) {
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uvec3 local;
	if ( ( geo.flags & GEOMETRY_LINEAR ) != 0u ) {
		uint first = geo.firstIndex + ( cluster.meshlet * LINEAR_TRIS + tri ) * 3u;
		local = uvec3( GeometryIndex( dynamicPool, first ), GeometryIndex( dynamicPool, first + 1u ), GeometryIndex( dynamicPool, first + 2u ) );
	} else {
		Meshlet m = meshlets[geo.firstMeshlet + cluster.meshlet];
		uint packed = meshletTriangles[m.triangleOffset + tri];
		uvec3 corner = uvec3( packed & 0xffu, ( packed >> 8u ) & 0xffu, ( packed >> 16u ) & 0xffu );
		local = uvec3( meshletVertices[m.vertexOffset + corner.x], meshletVertices[m.vertexOffset + corner.y], meshletVertices[m.vertexOffset + corner.z] );
	}
	return local + uvec3( geo.firstVertex );
}

// perspective correct barycentrics of a pixel and their change per pixel step in x and y
struct Barycentrics {
	vec3	lambda;
	vec3	ddx;
	vec3	ddy;
};

/*
====================
ComputeBarycentrics

	clip: the three clip space vertexes; ndc: the pixel center; pixelToNdc: d(ndc) per pixel in x and y
	(y is negative: pixel rows go down, clip space y goes up). Barycentrics are linear in screen space
	when divided by w, so the 1/w weighted screen space barycentrics are interpolated and divided by the
	interpolated 1/w, for the pixel and for its right and lower neighbors.
====================
*/
Barycentrics ComputeBarycentrics( vec4 clip0, vec4 clip1, vec4 clip2, vec2 ndc, vec2 pixelToNdc ) {
	vec3 invW = 1.0 / vec3( clip0.w, clip1.w, clip2.w );
	vec2 p0 = clip0.xy * invW.x;
	vec2 p1 = clip1.xy * invW.y;
	vec2 p2 = clip2.xy * invW.z;
	// screen space barycentrics as a linear function of ndc: b(ndc) = b0 + gx * dx + gy * dy (from p0)
	float area = ( p1.x - p0.x ) * ( p2.y - p0.y ) - ( p1.y - p0.y ) * ( p2.x - p0.x );
	float invArea = abs( area ) > 1e-20 ? 1.0 / area : 0.0;
	vec3 gx = vec3( p1.y - p2.y, p2.y - p0.y, p0.y - p1.y ) * invArea;
	vec3 gy = vec3( p2.x - p1.x, p0.x - p2.x, p1.x - p0.x ) * invArea;
	// the same per 1/w weighted corner, which is what interpolates linearly in screen space
	vec3 wgx = gx * invW;
	vec3 wgy = gy * invW;
	vec2 d = ndc - p0;
	vec3 h = vec3( invW.x, 0.0, 0.0 ) + wgx * d.x + wgy * d.y;	// unnormalized, sums to the interpolated 1/w
	vec3 hx = h + wgx * pixelToNdc.x;
	vec3 hy = h + wgy * pixelToNdc.y;
	Barycentrics b;
	b.lambda = h / dot( h, vec3( 1.0 ) );
	b.ddx = hx / dot( hx, vec3( 1.0 ) ) - b.lambda;
	b.ddy = hy / dot( hy, vec3( 1.0 ) ) - b.lambda;
	return b;
}

// MIP feedback for the texture streaming (ImageStreaming.cpp, vk_stream.cpp).
// The material passes define STREAM_FEEDBACK and set streamSample for one pixel in 64 (rotating each frame).
// Per bindless slot the buffer keeps the largest texture size a sample wanted: the size at which one texel
// covers one pixel along the gradient's minor axis (what anisotropic filtering reads, at most 16:1), stored
// as 1 + log2 so that 0 means "not sampled". Gradients are in normalized texture coordinates, so the result
// doesn't depend on how many levels of the texture are resident.
#ifdef STREAM_FEEDBACK
layout( std430, set = 0, binding = 392 ) buffer StreamFeedback { uint streamFeedback[]; };
bool streamSample = false;

/*
====================
StreamFeedbackWrite
====================
*/
void StreamFeedbackWrite( uint slot, vec2 dx, vec2 dy ) {
	if ( slot >= uint( streamFeedback.length() ) ) {
		return;
	}
	float lx = dot( dx, dx ), ly = dot( dy, dy );
	float major = max( lx, ly );
	float minor = max( min( lx, ly ), major * ( 1.0 / 256.0 ) );
	float wantLog2 = -0.5 * log2( max( minor, 1.0e-12 ) );
	uint v = uint( clamp( ceil( wantLog2 ), 0.0, 15.0 ) ) + 1u;
	atomicMax( streamFeedback[slot], v );
}
#endif

/*
====================
SampleTexture
====================
*/
vec4 SampleTexture( uint code, vec2 uv, vec2 dx, vec2 dy ) {
	uint slot = code & 0xffffffu;
	uint samplerIndex = min( code >> 24u, uint( NUM_SAMPLERS - 1 ) );
#ifdef STREAM_FEEDBACK
	if ( streamSample ) {
		StreamFeedbackWrite( slot, dx, dy );
	}
#endif
	return textureGrad( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), uv, dx, dy );
}

/*
====================
TransformST

	a stage's texture matrix applied to coordinates and to their gradients
====================
*/
vec2 TransformST( const vec4 rows[2], vec2 st ) {
	return vec2( dot( rows[0].xy, st ) + rows[0].w, dot( rows[1].xy, st ) + rows[1].w );
}

/*
====================
TransformGradient
====================
*/
vec2 TransformGradient( const vec4 rows[2], vec2 d ) {
	return vec2( dot( rows[0].xy, d ), dot( rows[1].xy, d ) );
}

/*
====================
TransformVector
====================
*/
vec3 TransformVector( const vec4 rows[3], vec3 v ) {
	return vec3( dot( rows[0].xyz, v ), dot( rows[1].xyz, v ), dot( rows[2].xyz, v ) );
}

/*
====================
OctWrap

	octahedral normal encoding into [0, 1]^2
====================
*/
vec2 OctWrap( vec2 v ) {
	return ( 1.0 - abs( v.yx ) ) * vec2( v.x >= 0.0 ? 1.0 : -1.0, v.y >= 0.0 ? 1.0 : -1.0 );
}

/*
====================
EncodeNormal
====================
*/
vec2 EncodeNormal( vec3 n ) {
	n /= abs( n.x ) + abs( n.y ) + abs( n.z );
	vec2 e = n.z >= 0.0 ? n.xy : OctWrap( n.xy );
	return e * 0.5 + 0.5;
}

/*
====================
DecodeNormal
====================
*/
vec3 DecodeNormal( vec2 e ) {
	e = e * 2.0 - 1.0;
	vec3 n = vec3( e, 1.0 - abs( e.x ) - abs( e.y ) );
	float t = clamp( -n.z, 0.0, 1.0 );
	n.x += n.x >= 0.0 ? -t : t;
	n.y += n.y >= 0.0 ? -t : t;
	return normalize( n );
}

/*
====================
SafeNormalize
====================
*/
vec3 SafeNormalize( vec3 v ) {
	float l = dot( v, v );
	return l > 1e-20 ? v * inversesqrt( l ) : v;
}

/*
====================
DecodeNormalMap

	Doom 3 normal maps keep x in alpha (RXGB), see interaction.vfp
====================
*/
vec3 DecodeNormalMap( vec4 texel ) {
	return vec3( texel.a, texel.g, texel.b ) * 2.0 - 1.0;
}

/*
====================
Luminance
====================
*/
float Luminance( vec3 c ) {
	return dot( c, vec3( 0.2126, 0.7152, 0.0722 ) );
}
