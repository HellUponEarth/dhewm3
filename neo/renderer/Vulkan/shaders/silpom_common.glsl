// Code Modification - SilPOM: silhouette parallax occlusion mapping, shared by the visibility buffer
// (visbuffer_silpom.mesh / .frag), the material pass (material_eval.glsl) and the deferred lighting pass
// (lighting.comp). See vk_silpom.cpp for the design.
//
// Prism space: every triangle of a SilPOM surface owns the volume between its plane moved down by
// bias * depth and up by ( 1 - bias ) * depth along its face normal. A point of that volume has the
// coordinates ( b1, b2, h ): b1 and b2 are the barycentric weights of vertexes 1 and 2 (vertex 0 has
// 1 - b1 - b2) and h the height, 0 at the bottom and 1 at the top. World and prism space are related by
// an affine map, so straight lines stay straight, a plane keeps its sides and a ray's parameter is the
// same in both spaces. That is what lets the passes march the height field in prism space and still
// write world space depth, and lets the mesh shader cull the prism's faces by the eye's prism position.
// The height map is sampled at uv0 + b1 * du1 + b2 * du2 (the bump map's texture space), white = high.
//
// The including shader declares samplers[NUM_SAMPLERS] (binding 128) and textures2D[] (set 1) first.
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require

struct SilPomFrame {
	vec3	origin;		// world position of prism coordinates ( 0, 0, 0 )
	vec3	e1;			// world vector of b1 = 1 (vertex 1 - vertex 0)
	vec3	e2;			// world vector of b2 = 1 (vertex 2 - vertex 0)
	vec3	e3;			// world vector of h = 1 (face normal * depth)
	mat3	toPrism;	// world vector -> prism vector (inverse of e1, e2, e3)
	vec2	uv0;		// height map coordinates of vertex 0
	vec2	du1;		// uv of vertex 1 - uv of vertex 0
	vec2	du2;
	bool	valid;		// false for degenerate triangles: drawn flat
};

// barycentric tolerance at the prism's side walls: neighbors' prisms overlap by this much, so rounding in
// two frames built from different corners never opens a crack between them
const float SILPOM_EDGE_EPSILON = 1e-4;

// w0..w2: world positions; uv0..uv2: height map coordinates; normalHint: any vector on the drawn side
// (the vertex normals' sum); depth: world units from h = 0 to 1; bias: the h that lies on the polygon
SilPomFrame SilPomBuildFrame( vec3 w0, vec3 w1, vec3 w2, vec2 uv0, vec2 uv1, vec2 uv2, vec3 normalHint, float depth, float bias ) {
	SilPomFrame f;
	f.e1 = w1 - w0;
	f.e2 = w2 - w0;
	vec3 n = cross( f.e1, f.e2 );
	float area2 = length( n );
	f.valid = area2 > 1e-8 && depth > 1e-4;
	n = area2 > 0.0 ? n / area2 : vec3( 0.0, 0.0, 1.0 );
	if ( dot( n, normalHint ) < 0.0 ) {
		n = -n;
	}
	f.e3 = n * depth;
	f.origin = w0 - f.e3 * bias;
	f.toPrism = f.valid ? inverse( mat3( f.e1, f.e2, f.e3 ) ) : mat3( 1.0 );
	f.uv0 = uv0;
	f.du1 = uv1 - uv0;
	f.du2 = uv2 - uv0;
	return f;
}

vec3 SilPomToPrism( SilPomFrame f, vec3 world ) {
	return f.toPrism * ( world - f.origin );
}

vec3 SilPomToWorld( SilPomFrame f, vec3 q ) {
	return f.origin + f.e1 * q.x + f.e2 * q.y + f.e3 * q.z;
}

vec2 SilPomUV( SilPomFrame f, vec3 q ) {
	return f.uv0 + f.du1 * q.x + f.du2 * q.y;
}

// the barycentric weights ( vertex 0, 1, 2 ) of a prism position
vec3 SilPomLambda( vec3 q ) {
	return vec3( 1.0 - q.x - q.y, q.x, q.y );
}

// clips the parameter range [t0, t1] of the ray q0 + t * d to the half space a . q + c >= 0
void SilPomClipHalfSpace( vec3 q0, vec3 d, vec3 a, float c, inout float t0, inout float t1 ) {
	float f0 = dot( a, q0 ) + c;
	float fd = dot( a, d );
	if ( abs( fd ) < 1e-12 ) {
		if ( f0 < 0.0 ) {
			t0 = 1e30;		// parallel and outside: empty
		}
		return;
	}
	float t = -f0 / fd;
	if ( fd > 0.0 ) {
		t0 = max( t0, t );
	} else {
		t1 = min( t1, t );
	}
}

// the part [t0, t1] of a ray that lies inside the prism (empty when t0 >= t1); sides: false leaves the
// side walls out (only the bottom and top bound the ray)
void SilPomClipRay( vec3 q0, vec3 d, bool sides, inout float t0, inout float t1 ) {
	SilPomClipHalfSpace( q0, d, vec3( 0.0, 0.0, 1.0 ), 0.0, t0, t1 );		// h >= 0
	SilPomClipHalfSpace( q0, d, vec3( 0.0, 0.0, -1.0 ), 1.0, t0, t1 );		// h <= 1
	if ( sides ) {
		SilPomClipHalfSpace( q0, d, vec3( 1.0, 0.0, 0.0 ), SILPOM_EDGE_EPSILON, t0, t1 );		// b1 >= 0
		SilPomClipHalfSpace( q0, d, vec3( 0.0, 1.0, 0.0 ), SILPOM_EDGE_EPSILON, t0, t1 );		// b2 >= 0
		SilPomClipHalfSpace( q0, d, vec3( -1.0, -1.0, 0.0 ), 1.0 + SILPOM_EDGE_EPSILON, t0, t1 );	// b0 >= 0
	}
}

// height map value (red channel, white = high) with explicit gradients: the passes sample inside loops
// and compute shaders, where implicit derivatives don't exist
float SilPomHeight( uint code, vec2 uv, vec2 dx, vec2 dy ) {
	uint slot = code & 0xffffffu;
	uint samplerIndex = min( code >> 24u, uint( NUM_SAMPLERS - 1 ) );
	return textureGrad( sampler2D( textures2D[nonuniformEXT( slot )], samplers[nonuniformEXT( samplerIndex )] ), uv, dx, dy ).r;
}

// steps of a march: grazing rays cross more height map texels per unit of height, so they get more
// samples; cosine: |cos| of the angle between the ray and the face normal
int SilPomSteps( float cosine, uint minSteps, uint maxSteps ) {
	return int( mix( float( maxSteps ), float( minSteps ), clamp( cosine, 0.0, 1.0 ) ) + 0.5 );
}

// the first point of the ray q0 + t * dq, t in [0, tEnd], at or below the height field (relief mapping:
// a linear search, then the secant method between the last sample above and the first below). uv0 / duv
// are the ray's height map coordinates at t = 0 and per unit of t. Returns false when the ray leaves
// the range above the height field (a silhouette).
bool SilPomMarch( uint code, vec3 q0, vec3 dq, vec2 uv0, vec2 duv, float tEnd, vec2 gx, vec2 gy, int steps, out float tHit ) {
	tHit = 0.0;
	float prevT = 0.0;
	float prevF = q0.z - SilPomHeight( code, uv0, gx, gy );
	if ( prevF <= 0.0 ) {
		return true;	// entered through a side wall below the surface: the side of a raised part
	}
	steps = max( steps, 1 );
	for ( int i = 1; i <= steps; i++ ) {
		float t = tEnd * float( i ) / float( steps );
		float f = q0.z + dq.z * t - SilPomHeight( code, uv0 + duv * t, gx, gy );
		if ( f <= 0.0 ) {
			// secant refinement, kept inside the bracket
			float a = prevT, fa = prevF, b = t, fb = f;
			for ( int j = 0; j < 3; j++ ) {
				float m = a + ( b - a ) * fa / max( fa - fb, 1e-12 );
				float fm = q0.z + dq.z * m - SilPomHeight( code, uv0 + duv * m, gx, gy );
				if ( fm > 0.0 ) {
					a = m;
					fa = fm;
				} else {
					b = m;
					fb = fm;
				}
			}
			tHit = b;
			return true;
		}
		prevT = t;
		prevF = f;
	}
	return false;
}

// self shadowing of a point on the height field towards a light: how much of the light passes the
// height field between the point and the top of the prism (1 lit, 0 blocked). q0 / uv0: the point; dq /
// duv: the direction to the light per unit of t. The side walls don't bound the ray: past them it
// continues over the neighbors, which share the plane and the mapping on brush walls and floors.
// softness: occlusion per unit of height that a sample lies under the surface (larger = harder); blockers
// further along the ray count less, which widens the penumbra with the distance like an area light's.
// jitter (0..1, per pixel and frame) moves the samples within their steps: fixed sample positions turn into
// bands across the surface wherever a blocker falls between two samples, jittered ones into a fine noise the
// temporal filter removes. tolerance: height a sample must lie under the ray to count, so the texture
// filtering of the height map around the start can't shadow the surface it starts on (acne).
float SilPomSelfShadow( uint code, vec3 q0, vec3 dq, vec2 uv0, vec2 duv, vec2 gx, vec2 gy, int steps, float softness,
	float jitter, float tolerance ) {
	if ( dq.z <= 1e-6 ) {
		return 0.0;		// the light is at or below the plane of the face
	}
	float tEnd = ( 1.0 - q0.z ) / dq.z;		// where the ray leaves through the top
	if ( tEnd <= 0.0 ) {
		return 1.0;
	}
	steps = max( steps, 1 );
	float occlusion = 0.0;
	for ( int i = 0; i < steps; i++ ) {
		float frac = ( float( i ) + jitter ) / float( steps );
		float t = tEnd * frac;
		float under = SilPomHeight( code, uv0 + duv * t, gx, gy ) - ( q0.z + dq.z * t ) - tolerance;
		if ( under > 0.0 ) {
			occlusion = max( occlusion, under * softness * ( 1.0 - frac ) );
			if ( occlusion >= 1.0 ) {
				break;
			}
		}
	}
	return 1.0 - clamp( occlusion, 0.0, 1.0 );
}
// End of Code Modification - SilPOM
