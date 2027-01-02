// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// How a decal becomes part of the surface below it. Shared by the decals drawn as meshes (decal.frag and gbuffer_update.comp)
// and the ones drawn as boxes (decals_apply.comp), so that both look the same: change the look of blood here.
//
// A decal's layer is added to the layers of the decals before it, then the sum goes onto the surface. There are three kinds:
//   0 stacked: covers what is below, premultiplied by its coverage
//   1 joined: weighted sums, overlapping decals become one layer
//   2 liquid: the same, but the color is a sum of optical depths that tints the surface (blood)

struct DecalLayer {
	vec4	albedo;		// premultiplied rgb (2: optical depths), coverage
	vec4	normal;		// world normal * weight, weight
	vec4	specular;	// premultiplied rgb, coverage (1 and 2: roughness * weight)
	vec4	rough;		// roughness and metalness * coverage, 1 = has colors to add as light, coverage (1 and 2: how much lies here / 8)
};

struct DecalSurface {
	vec4	albedo;		// the G-buffer's texels
	vec3	normal;
	vec4	specular;
	vec4	params;
};

// the inputs of one decal at a pixel, vertex colors and fading already in diffuse and specular
struct DecalTexels {
	vec4	diffuse;
	vec3	specular;
	vec3	normal;
	float	roughness;		// negative = the surface keeps its own
	float	metalness;
	vec3	thickness;		// 2: diffuse map without fading
	vec3	liquidSpecular;	// 2: a fading decal loses coverage only, its reflectance stays the liquid's
	vec3	opticalDepth;	// 2: of a full layer
	bool	adds;			// 0: SURFACE_ADDS
	bool	addsLight;		// 0: SURFACE_ADDS_LINEAR
};

/*
====================
MakeDecalLayer
====================
*/
DecalLayer MakeDecalLayer( DecalTexels d, uint join ) {
	DecalLayer layer;
	float coverage = clamp( d.diffuse.a, 0.0, 1.0 );
	// Joined Decals: wet decals are added up, weighted by a high power of their coverage, and
	// ApplyDecalLayer() divides by the weights. Coverage stands for the thickness of the blood: where the rim
	// of one splat lies on the middle of another, the thicker one decides color and normal, so the inner rims
	// disappear and the splats run together into one pool. The small linear part keeps the weight of nearly
	// transparent pixels representable in half floats.
	if ( join != 0u ) {
		float c2 = coverage * coverage;
		float c4 = c2 * c2;
		float weight = c4 * c4 * c4 + coverage * 0.001;
		vec3 specular = d.specular;
		layer.albedo = vec4( clamp( d.diffuse.rgb, 0.0, 1.0 ) * weight, coverage );	// alpha: blended with max
		// Decal Transmittance: the diffuse map is the liquid's thickness. The light that is left,
		// mix( 1, 2 ^ -depth, coverage ), multiplies the surface's albedo; its logarithms add up, so overlapping
		// splats give the product in any order. At least 1/65536 is left, so green and blue
		// stay at 0 after r_vkLiquidMinLight has shrunk the depths.
		if ( join == 2u ) {
			vec3 left = mix( vec3( 1.0 ), exp2( -d.opticalDepth * clamp( d.thickness, 0.0, 1.0 ) ), coverage );
			layer.albedo.rgb = -log2( max( left, vec3( 1.0 / 65536.0 ) ) );
			specular = d.liquidSpecular;
		}
		layer.normal = vec4( d.normal * weight, weight );
		layer.specular = vec4( clamp( specular, 0.0, 1.0 ), clamp( d.roughness, 0.0, 1.0 ) ) * weight;
		layer.rough = vec4( coverage * 0.125 );	// how much blood lies here, up to 8 full layers
		return layer;
	}
	// Letters and logos on a black background: colors without coverage, so the blending only adds them
	if ( d.adds ) {
		layer.albedo = vec4( clamp( d.diffuse.rgb, 0.0, 1.0 ), 0.0 );
		layer.specular = vec4( clamp( d.specular, 0.0, 1.0 ), 0.0 );
		layer.normal = vec4( 0.0 );
		layer.rough = vec4( 0.0, 0.0, d.addsLight ? 1.0 : 0.0, 0.0 );
		return layer;
	}
	layer.albedo = vec4( clamp( d.diffuse.rgb, 0.0, 1.0 ) * coverage, coverage );
	layer.normal = vec4( d.normal * coverage, coverage );
	layer.specular = vec4( clamp( d.specular, 0.0, 1.0 ) * coverage, coverage );
	// Wet Decals: only materials with a pbrParms roughness replace the surface's roughness.
	// Decal Metalness: these materials bring their metalness too (a negative one means "from the
	// ORM map", of which decals only read the roughness). Blood on a metal floor kept the floor's and shone like red chrome.
	float roughCoverage = d.roughness >= 0.0 ? coverage : 0.0;
	layer.rough = vec4( clamp( d.roughness, 0.0, 1.0 ), clamp( d.metalness, 0.0, 1.0 ), 0.0, 1.0 ) * roughCoverage;
	return layer;
}

/*
====================
ReorientNormal

	Reoriented Normal Mapping: turns the small slopes of the decal so that they stand on the slopes of the surface below,
	instead of replacing them (Barre-Brisebois and Hill, "Blending in Detail"). Both in tangent space.
====================
*/
vec3 ReorientNormal( vec3 below, vec3 detail ) {
	vec3 t = below + vec3( 0.0, 0.0, 1.0 );
	vec3 u = detail * vec3( -1.0, -1.0, 1.0 );
	return t.z > 1e-3 ? normalize( t * dot( t, u ) / t.z - u ) : detail;
}

// Blood Body: the red of the liquid itself, relative to its brightness. The 3D blood gets the
// same one in VK_BuildSurface, keep them equal.
const vec3 BODY_COLOR = vec3( 1.0, 0.03, 0.04 );
const vec3 BODY_GREEN = vec3( 0.12, 0.6, 0.03 );	// of spiders
const float BODY_DEEP = 0.65;		// how much of the brightness is left where the blood is thick
const float CLEAR_FALLOFF = 0.8;	// clear blood: how fast its body hides the floor with the depth
const float CLEAR_MOST = 0.65;		// and how much of the floor it hides at most
const float CLEAR_DYE = 1.6;		// the dye is stronger for it: a white floor below thin blood would be as bright as ketchup
const float CLEAR_DEEPEST = 1.2;	// largest optical depth of that dye, in the brightest color
const float CLEAR_HELP = 1.5;		// on dark floors there is nothing to see through to, so the blood's own red gets brighter

/*
====================
SoakSurface

	Blood that has gone into cloth or skin: it dyes what is there and lies on nothing, so the weave, its relief and its dull
	finish stay. depth: the liquid's optical depths, which tell red from green blood.
====================
*/
void SoakSurface( float amount, vec3 depth, float body, inout DecalSurface surface ) {
	vec3 color = mix( BODY_GREEN, BODY_COLOR, smoothstep( 0.43, 0.5, depth.g / max( depth.r + depth.g, 1e-6 ) ) );
	float light = max( surface.albedo.r, max( surface.albedo.g, surface.albedo.b ) );
	// the more blood, the less of a white coat shines through, or it would look like red paint
	vec3 dyed = color * ( max( body, 0.1 ) * 0.55 + light * mix( 0.35, 0.06, clamp( amount, 0.0, 1.0 ) ) );
	surface.albedo.rgb = mix( surface.albedo.rgb, dyed, clamp( amount, 0.0, 1.0 ) * 0.85 );
	surface.specular.a = mix( surface.specular.a, surface.specular.a * mix( 0.75, 0.5, amount * amount ), amount );	// damp, and wet where there is most
}

/*
====================
AddLight

	Two colors of the G-buffer that are lit together. The lighting adds up squares (ToLinear() of lighting_common.glsl): the plain
	sum of a letter and a wall of the same brightness would show four times the light of either, a glowing sign.
====================
*/
vec3 AddLight( vec3 a, vec3 b ) {
	return sqrt( a * a + b * b );
}

/*
====================
ApplyDecalLayer

	deepen: 1: most that piled-up decals darken; 2: largest optical depth; 0 = off
	body: 2: brightness of thin blood's own red, 0 = clear liquid
	clear: 2: how much of the floor shows through the blood, 0 = none within a fraction of a layer
====================
*/
void ApplyDecalLayer( DecalLayer layer, uint join, float deepen, float body, float clear, inout DecalSurface surface ) {
	vec4 a = layer.albedo, n = layer.normal, s = layer.specular, r = layer.rough;
	if ( join != 0u ? a.a <= 0.0 : a == vec4( 0.0 ) && s == vec4( 0.0 ) ) {
		return;
	}
	vec3 tint = vec3( 1.0 );	// light left by clear liquids
	vec3 own = vec3( 0.0 );
	// Joined Decals: weighted averages with the largest coverage, premultiplied like the stacked decals below
	if ( join != 0u ) {
		if ( n.a <= 0.0 ) {
			return;
		}
		if ( join == 2u ) {
			// Visible Blood: the depth of the brightest channel approaches a limit, thin blood hardly
			// changes. The other channels shrink by the same factor, so blood stays red instead of getting pale.
			float least = min( a.r, min( a.g, a.b ) );
			if ( deepen > 0.0 && least > 1e-4 ) {
				a.rgb *= deepen * ( 1.0 - exp( -least / deepen ) ) / least;
			}
			tint = exp2( -a.rgb );
			// Blood Body: a clear liquid can only take light away from the floor, and Doom 3's floors
			// are nearly black: no red was left, only the colorless reflection, so stains looked like clear gel (user,
			// 2026-12-24). Real blood is full of cells that scatter red light back, so it has a color of its own that
			// hides the floor within a fraction of a layer. The rims stay thin. But with a light floor that looked like paint
			// (user, 2027-01-02: see the floor underneath), so with "clear" it takes whole layers to hide it, and the
			// clear part of the liquid dyes what still shows. Depends only on the summed depth, so
			// the order of the splats still doesn't matter.
			if ( body > 0.0 ) {
				float solid = ( 1.0 - exp2( -mix( 3.0, CLEAR_FALLOFF, clear ) * least ) ) * mix( 1.0, CLEAR_MOST, clear );
				// Red and green blood in one pixel: what more of lies here wins, with a narrow seam. The optical depths
				// tell which it is; red blood lets red through, so at least half of its depth is green's at any
				// coverage: it keeps exactly its own color.
				vec3 color = mix( BODY_GREEN, BODY_COLOR, smoothstep( 0.43, 0.5, a.g / max( a.r + a.g, 1e-6 ) ) );
				own = color * ( body * mix( BODY_DEEP, 1.0, exp2( -least ) ) * solid );
				// deep blood stops getting darker early, or the floor would only show at the rims
				float deep = CLEAR_DEEPEST * ( 1.0 - exp( -least / CLEAR_DEEPEST ) ) / max( least, 1e-4 );
				tint = pow( tint, vec3( mix( 1.0, CLEAR_DYE * deep, clear ) ) ) * ( 1.0 - solid );
				vec3 below = surface.albedo.rgb * tint;
				own *= 1.0 + clear * CLEAR_HELP * clamp( 1.0 - max( below.r, max( below.g, below.b ) ) / ( 0.5 * body ), 0.0, 1.0 );
			}
			a.rgb = vec3( 0.0 );
		}
		float scale = a.a / n.a;
		// Deep Blood: the layers beyond the thickest one (r holds the sum of the
		// coverages / 8; the margin is its rounding). They close thin spots and darken the
		// color, approaching a limit so a deep pool stays red. The darkening builds up slowly: large
		// steps would show the outline of every splat inside the pool again.
		float extra = max( r.r * 8.0 - a.a - 0.03, 0.0 );
		float darken = join == 1u ? deepen : 0.0;	// clear liquids darken by their depth above
		float fill = darken > 0.0 ? 1.0 - exp( -0.7 * extra ) : 0.0;
		float coverage = a.a + ( 1.0 - a.a ) * fill;
		float shade = 1.0 - darken * ( 1.0 - exp( -0.35 * extra ) );
		// The roughness stays the material's own. Smoother than that, blood turned into a mirror.
		// No metalness, since only materials without any join (R_DecalJoins)
		float grow = coverage / a.a;
		r = vec4( s.a * scale * grow, 0.0, 0.0, coverage );
		s = vec4( s.rgb * scale * grow, coverage );
		n = vec4( dot( n.xyz, n.xyz ) > 1e-12 ? normalize( n.xyz ) * coverage : vec3( 0.0 ), coverage );
		a = vec4( a.rgb * scale * grow * shade, coverage );
	}
	// what no other decal covers of the letters and logos
	float light = join == 0u ? r.b * ( 1.0 - a.a ) : 0.0;
	vec3 litAlbedo = AddLight( surface.albedo.rgb, a.rgb ), litSpecular = AddLight( surface.specular.rgb, s.rgb );
	// a clear liquid multiplies the surface's color
	surface.albedo.rgb = join == 2u ? surface.albedo.rgb * tint + own : surface.albedo.rgb * ( 1.0 - a.a ) + a.rgb;
	// A liquid fills the grooves of the floor, whose shadows would show as stripes in what it mirrors
	if ( join == 2u ) {
		surface.albedo.a = mix( surface.albedo.a, 1.0, a.a );
	}
	surface.albedo.rgb = mix( surface.albedo.rgb, litAlbedo, light );
	vec3 normal = surface.normal * ( 1.0 - n.a ) + n.xyz;
	if ( dot( normal, normal ) > 1e-12 ) {
		surface.normal = normalize( normal );
	}
	vec3 strand = surface.specular.rgb;
	uint shading = uint( surface.params.g * 255.0 + 0.5 );
	bool hair = shading >= 4u && shading <= 8u;	// ShadingKeepsSpecular: hair, brushed metal, lacquer, cloth, eyes
	surface.specular = vec4( surface.specular.rgb * ( 1.0 - s.a ) + s.rgb, surface.specular.a * ( 1.0 - r.a ) + r.r );
	surface.specular.rgb = mix( surface.specular.rgb, litSpecular, light );
	// hair keeps the direction of its strands there and stays hair, until a liquid covers it; the same for the numbers
	// of brushed metal, lacquer and cloth
	if ( hair ) {
		surface.specular.rgb = join == 2u && r.a > 0.3 ? s.rgb / max( s.a, 1e-3 ) : strand;
	}
	// The shading model and the scattering mask stay the surface's, except under a liquid that covers enough of the pixel
	// (SHADING_WET = 3)
	if ( r.a > 0.0 ) {
		surface.params.r = surface.params.r * ( 1.0 - r.a ) + r.g;
		surface.params.g = join == 2u && r.a > 0.3 ? 3.0 / 255.0 : surface.params.g;
	}
}
