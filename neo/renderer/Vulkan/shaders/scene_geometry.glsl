// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the clusters and their triangles, for the mesh shaders that draw them into the visibility buffer and the compute
// passes that read it. After visbuffer_common.glsl.

layout( std430, set = 0, binding = 3 ) readonly buffer MeshletVertices { uint meshletVertices[]; };
layout( std430, set = 0, binding = 4 ) readonly buffer MeshletTriangles { uint meshletTriangles[]; };
layout( std430, set = 0, binding = 5 ) readonly buffer StaticVertices { float staticVertices[]; };
layout( std430, set = 0, binding = 6 ) readonly buffer DynamicVertices { float dynamicVertices[]; };
layout( std430, set = 0, binding = 7 ) readonly buffer StaticIndexes { uint staticIndexes[]; };
layout( std430, set = 0, binding = 8 ) readonly buffer DynamicIndexes { uint dynamicIndexes[]; };
layout( std430, set = 0, binding = 9 ) readonly buffer Clusters { Cluster clusters[]; };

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
