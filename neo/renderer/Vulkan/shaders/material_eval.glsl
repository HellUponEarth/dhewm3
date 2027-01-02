// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// compute material evaluation (deferred texturing). Each
// workgroup shades one 8x8 tile from its material type's list. A pixel's triangle comes from the
// visibility buffer; position, texture coordinates, tangent frame and vertex color are interpolated with
// perspective correct barycentrics, whose screen space derivatives give the texture gradients (compute
// has no hardware derivatives). The material is evaluated once per pixel, or once per VRCS group, and
// written to the G-buffer, with the motion vector of every pixel. Included by material_lit.comp and
// material_unlit.comp with MATERIAL_TYPE set.
// these passes write the MIP feedback (material_common.glsl)
#define STREAM_FEEDBACK
#include "material_common.glsl"
#include "material_tiles.glsl"
#define EYE_NO_LIGHT
#include "eye_surface.glsl"
#include "shine_gbuffer.glsl"

layout( local_size_x = 64 ) in;

layout( std430, set = 0, binding = 11 ) readonly buffer Tiles { uint tiles[]; };
layout( std430, set = 0, binding = 12 ) readonly buffer TileCounts { uint tileCounts[]; };
layout( set = 0, binding = 13 ) uniform utexture2D ids;
// last frame's object space positions of meshes whose vertexes move inside the model, 3 floats each
// (vk_motion.cpp); Geometry::prevVertex says where a mesh has them
layout( std430, set = 0, binding = 17 ) readonly buffer MotionHistory { float motionHistory[]; };

layout( set = 0, binding = 384, rgba8 ) uniform writeonly image2D gAlbedo;			// rgb albedo, a occlusion
layout( set = 0, binding = 385, rg16 ) uniform writeonly image2D gNormal;			// octahedral world normal
layout( set = 0, binding = 386, rgba8 ) uniform writeonly image2D gSpecular;		// rgb specular color, a roughness
layout( set = 0, binding = 387, rgba8 ) uniform writeonly image2D gParams;			// r metalness, g shading model
layout( set = 0, binding = 388, r11f_g11f_b10f ) uniform writeonly image2D gEmissive;
layout( set = 0, binding = 389, rg16f ) uniform writeonly image2D gMotion;			// uv this frame - uv last frame
// view distance (clip w) for the lighting passes. Not the
// depth buffer, which the weapon depth hack compresses.
layout( set = 0, binding = 390, r32f ) uniform writeonly image2D gViewDepth;

layout( push_constant ) uniform MaterialParms {
	uint	tileCapacity;
	uint	vrcs;				// 0: shade every pixel, 2: r_vkVRCSSharp
	// blend layers
	uint	blendVolume;		// 1: the paint volume is bound
	uint	blendDebug;			// 1: tint the painted weights (r_showBlendLayers 2)
	vec4	volumeScale;		// world -> paint volume texture coordinates
	vec4	volumeBias;
	// virtual texturing (vk_vt.cpp)
	vec4	vtCache;			// padded / size, border / size, page / size, trilinear
	uvec4	vtLayers;			// texture codes of the diffuse, normal, specular, ORM cache layers
	uint	vtFeedbackWidth;
	uint	vtFeedbackScale;
	float	vtLodBias;
	uint	vtFlags;			// 1 = write the page requests, 2 = tint by level (vt_showLevels)
	// 1 = write the MIP feedback; bits 8-10 / 11-13: the pixel x / y
	// (mod 8) that samples this frame
	uint	streamFlags;
	// streamFlags bit 1: r_vkMaterialShine
	// size of an output pixel in render pixels (1 with our own upscaler). The upscaler can
	// only bring back the detail of the full resolution when the textures are read as sharp as they would be there.
	float	textureDetail;
} parms;
const uint MATERIAL_SHINE = 2u;
const uint MATERIAL_FROST = 4u;	// streamFlags: the level has a freezing room (vk_temperature.cpp)
const uint MATERIAL_METAL_SHIFT = 16u;	// streamFlags bits 16-23: r_vkPTMetalShine * 255 in a path traced view, else 0

/*
====================
PolishMetal

	Most metal of Doom 3 is so rough that it mirrors nothing but a grey haze, and a path traced room lives from what its floor
	and walls mirror. Paint, concrete and plastic stay as they are, and so do rust and dirt: where the material is rough on
	purpose (above 0.7 to 0.95).
====================
*/
float PolishMetal( float roughness, float metal ) {
	float amount = float( ( parms.streamFlags >> MATERIAL_METAL_SHIFT ) & 255u ) / 255.0;
	float clean = 1.0 - smoothstep( 0.7, 0.95, roughness );
	return roughness * ( 1.0 - 0.7 * amount * metal * clean );
}

// blend layers, the math of the OpenGL blend layer program
// (tr_blendlayers.cpp). RGBA8 weights of layer 1-3 and wetness, sampled with linear filtering.
layout( set = 0, binding = 15 ) uniform texture3D paintVolume;
const uint SAMPLER_LINEAR_CLAMP = 13u;	// VKR_FILTER_LINEAR * 9 + VKR_WRAP_CLAMP * 3 + VKR_WRAP_CLAMP

// frost on the surfaces of freezing rooms
#define ROOM_TEMP_SAMPLER samplers[SAMPLER_LINEAR_CLAMP]
#include "room_temperature.glsl"
#include "frost_surface.glsl"

/*
====================
BlendHeight
====================
*/
float BlendHeight( vec3 c ) {
	return dot( c, vec3( 0.299, 0.587, 0.114 ) );
}

/*
====================
BlendCoverage

	Painted weight -> coverage: the layer's bright (high) texels appear first and the edge gets sharper with
	the contrast; weight 0 is always 0 and weight 1 always 1
====================
*/
float BlendCoverage( float w, float hLayer, float hBase, float contrast ) {
	float h = clamp( hLayer - hBase + 0.5, 0.0, 1.0 );
	return smoothstep( 0.0, 1.0, w * ( 1.0 + contrast ) - ( 1.0 - h ) * contrast );
}

/*
====================
BlendLayer
====================
*/
void BlendLayer( Surface surf, uint layer, vec2 st, vec2 stdx, vec2 stdy, float w,
		inout vec3 n, inout vec4 diffuse, inout vec4 specular ) {
	float scale = surf.layerScale[layer];
	vec2 uv = st * scale, dx = stdx * scale, dy = stdy * scale;
	vec4 d = SampleTexture( surf.layerTextures[layer * 3u + 1u], uv, dx, dy );
	float a = BlendCoverage( w, BlendHeight( d.rgb ), BlendHeight( diffuse.rgb ), surf.blendContrast );
	n = mix( n, DecodeNormalMap( SampleTexture( surf.layerTextures[layer * 3u], uv, dx, dy ) ), a );
	diffuse = mix( diffuse, d, a );
	specular = mix( specular, SampleTexture( surf.layerTextures[layer * 3u + 2u], uv, dx, dy ), a );
}

/*
====================
ApplyBlendLayers

	The layers and wetness painted at a world position; returns the weights for the debug tint
====================
*/
vec4 ApplyBlendLayers( Surface surf, vec3 world, vec2 st, vec2 stdx, vec2 stdy,
		inout vec3 n, inout vec4 diffuse, inout vec4 specular ) {
	vec3 v = world * parms.volumeScale.xyz + parms.volumeBias.xyz;
	// outside the painted volume everything is the base layer
	if ( parms.blendVolume == 0u || any( lessThan( v, vec3( 0.0 ) ) ) || any( greaterThan( v, vec3( 1.0 ) ) ) ) {
		return vec4( 0.0 );
	}
	vec4 paint = textureLod( sampler3D( paintVolume, samplers[SAMPLER_LINEAR_CLAMP] ), v, 0.0 );
	float numLayers = surf.layerScale.w;
	if ( numLayers > 0.5 && paint.r > 0.003 ) {
		BlendLayer( surf, 0u, st, stdx, stdy, paint.r, n, diffuse, specular );
	}
	if ( numLayers > 1.5 && paint.g > 0.003 ) {
		BlendLayer( surf, 1u, st, stdx, stdy, paint.g, n, diffuse, specular );
	}
	if ( numLayers > 2.5 && paint.b > 0.003 ) {
		BlendLayer( surf, 2u, st, stdx, stdy, paint.b, n, diffuse, specular );
	}
	// wetness: water darkens what it soaks, adds a smooth specular film and hides the small bumps
	if ( paint.a > 0.003 ) {
		float wet = paint.a;
		diffuse.rgb *= 1.0 - 0.45 * wet;
		specular.rgb = mix( specular.rgb, vec3( 0.6 ), 0.85 * wet );
		n = mix( n, vec3( 0.0, 0.0, 1.0 ), 0.75 * wet );
	}
	return paint;
}

// standing water and drips. World space, so they run across the tiles of a floor and stay
// where they are. The material decides how much (VK_MaterialLook, or its "wetness" keyword)
// After a hash by David Hoskins, "Hash without Sine": https://www.shadertoy.com/view/4djSRW
// Copyright (c) 2014 David Hoskins, MIT license, see README.md

/*
====================
WetHash
====================
*/
float WetHash( vec2 p ) {
	p = fract( p * vec2( 0.1031, 0.1030 ) );
	p += dot( p, p.yx + 33.33 );
	return fract( ( p.x + p.y ) * p.x );
}

/*
====================
WetNoise
====================
*/
float WetNoise( vec2 p ) {
	vec2 i = floor( p ), f = fract( p );
	f = f * f * ( 3.0 - 2.0 * f );
	return mix( mix( WetHash( i ), WetHash( i + vec2( 1.0, 0.0 ) ), f.x ),
		mix( WetHash( i + vec2( 0.0, 1.0 ) ), WetHash( i + 1.0 ), f.x ), f.y );
}

/*
====================
WetMask

	x: standing water, y: damp
====================
*/
vec2 WetMask( vec3 world, vec3 face, float floorAmount, float wallAmount, float grooves ) {
	if ( face.z > 0.8 && floorAmount > 0.0 ) {
		float f = 0.6 * WetNoise( world.xy * ( 1.0 / 110.0 ) ) + 0.27 * WetNoise( world.yx * ( 1.0 / 37.0 ) + 7.3 ) + 0.13 * WetNoise( world.xy * ( 1.0 / 11.0 ) );
		f += 0.08 * grooves;	// the seams between the tiles fill first
		float level = mix( 0.86, 0.46, floorAmount );
		return vec2( smoothstep( level, level + 0.035, f ), smoothstep( level - 0.12, level, f ) );
	}
	if ( abs( face.z ) < 0.4 && wallAmount > 0.0 ) {
		float along = dot( world.xy, normalize( vec2( -face.y, face.x ) ) );
		along += 1.5 * WetNoise( vec2( along * 0.1, world.z * 0.05 ) );
		float column = WetNoise( vec2( along * 0.14, 3.7 ) ) * 0.6 + WetNoise( vec2( along * 0.6, world.z * 0.012 ) ) * 0.4;
		float patches = WetNoise( vec2( along * 0.012, world.z * 0.02 + 5.0 ) );
		float level = mix( 0.95, 0.55, wallAmount );
		return vec2( 0.0, smoothstep( level, level + 0.12, column * 0.65 + patches * 0.45 ) );
	}
	return vec2( 0.0 );
}

shared uint sharedIds[64];
shared vec4 sharedAlbedo[64];
shared vec4 sharedSpecular[64];
shared vec4 sharedNormalParams[64];	// xy octahedral normal, z metalness, w shading model
shared vec3 sharedEmissive[64];
shared vec2 sharedSss[64];

struct GBufferTexel {
	vec4	albedo;
	vec2	normal;
	vec4	specular;
	vec4	params;		// ba = subsurface scattering strength, width / 4
	vec3	emissive;
};

// subsurface scattering mask (the OpenGL skin mask pass).
// Skin tone test for automatically detected materials: the chroma of the diffuse texel in YCbCr (the
// classic skin color detector range Cb 77..127, Cr 133..173 of 255) with soft edges, so clothes, hair and
// armor that share the texture with the face don't scatter.
// virtual texturing (reads parms.vt*)
#include "vt_sample.glsl"
// skin that folds where it is pressed together (r_vkSkinWrinkles)
#include "skin_wrinkles.glsl"
#include "detail_surface.glsl"

/*
====================
SkinTone
====================
*/
float SkinTone( vec3 c ) {
	float y = dot( c, vec3( 0.299, 0.587, 0.114 ) );
	float cb = 0.5 + ( c.b - y ) * 0.564;
	float cr = 0.5 + ( c.r - y ) * 0.713;
	return smoothstep( 0.27, 0.31, cb ) * ( 1.0 - smoothstep( 0.49, 0.53, cb ) )
		* smoothstep( 0.50, 0.53, cr ) * ( 1.0 - smoothstep( 0.67, 0.71, cr ) )
		* smoothstep( 0.03, 0.08, y );
}

/*
====================
PixelToNdc

	Pixel center in NDC (clip y up, rows go down)
====================
*/
vec2 PixelToNdc( ivec2 pixel ) {
	return vec2( ( float( pixel.x ) + 0.5 ) * view.renderSize.z * 2.0 - 1.0, 1.0 - ( float( pixel.y ) + 0.5 ) * view.renderSize.w * 2.0 );
}

/*
====================
EvaluateMaterial
====================
*/
GBufferTexel EvaluateMaterial( uint id, ivec2 pixel, vec2 rate ) {
	Cluster cluster = clusters[id >> VIS_TRI_BITS];
	Instance inst = instances[cluster.instance];
	Geometry geo = geometries[inst.geometry];
	Surface surf = surfaces[cluster.instance];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uvec3 vi = TriangleVertexes( cluster, geo, id & ( ( 1u << VIS_TRI_BITS ) - 1u ) );
	Vertex v0 = LoadVertex( dynamicPool, vi.x );
	Vertex v1 = LoadVertex( dynamicPool, vi.y );
	Vertex v2 = LoadVertex( dynamicPool, vi.z );
	vec4 c0 = view.viewProj * vec4( TransformPoint( inst.model, v0.position ), 1.0 );
	vec4 c1 = view.viewProj * vec4( TransformPoint( inst.model, v1.position ), 1.0 );
	vec4 c2 = view.viewProj * vec4( TransformPoint( inst.model, v2.position ), 1.0 );
	Barycentrics b = ComputeBarycentrics( c0, c1, c2, PixelToNdc( pixel )
		// the middle of a coarse group, not its corner: else the texture jumps by half a pixel when the rate changes
		+ ( parms.vrcs > 1u ? ( rate - 1.0 ) * vec2( view.renderSize.z, -view.renderSize.w ) : vec2( 0.0 ) ),
		vec2( 2.0 * view.renderSize.z, -2.0 * view.renderSize.w ) * parms.textureDetail );
	// a coarse VRCS group shades for all its pixels: a footprint as large as the group
	b.ddx *= rate.x;
	b.ddy *= rate.y;

	vec2 st = v0.st * b.lambda.x + v1.st * b.lambda.y + v2.st * b.lambda.z;
	vec2 stdx = v0.st * b.ddx.x + v1.st * b.ddx.y + v2.st * b.ddx.z;
	vec2 stdy = v0.st * b.ddy.x + v1.st * b.ddy.y + v2.st * b.ddy.z;
	vec4 color = v0.color * b.lambda.x + v1.color * b.lambda.y + v2.color * b.lambda.z;
	vec3 n = normalize( TransformVector( inst.model, v0.normal * b.lambda.x + v1.normal * b.lambda.y + v2.normal * b.lambda.z ) );

	GBufferTexel g;
	g.albedo = vec4( 0.0, 0.0, 0.0, 1.0 );
	g.specular = vec4( 0.0 );
	g.params = vec4( 0.0, float( SHADING_UNLIT ) / 255.0, 0.0, 0.0 );	// vec4
	g.emissive = vec3( 0.0 );

#if MATERIAL_TYPE == 0
	vec4 vertexScale = vec4( 1.0 );
	if ( ( surf.flags & SURFACE_VERTEX_COLOR ) != 0u ) {
		vertexScale = color;
	} else if ( ( surf.flags & SURFACE_INVERSE_VERTEX_COLOR ) != 0u ) {
		vertexScale = 1.0 - color;
	}
	// the vertex color is applied after the blend layers, as
	// the OpenGL blend layer program applies it to the whole result
	// an eye: where the ray that the clear front bends meets the iris, in the picture of the iris (eye_surface.glsl)
	EyeTexel eye;
	vec3 eyeAcross = vec3( 0.0 ), eyeUp = vec3( 0.0 );
	if ( ( surf.flags & SURFACE_EYE ) != 0u ) {
		// R_Eye_SetVertexes(): the gaze is the normal, the tangents span the picture, the color holds the sizes
		eyeAcross = SafeNormalize( TransformVector( inst.model, v0.tangent0 * b.lambda.x + v1.tangent0 * b.lambda.y + v2.tangent0 * b.lambda.z ) );
		eyeUp = SafeNormalize( TransformVector( inst.model, v0.tangent1 * b.lambda.x + v1.tangent1 * b.lambda.y + v2.tangent1 * b.lambda.z ) );
		vec3 at = TransformPoint( inst.model, v0.position * b.lambda.x + v1.position * b.lambda.y + v2.position * b.lambda.z );
		vec3 toViewer = normalize( view.viewOrigin.xyz - at );
		// the picture is drawn smaller or larger than the patch by the material's centerScale
		float texelsPerUnit = max( length( surf.diffuseMatrix[0].xy ), 1e-4 );
		eye = EYE_Evaluate( st - 0.5, vec3( dot( toViewer, eyeAcross ), dot( toViewer, eyeUp ), dot( toViewer, n ) ),
			color.r * 4.0, color.b * 0.5 / texelsPerUnit, color.g, color.a, max( length( stdx ), length( stdy ) ) );
		st += eye.shift;
	}
	vec4 diffuse = SampleTexture( surf.diffuseTexture, TransformST( surf.diffuseMatrix, st ),
		TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) ) * surf.diffuseColor;
	vec4 specular = SampleTexture( surf.specularTexture, TransformST( surf.specularMatrix, st ),
		TransformGradient( surf.specularMatrix, stdx ), TransformGradient( surf.specularMatrix, stdy ) ) * surf.specularColor;
	vec3 local = DecodeNormalMap( SampleTexture( surf.bumpTexture, TransformST( surf.bumpMatrix, st ),
		TransformGradient( surf.bumpMatrix, stdx ), TransformGradient( surf.bumpMatrix, stdy ) ) );
	// virtual texture layers replace the stage images
	vec4 vtOrm = vec4( 1.0 );
	bool haveVtOrm = false;
	if ( ( surf.flags & SURFACE_VT ) != 0u ) {
		ApplyVirtualTexture( surf.vtBase, surf.vtInfo, surf.diffuseColor, surf.specularColor, pixel, TransformST( surf.diffuseMatrix, st ), TransformGradient( surf.diffuseMatrix, stdx ),
			TransformGradient( surf.diffuseMatrix, stdy ), diffuse, specular, local, vtOrm, haveVtOrm );
	}
	// the scattering mask from the base diffuse texel
	vec2 sss = vec2( 0.0 );
	if ( ( surf.flags & SURFACE_SSS ) != 0u ) {
		vec2 parms = unpackUnorm2x16( surf.sssParms );
		float s = parms.x * SampleTexture( surf.sssTexture, TransformST( surf.diffuseMatrix, st ),
			TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) ).r;
		if ( ( surf.flags & SURFACE_SSS_TONE ) != 0u ) {
			s *= SkinTone( diffuse.rgb );
		}
		sss = vec2( s, parms.y );
	}
	vec4 paint = vec4( 0.0 );
	if ( ( surf.flags & SURFACE_BLEND ) != 0u ) {
		vec3 object = v0.position * b.lambda.x + v1.position * b.lambda.y + v2.position * b.lambda.z;
		paint = ApplyBlendLayers( surf, TransformPoint( inst.model, object ), st, stdx, stdy, local, diffuse, specular );
	}
	diffuse *= vertexScale;
	specular *= vertexScale;
	// the fine texture that shows up close; before the water, which lies on top of it
	float detailRoughness = ApplyDetail( surf.detailTexture, surf.detailParms, TransformST( surf.diffuseMatrix, st ),
		TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ), local, diffuse, specular );
	vec2 wet = vec2( 0.0 );
	if ( surf.wetness != 0u ) {
		vec2 amount = unpackUnorm2x16( surf.wetness );
		vec3 at = TransformPoint( inst.model, v0.position * b.lambda.x + v1.position * b.lambda.y + v2.position * b.lambda.z );
		wet = WetMask( at, n, amount.x, amount.y, 1.0 - clamp( 3.0 * dot( diffuse.rgb, vec3( 0.333 ) ), 0.0, 1.0 ) );
		// far away a puddle's edge is narrower than a pixel and that is fine: it is anti-aliased over time
		diffuse.rgb *= 1.0 - 0.35 * wet.y - 0.2 * wet.x;
		specular.rgb = max( specular.rgb, vec3( 0.1 * wet.y + 0.1 * wet.x ) );	// water reflects 2 % (0.14 on screen) head on
		local = normalize( mix( local, vec3( 0.0, 0.0, 1.0 ), 0.25 * wet.y + 0.72 * wet.x ) );
	}
	// frost: on the level and what stands in it. Not on what lives or is carried, which is warm, and not on liquids.
	float frost = 0.0;
	if ( ( parms.streamFlags & MATERIAL_FROST ) != 0u && ( inst.flags & ( INSTANCE_ANIMATED | INSTANCE_WEAPON | INSTANCE_MODEL_HACK ) ) == 0u
			&& ( surf.flags & ( SURFACE_WET | SURFACE_SSS | SURFACE_HAIR ) ) == 0u ) {
		vec3 object = v0.position * b.lambda.x + v1.position * b.lambda.y + v2.position * b.lambda.z;
		vec3 at = TransformPoint( inst.model, object );
		frost = FrostCoat( at, ( inst.flags & INSTANCE_LEVEL ) != 0u ? at : object, n, local, diffuse.rgb, specular.rgb );
	}
	// a thin wet film: skin and gums glisten where a lamp hits them
	float sheen = unpackUnorm2x16( surf.sheen ).x;
	specular.rgb += sheen * ( 0.25 + 0.75 * dot( diffuse.rgb, vec3( 0.333 ) ) ) * 0.35;
	// skin folds where the pose presses it together and gets smooth where it is pulled tight
	float folded = 0.0, tight = 0.0;
	if ( surf.wrinkle != 0u && ( geo.flags & GEOMETRY_WRINKLES ) != 0u ) {
		Wrinkle w = MixWrinkles( UnpackWrinkle( packUnorm4x8( v0.color ) ), UnpackWrinkle( packUnorm4x8( v1.color ) ),
			UnpackWrinkle( packUnorm4x8( v2.color ) ), b.lambda );
		if ( length( w.fold ) + w.crumple > WRINKLE_START || w.stretch > 0.02 ) {
			// Armor, buckles and bare metal on the same texture as the skin stay as they are. The original materials only say
			// it with a bright specular map; this one is read before the wet film is added
			float hard = smoothstep( 0.5, 0.85, max( specular.r, max( specular.g, specular.b ) ) - sheen * 0.35 );
			if ( ( surf.flags & SURFACE_PBR ) != 0u ) {
				hard = surf.metalness >= 0.0 ? surf.metalness : ( haveVtOrm ? vtOrm.b : SampleTexture( surf.pbrTexture, TransformST( surf.diffuseMatrix, st ),
					TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) ).b );
				hard = smoothstep( 0.3, 0.7, hard );
			}
			vec2 amount = unpackUnorm2x16( surf.wrinkle & 0xffff7fffu ) * vec2( 8.0, 4.0 );	// depth in 15 bits, distance
			vec3 relief = WrinkleRelief( w, st, stdx, stdy, amount.x * ( 1.0 - hard ), amount.y );
			tight = w.stretch * ( 1.0 - hard );
			folded = relief.z * ( 1.0 - hard ) * min( amount.x, 1.0 );
			// pulled tight, the fine relief of the normal map flattens
			local = mix( local, vec3( 0.0, 0.0, 1.0 ), 0.5 * tight );
			local = normalize( vec3( local.xy - relief.xy, max( local.z, 0.05 ) ) );
			// less light reaches the bottom of a fold
			diffuse.rgb *= 1.0 - 0.2 * folded;
			specular.rgb *= 1.0 - 0.4 * folded;
			// r_vkShowSkinWrinkles
			if ( ( surf.wrinkle & 32768u ) != 0u ) {
				g.emissive += 0.5 * vec3( length( w.fold ) + w.crumple, w.crumple, w.stretch );
			}
		}
	}
	// unit tangents: a scaled model matrix must not tilt the normal map
	vec3 t = SafeNormalize( TransformVector( inst.model, v0.tangent0 * b.lambda.x + v1.tangent0 * b.lambda.y + v2.tangent0 * b.lambda.z ) );
	vec3 bt = SafeNormalize( TransformVector( inst.model, v0.tangent1 * b.lambda.x + v1.tangent1 * b.lambda.y + v2.tangent1 * b.lambda.z ) );
	vec3 bumped = t * local.x + bt * local.y + n * local.z;
	n = dot( bumped, bumped ) > 1e-12 ? normalize( bumped ) : n;

	float occlusion = 1.0, roughness = 0.0, metalness = 0.0;
	uint model = SHADING_DOOM;
	if ( ( surf.flags & SURFACE_PBR ) != 0u ) {
		// the ORM map shares the diffuse map's texture space (see Material.h)
		vec4 orm = SampleTexture( surf.pbrTexture, TransformST( surf.diffuseMatrix, st ),
			TransformGradient( surf.diffuseMatrix, stdx ), TransformGradient( surf.diffuseMatrix, stdy ) );
		orm = haveVtOrm ? vtOrm : orm;	// the virtual texture's ORM layer
		occlusion = orm.r;
		roughness = surf.roughness >= 0.0 ? surf.roughness : orm.g;
		metalness = surf.metalness >= 0.0 ? surf.metalness : orm.b;
		model = SHADING_PBR;
	}
	// the only thing the original materials say about their shine is how bright the
	// specular map is: bright metal and plastic is smooth, black concrete is not. 0 made all of them mirrors.
	if ( model == SHADING_DOOM && ( parms.streamFlags & MATERIAL_SHINE ) != 0u ) {
		float shine = max( specular.r, max( specular.g, specular.b ) );
		roughness = mix( 0.72, 0.18, sqrt( clamp( shine, 0.0, 1.0 ) ) );
		roughness = mix( roughness, 0.3, sheen );
		// bright in the specular map and dark in the diffuse map: that is how id painted metal
		float paint = max( diffuse.r, max( diffuse.g, diffuse.b ) );
		roughness = PolishMetal( roughness, smoothstep( 0.1, 0.35, shine ) * ( 1.0 - smoothstep( 1.0, 2.0, paint / max( shine, 0.01 ) ) ) );
	}
	if ( model == SHADING_PBR ) {
		roughness = PolishMetal( roughness, metalness );
	}
	// 0 is "no roughness known" (r_vkMaterialShine 0), not a mirror to scratch
	if ( roughness > 0.0 ) {
		roughness = clamp( roughness + detailRoughness, 0.02, 1.0 );
	}
	roughness = mix( mix( roughness, min( roughness, 0.3 ), wet.y ), 0.04, wet.x );
	// tight skin shines, and a fold is shaded by its own walls
	roughness *= 1.0 - 0.25 * tight;
	occlusion *= 1.0 - 0.4 * folded;
	// ice is no metal and scatters the light of a lamp widely
	roughness = mix( roughness, 0.55, frost );
	metalness *= 1.0 - 0.8 * frost;
	// the 3D blood; its reflectance is in the specular color
	if ( ( surf.flags & SURFACE_WET ) != 0u ) {
		model = SHADING_WET;
		metalness = 0.0;
	}
	g.albedo = vec4( clamp( diffuse.rgb, 0.0, 1.0 ), occlusion );
	g.specular = vec4( clamp( specular.rgb, 0.0, 1.0 ), roughness );
	// hair has no use for a specular color or metalness: the direction of the strands goes there, and which strand it is
	if ( ( surf.flags & SURFACE_HAIR ) != 0u ) {
		model = SHADING_HAIR;
		g.specular.rgb = vec3( EncodeNormal( dot( bt, bt ) > 0.0 ? bt : n ), metalness );
		metalness = 0.0;
	}
	// an eye has two surfaces: the normal is the wet front, and what lies below it goes where the specular color was
	if ( ( surf.flags & SURFACE_EYE ) != 0u ) {
		vec3 gaze = normalize( TransformVector( inst.model, v0.normal * b.lambda.x + v1.normal * b.lambda.y + v2.normal * b.lambda.z ) );
		model = SHADING_EYE;
		// a clouded, dead iris has no color and shows no fibres
		float most = max( diffuse.r, max( diffuse.g, diffuse.b ) ), least = min( diffuse.r, min( diffuse.g, diffuse.b ) );
		float colored = smoothstep( 0.12, 0.3, ( most - least ) / max( most, 1e-3 ) );
		g.albedo.rgb = clamp( diffuse.rgb * eye.tint * ( 1.0 + eye.fibres * colored ), 0.0, 1.0 );
		g.specular = vec4( EncodeNormal( normalize( eyeAcross * eye.below.x + eyeUp * eye.below.y + gaze * eye.below.z ) ), eye.iris, eye.roughness );
		n = normalize( eyeAcross * eye.front.x + eyeUp * eye.front.y + gaze * eye.front.z );
		metalness = 0.0;
		sss = vec2( 0.0 );
	}
	// brushed metal, lacquer and cloth: PBR whose highlight has its own shape; their numbers go where the color was
	if ( model == SHADING_PBR && surf.shine != 0u ) {
		SHINE_Write( surf.shine, t, bt, roughness, metalness, sss.x, model, g.specular.rgb );
	}
	g.params = vec4( metalness, float( model ) / 255.0, sss );	// + scattering mask
	// r_showBlendLayers 2 tints the painted weights
	if ( parms.blendDebug != 0u ) {
		g.emissive += 0.3 * vec3( paint.r, paint.g + 0.5 * paint.a, paint.b + paint.a );
	}
#endif

	if ( ( surf.flags & SURFACE_EMISSIVE ) != 0u ) {
		vec4 e = SampleTexture( surf.emissiveTexture, TransformST( surf.emissiveMatrix, st ),
			TransformGradient( surf.emissiveMatrix, stdx ), TransformGradient( surf.emissiveMatrix, stdy ) ) * surf.emissiveColor;
		if ( ( surf.flags & SURFACE_EMISSIVE_VERTEX_COLOR ) != 0u ) {
			e *= color;
		}
		g.emissive += max( e.rgb, vec3( 0.0 ) );	// keeps the blend debug tint
	}
	g.normal = EncodeNormal( n );
	return g;
}

/*
====================
MotionVector

	Motion of a pixel's surface point: where it was on screen last frame (object and camera motion)
	also returns the point's clip w (view distance)
	A mesh that is posed, blown by the wind or simulated has last frame's positions of its vertexes in
	the motion history: the point was where the same barycentrics put it between those.
====================
*/
vec3 PreviousPosition( uint index ) {
	uint o = index * 3u;
	return vec3( motionHistory[o], motionHistory[o + 1u], motionHistory[o + 2u] );
}

vec2 MotionVector( uint id, ivec2 pixel, out float viewDepth ) {
	Cluster cluster = clusters[id >> VIS_TRI_BITS];
	Instance inst = instances[cluster.instance];
	Geometry geo = geometries[inst.geometry];
	bool dynamicPool = ( geo.flags & GEOMETRY_DYNAMIC ) != 0u;
	uvec3 vi = TriangleVertexes( cluster, geo, id & ( ( 1u << VIS_TRI_BITS ) - 1u ) );
	vec3 p0 = LoadVertex( dynamicPool, vi.x ).position;
	vec3 p1 = LoadVertex( dynamicPool, vi.y ).position;
	vec3 p2 = LoadVertex( dynamicPool, vi.z ).position;
	vec4 c0 = view.viewProj * vec4( TransformPoint( inst.model, p0 ), 1.0 );
	vec4 c1 = view.viewProj * vec4( TransformPoint( inst.model, p1 ), 1.0 );
	vec4 c2 = view.viewProj * vec4( TransformPoint( inst.model, p2 ), 1.0 );
	vec2 ndc = PixelToNdc( pixel );
	Barycentrics b = ComputeBarycentrics( c0, c1, c2, ndc, vec2( 2.0 * view.renderSize.z, -2.0 * view.renderSize.w ) );
	vec3 object = p0 * b.lambda.x + p1 * b.lambda.y + p2 * b.lambda.z;
	viewDepth = dot( b.lambda, vec3( c0.w, c1.w, c2.w ) );	// w is affine
	if ( geo.prevVertex != 0u ) {
		uvec3 pi = vi - uvec3( geo.firstVertex ) + uvec3( geo.prevVertex - 1u );
		object = PreviousPosition( pi.x ) * b.lambda.x + PreviousPosition( pi.y ) * b.lambda.y + PreviousPosition( pi.z ) * b.lambda.z;
	}
	vec4 prev = view.prevViewProj * vec4( TransformPoint( inst.prevModel, object ), 1.0 );
	if ( prev.w <= 1e-4 ) {
		return vec2( 0.0 );
	}
	vec2 prevNdc = prev.xy / prev.w;
	// uv: x right, y down
	return vec2( ndc.x - prevNdc.x, prevNdc.y - ndc.y ) * 0.5;
}

void main() {
	uint group = gl_WorkGroupID.x + gl_WorkGroupID.y * 65535u;
	if ( group >= tileCounts[MATERIAL_TYPE] ) {
		return;		// whole workgroup
	}
	uvec2 tile, rate;
	UnpackTile( tiles[MATERIAL_TYPE * parms.tileCapacity + group], tile, rate );
	if ( parms.vrcs == 0u ) {
		rate = uvec2( 1u );
	}

	// 2x2 quads are consecutive invocations, so a VRCS group's pixels share a wave
	uint i = gl_LocalInvocationIndex;
	uint quad = i >> 2u;
	uvec2 local = uvec2( ( i & 1u ) + ( quad & 3u ) * 2u, ( ( i >> 1u ) & 1u ) + ( quad >> 2u ) * 2u );
	ivec2 pixel = ivec2( tile * TILE_SIZE + local );

	uint id = VIS_EMPTY;
	if ( all( lessThan( pixel, ivec2( view.renderSize.xy ) ) ) ) {
		id = texelFetch( ids, pixel, 0 ).r;
		if ( id != VIS_EMPTY && MaterialType( surfaces[clusters[id >> VIS_TRI_BITS].instance] ) != uint( MATERIAL_TYPE ) ) {
			id = VIS_EMPTY;		// another type's pass writes this pixel
		}
	}
	sharedIds[i] = id;
	barrier();

	// the group's leader is its top left pixel; others shade themselves only where the leader shows
	// another surface (edges) or nothing
	uvec2 leaderLocal = local & ~( rate - 1u );
	uint leaderQuad = ( leaderLocal.x >> 1u ) + ( leaderLocal.y >> 1u ) * 4u;
	uint leader = leaderQuad * 4u + ( leaderLocal.x & 1u ) + ( leaderLocal.y & 1u ) * 2u;
	uint leaderId = sharedIds[leader];
	bool shade = id != VIS_EMPTY;
	if ( shade && leader != i && leaderId != VIS_EMPTY ) {
		shade = clusters[leaderId >> VIS_TRI_BITS].instance != clusters[id >> VIS_TRI_BITS].instance;
	}

	GBufferTexel g;
	if ( shade ) {
		// one pixel of each 8x8 block reports its texture sizes
		streamSample = ( parms.streamFlags & 1u ) != 0u && ( uint( pixel.x ) & 7u ) == ( ( parms.streamFlags >> 8u ) & 7u )
			&& ( uint( pixel.y ) & 7u ) == ( ( parms.streamFlags >> 11u ) & 7u );
		g = EvaluateMaterial( id, pixel, leader == i ? vec2( rate ) : vec2( 1.0 ) );
		sharedAlbedo[i] = g.albedo;
		sharedSpecular[i] = g.specular;
		sharedNormalParams[i] = vec4( g.normal, g.params.xy );
		sharedSss[i] = g.params.zw;
		sharedEmissive[i] = g.emissive;
	}
	// no normal here (coarse shading), see below
	else {
		sharedNormalParams[i] = vec4( 9.0 );
	}
	barrier();
	if ( id == VIS_EMPTY ) {
		return;
	}
	// bumps smaller than a pixel turn the shine of a distant or slanted surface into
	// glitter. What the normals of the 2x2 quad differ by is roughness the pixel can't show otherwise (Kaplanyan 2016).
	if ( shade && ( parms.streamFlags & MATERIAL_SHINE ) != 0u ) {
		uint shading = uint( g.params.y * 255.0 + 0.5 );
		if ( shading == SHADING_DOOM || ShadingIsPBR( shading ) ) {
			vec3 mine = DecodeNormal( g.normal );
			float spread = 0.0;
			for ( uint k = 1u; k < 4u; k++ ) {
				uint other = i ^ k;
				if ( sharedIds[other] != VIS_EMPTY && sharedNormalParams[other].x < 2.0 && clusters[sharedIds[other] >> VIS_TRI_BITS].instance == clusters[id >> VIS_TRI_BITS].instance ) {
					vec3 d = DecodeNormal( sharedNormalParams[other].xy ) - mine;
					spread += dot( d, d );
				}
			}
			float alpha = g.specular.a * g.specular.a;
			g.specular.a = sqrt( sqrt( min( alpha * alpha + min( spread * 0.25, 0.18 ), 1.0 ) ) );
		}
	}
	if ( !shade ) {
		g.albedo = sharedAlbedo[leader];
		g.specular = sharedSpecular[leader];
		g.normal = sharedNormalParams[leader].xy;
		g.params = vec4( sharedNormalParams[leader].zw, sharedSss[leader] );
		g.emissive = sharedEmissive[leader];
	}
	imageStore( gAlbedo, pixel, g.albedo );
	imageStore( gNormal, pixel, vec4( g.normal, 0.0, 0.0 ) );
	imageStore( gSpecular, pixel, g.specular );
	imageStore( gParams, pixel, g.params );	// ba = scattering mask
	imageStore( gEmissive, pixel, vec4( g.emissive, 0.0 ) );
	// per pixel view distance next to the motion vector
	float viewDepth;
	imageStore( gMotion, pixel, vec4( MotionVector( id, pixel, viewDepth ), 0.0, 0.0 ) );
	imageStore( gViewDepth, pixel, vec4( viewDepth, 0.0, 0.0, 0.0 ) );
}
