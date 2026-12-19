// Code Modification - Displacement Tessellation: what tess_vertices.comp and tess_indexes.comp share.
//
// A job is one surface (one static geometry of one entity in this view). Each of its base triangles is cut
// into level * level smaller triangles on a regular barycentric grid; the grid's vertexes are displaced
// along the interpolated normal by the material's height map. The output goes to reserved ranges of this
// view's dynamic pool, so every later pass (culling, visibility buffer, materials, ray tracing) draws the
// displaced copy like any other dynamic geometry.
//
// Grid vertex ( i, j ) of a base triangle ( c0, c1, c2 ): row i = 0..level from c0, j = 0..i, integer
// barycentric weights ( level - i, i - j, j ) of c0, c1, c2. Its index within the triangle's block is
// i * ( i + 1 ) / 2 + j; a triangle has ( level + 1 ) * ( level + 2 ) / 2 vertexes.
//
// Why no cracks: neighbouring triangles each make their own copy of a shared edge's vertexes. Those copies
// must come out bit identical, so a vertex on an edge is computed from the edge's two corners only, in an
// order that does not depend on the triangle (lower position first), with the same integer step count,
// and the displacement fade (below) is the same function of the edge position on both sides. Edges the
// CPU marked "pinned" (open edges, UV seams, hard normal edges: the two sides' copies of the corner
// vertexes differ) are not displaced at all, and the displacement fades in over r_vkTessEdgeFade of the
// triangle away from them and from every vertex that touches one.
#extension GL_GOOGLE_include_directive : require
#extension GL_EXT_nonuniform_qualifier : require

layout( local_size_x = 64 ) in;

const uint DRAWVERT_FLOATS = 15u;

struct TessJob {
	uvec4	src;		// static first vertex, static first index, base triangles, first topology word
	uvec4	dst;		// dynamic first vertex, dynamic first index, level, first output vertex (flattened)
	uvec4	info;		// height texture (bindless slot | sampler << 24), first output triangle (flattened), limit share (float bits), unused
	vec4	parms;		// scale, bias, edge fade (barycentric), texture lod
	vec4	heightMatrix[2];	// s, t rows: dot( row.xy, st ) + row.w (the bump stage's texture matrix)
};

layout( push_constant ) uniform TessPush {
	uint	total;		// output vertexes (vertex pass) or triangles (index pass) of all jobs
	uint	numJobs;
	uint	groupsX;	// work groups per row of the 2D dispatch
	uint	pad;
} pc;

layout( std430, set = 0, binding = 0 ) readonly buffer Jobs { TessJob jobs[]; };
layout( std430, set = 0, binding = 1 ) readonly buffer StaticVertices { float staticVertices[]; };
layout( std430, set = 0, binding = 2 ) readonly buffer StaticIndexes { uint staticIndexes[]; };
// per base triangle 4 words: pinned edges bits 0-2 and pinned corners bits 3-5, then the shortest edge at each
// corner (float bits; Code Modification - Displacement Tessellation Fixes)
layout( std430, set = 0, binding = 3 ) readonly buffer Topology { uint topology[]; };
const uint TOPOLOGY_WORDS = 4u;
layout( std430, set = 0, binding = 384 ) writeonly buffer DynamicVertices { float dynamicVertices[]; };
layout( std430, set = 0, binding = 385 ) writeonly buffer DynamicIndexes { uint dynamicIndexes[]; };

uint FlatInvocation() {
	return ( gl_WorkGroupID.y * pc.groupsX + gl_WorkGroupID.x ) * 64u + gl_LocalInvocationID.x;
}

// the job whose range holds the flattened element (jobs are sorted by their first element)
uint FindJob( uint element, bool vertexPass ) {
	uint lo = 0u, hi = pc.numJobs - 1u;
	while ( lo < hi ) {
		uint mid = ( lo + hi + 1u ) >> 1u;
		uint start = vertexPass ? jobs[mid].dst.w : jobs[mid].info.y;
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
