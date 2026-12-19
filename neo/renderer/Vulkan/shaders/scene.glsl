// Code Modification - Vulkan Renderer: GPU scene structures (std430). Mirrors vkGpuGeometry_t and
// vkGpuInstance_t in vk_local.h; change both together.

struct Geometry {
	uint	firstVertex;	// in the static pool, or this frame's dynamic pool (GEOMETRY_DYNAMIC)
	uint	numVerts;
	uint	firstIndex;
	uint	numIndexes;
	vec3	boundsMin;		// object space
	uint	flags;
	vec3	boundsMax;
	uint	pad;
};

const uint GEOMETRY_DYNAMIC			= 1u;

struct Instance {
	vec4	model[3];		// rows of the object to world matrix
	vec4	prevModel[3];	// last frame's
	uint	geometry;
	uint	material;		// material decl index
	uint	flags;
	uint	entity;			// render entity index + 1, 0 = world
};

const uint INSTANCE_OPAQUE			= 1u;
const uint INSTANCE_PERFORATED		= 2u;
const uint INSTANCE_TRANSLUCENT		= 4u;
const uint INSTANCE_WEAPON			= 8u;
const uint INSTANCE_MODEL_HACK		= 16u;
const uint INSTANCE_NO_SHADOWS		= 32u;

vec3 TransformPoint( const vec4 rows[3], vec3 p ) {
	return vec3( dot( rows[0].xyz, p ) + rows[0].w, dot( rows[1].xyz, p ) + rows[1].w, dot( rows[2].xyz, p ) + rows[2].w );
}

// world space box of an object space box (Arvo: center moves with the matrix, extents with |matrix|)
void TransformBounds( const vec4 rows[3], vec3 bmin, vec3 bmax, out vec3 center, out vec3 extents ) {
	vec3 c = ( bmin + bmax ) * 0.5;
	vec3 e = ( bmax - bmin ) * 0.5;
	center = TransformPoint( rows, c );
	extents = vec3( dot( abs( rows[0].xyz ), e ), dot( abs( rows[1].xyz ), e ), dot( abs( rows[2].xyz ), e ) );
}
// End of Code Modification - Vulkan Renderer
