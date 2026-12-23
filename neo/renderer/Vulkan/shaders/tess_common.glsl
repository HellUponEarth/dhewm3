// Code Modification - Displacement Tessellation: what tess_vertices.comp and tess_indexes.comp share.
//
// Code Modification - Tessellation LOD: a surface (one static or skinned geometry of one entity in this view) is a
// record plus work items: a copy of its vertexes (displaced at the vertexes themselves), runs of base triangles drawn
// as they are, and base triangles cut into n * n smaller ones on a regular barycentric grid, n chosen per triangle
// on the CPU from its edges (vk_tessellation.cpp). The output goes to reserved ranges of this view's dynamic pool,
// so every later pass (culling, visibility buffer, materials, ray tracing) draws the displaced copy like any other
// dynamic geometry.
//
// Grid vertex ( i, j ) of a base triangle ( c0, c1, c2 ): row i = 0..n from c0, j = 0..i, integer barycentric
// weights ( n - i, i - j, j ) of c0, c1, c2. Its index within the triangle's block is i * ( i + 1 ) / 2 + j; a
// triangle has ( n + 1 ) * ( n + 2 ) / 2 vertexes.
//
// Why no cracks: neighbouring triangles each make their own copy of a shared edge's vertexes, possibly with
// different n. Each edge has its own level e (the same for both triangles, e <= n), and a grid vertex k steps of n
// along the edge snaps to step round( k e / n ) of e: both triangles end up with exactly the e + 1 points of the
// edge (the small triangles in between collapse to nothing). A point on an edge is computed from the edge's two
// canonical end vertexes only (the same two for both triangles, ordered by position on the CPU), with the same
// integer step, and a corner from its welded representative vertex only, so both copies come out bit identical:
// the height map is read at the same place and mip, the fades use the same numbers. Edges the CPU marked "pinned"
// (open borders, hard edges) are not displaced, and the displacement fades in over r_vkTessFadeUnits away from them
// and from every corner that touches one.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require

layout( local_size_x = 64 ) in;

const uint DRAWVERT_FLOATS = 15u;

struct TessSurface {
	uvec4	src;		// static first vertex, static first index, source vertexes, first topology word
	uvec4	dst;		// first output vertex (flattened), first output triangle (flattened), height texture (bindless slot | sampler << 24), flags
	vec4	parms;		// scale, bias, edge fade (world units), limit share of the shortest edge
	vec4	eye;		// eye in object space, distance where the displacement has faded out
	vec4	lod;		// height map texels per st unit, world units per target segment at distance 1, high pass mips, unused
	vec4	heightMatrix[2];	// s, t rows: dot( row.xy, st ) + row.w (the bump stage's texture matrix)
	uvec4	vertexWords;	// first per vertex topology word, unused
};

const uint SURFACE_HIGHPASS = 1u;

struct TessItem {
	uvec4	a;		// surface | type << 24, base triangle, levels ( n | e0 << 8 | e1 << 16 | e2 << 24 ) or count, first output vertex
	uvec4	b;		// first output triangle, unused
};

const uint ITEM_COPY = 0u;
const uint ITEM_RUN = 1u;
const uint ITEM_GRID = 2u;

layout( push_constant ) uniform TessPush {
	uint	total;		// output vertexes (vertex pass) or triangles (index pass) of all items
	uint	numItems;
	uint	groupsX;	// work groups per row of the 2D dispatch
	uint	vertexBase;	// the tessellation area's first vertex / index in the dynamic pool
	uint	indexBase;
	uint	pad0;
	uint	pad1;
	uint	pad2;
} pc;

layout( std430, set = 0, binding = 0 ) readonly buffer Items { TessItem items[]; };
layout( std430, set = 0, binding = 1 ) readonly buffer StaticVertices { float staticVertices[]; };
layout( std430, set = 0, binding = 2 ) readonly buffer StaticIndexes { uint staticIndexes[]; };
// per base triangle TRI_WORDS: pinned edge bits 0-2, then edge c's two canonical vertexes (relative) at 1 + 2c,
// 2 + 2c; then per vertex VERT_WORDS: welded representative | pinned << 31, shortest edge, st units per world unit
layout( std430, set = 0, binding = 3 ) readonly buffer Topology { uint topology[]; };
const uint TRI_WORDS = 8u;
const uint VERT_WORDS = 4u;
layout( std430, set = 0, binding = 4 ) readonly buffer Surfaces { TessSurface surfaces[]; };
layout( std430, set = 0, binding = 384 ) writeonly buffer DynamicVertices { float dynamicVertices[]; };
layout( std430, set = 0, binding = 385 ) writeonly buffer DynamicIndexes { uint dynamicIndexes[]; };

uint FlatInvocation() {
	return ( gl_WorkGroupID.y * pc.groupsX + gl_WorkGroupID.x ) * 64u + gl_LocalInvocationID.x;
}

// the last item whose range starts at or before the flattened element (items are sorted by both starts; items
// without vertexes or triangles share their start with the next one, so the last match is the one that has it)
uint FindItem( uint element, bool vertexPass ) {
	uint lo = 0u, hi = pc.numItems - 1u;
	while ( lo < hi ) {
		uint mid = ( lo + hi + 1u ) >> 1u;
		uint start = vertexPass ? items[mid].a.w : items[mid].b.x;
		if ( start <= element ) {
			lo = mid;
		} else {
			hi = mid - 1u;
		}
	}
	return lo;
}

uint VertsPerTriangle( uint level ) {
	return ( level + 1u ) * ( level + 2u ) / 2u;
}

// row and column of grid vertex k of a triangle block
uvec2 GridVertex( uint k ) {
	uint i = uint( floor( ( sqrt( 8.0 * float( k ) + 1.0 ) - 1.0 ) * 0.5 ) );
	// float rounding near perfect squares: correct by one either way
	if ( i * ( i + 1u ) / 2u > k ) {
		i--;
	} else if ( ( i + 1u ) * ( i + 2u ) / 2u <= k ) {
		i++;
	}
	return uvec2( i, k - i * ( i + 1u ) / 2u );
}
// End of Code Modification - Displacement Tessellation
