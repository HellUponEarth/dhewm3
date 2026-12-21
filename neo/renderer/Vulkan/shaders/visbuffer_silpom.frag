#version 460
// Code Modification - SilPOM: visibility buffer of the SilPOM prisms (visbuffer_silpom.mesh). The view ray
// enters the prism at this fragment; it is marched through the height field in prism space up to where
// it leaves the prism. A hit writes the triangle's ID and the depth of the hit point, so the depth test,
// the HZB, the material pass and everything after see the displaced surface. A ray that leaves the prism
// above the height field is discarded: that is the silhouette, and the next surface behind shows through.
// Depth only grows (the hit is behind the face), which keeps early depth rejection (depth_greater).
#extension GL_EXT_mesh_shader : require
#extension GL_GOOGLE_include_directive : require

#include "visbuffer_common.glsl"

#define NUM_SAMPLERS 36
layout( set = 0, binding = 128 ) uniform sampler samplers[NUM_SAMPLERS];
layout( set = 1, binding = 0 ) uniform texture2D textures2D[];
#include "silpom_common.glsl"

layout( push_constant ) uniform DrawParms {
	uint	phase;
	uint	list;
	uint	steps;		// minimum | maximum << 16 (r_vkSilPOMSteps)
	uint	pad;
} parms;

layout( location = 0 ) perprimitiveEXT flat in uint inId;
layout( location = 1 ) perprimitiveEXT flat in uint inHeight;
layout( location = 2 ) perprimitiveEXT flat in vec4 inEyePrism;	// w: the depth in world units
layout( location = 3 ) perprimitiveEXT flat in vec4 inEyeUV;	// z: the prism height of the polygon (bias)
layout( location = 4 ) in vec3 inPrism;
layout( location = 5 ) in vec2 inUV;
layout( location = 6 ) in vec3 inWorld;

layout( location = 0 ) out uint outId;
layout( depth_greater ) out float gl_FragDepth;

void main() {
	// the ray from the eye through this fragment, parameter s: 0 at the eye, 1 here
	vec3 dq = inPrism - inEyePrism.xyz;
	vec2 duv = inUV - inEyeUV.xy;
	float s0 = 1.0, s1 = 1e30;
	SilPomClipRay( inEyePrism.xyz, dq, true, s0, s1 );
	// the fragment's own face bounds the ray from the start; rounding may put the entry a hair later
	float tEnd = s1 - 1.0;
	if ( tEnd < 0.0 ) {
		tEnd = 0.0;
	}
	// texture footprint of the entry point: the screen space derivatives of its coordinates
	vec2 gx = dFdx( inUV ), gy = dFdy( inUV );
	// more samples at grazing angles: the cosine between the ray and the face normal (prism height times
	// the depth is the distance along the normal)
	vec3 dWorld = inWorld - view.viewOrigin.xyz;
	float cosine = abs( dq.z ) * inEyePrism.w / max( length( dWorld ), 1e-6 );
	int steps = SilPomSteps( cosine, parms.steps & 0xffffu, parms.steps >> 16u );
	float t;
	if ( !SilPomMarch( inHeight, inPrism, dq, inUV, duv, tEnd, gx, gy, steps, t ) ) {
		// Code Modification - SilPOM: a miss is a silhouette only where the ray leaves the prism above the
		// polygon's own plane (outward relief, r_vkSilPOMOutward): past that, the eye really sees what lies
		// behind. A ray that leaves through a side wall below the plane goes on under the neighbor
		// triangle's polygon: the neighbor's prism draws that side wall from its own side and finds the hit.
		// Discarding here opened holes where there is no SilPOM neighbor (open edges, corners, faces next to
		// flat ones); stopping on the wall drew smears and stairs along every triangle edge, because the
		// wall is nearer than the neighbor's hit and won the depth test. So the ray goes on, unbounded by
		// the sides, to the bottom of the relief (height 0): always behind whatever the neighbor finds, and
		// it closes the surface where there is none.
		if ( inPrism.z + dq.z * tEnd > inEyeUV.z + 1e-3 || dq.z >= 0.0 ) {
			discard;
		}
		t = -inPrism.z / dq.z;
		// End of Code Modification - SilPOM
	}
	vec3 world = inWorld + dWorld * t;
	vec4 clip = view.viewProj * vec4( world, 1.0 );
	gl_FragDepth = max( clip.z / clip.w, gl_FragCoord.z );
	outId = inId;
}
// End of Code Modification - SilPOM
