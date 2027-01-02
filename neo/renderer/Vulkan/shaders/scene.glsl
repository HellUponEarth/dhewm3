// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// GPU scene structures (std430). Mirrors vkGpuGeometry_t and
// vkGpuInstance_t in vk_local.h; change both together.

#include "math.glsl"

struct Geometry {
	uint	firstVertex;	// in the static pool, or this frame's dynamic pool (GEOMETRY_DYNAMIC)
	uint	numVerts;
	uint	firstIndex;
	uint	numIndexes;
	vec3	boundsMin;		// object space
	uint	flags;
	vec3	boundsMax;
	uint	firstMeshlet;	// in the meshlet pool; GEOMETRY_LINEAR: none, clusters are runs of LINEAR_TRIS
	uint	numMeshlets;	// clusters of the geometry (meshlets, or linear clusters)
	uint	numFullMeshlets;	// the first ones are the full mesh, the rest coarser versions of its pieces
	uint	firstBounds;	// GEOMETRY_POSED_CLUSTERS
	uint	restVertex;		// decal volumes: the first vertex in the rest pose + 1, 0 = no blood on this body
	uint	prevVertex;		// motion vectors: its first position of the last frame in the history + 1, 0 = the
							// vertexes are where they were in the model (vk_motion.cpp)
	uint	geometryPad0;	// a multiple of 16 bytes, as std430 rounds it
	uint	geometryPad1;
	uint	geometryPad2;
};

const uint GEOMETRY_DYNAMIC			= 1u;
const uint GEOMETRY_LINEAR			= 2u;	// no meshlets: cluster i is triangles [i * LINEAR_TRIS, ...)
const uint GEOMETRY_CLUSTER_LOD		= 4u;	// the culling picks a level per piece

// animated model; its meshlets say which triangles a cluster has, the bounds in the
// meshlets are from another pose. Those of this one are in a buffer of their own (pose_clusters.comp).
const uint GEOMETRY_POSED_CLUSTERS	= 8u;
const uint GEOMETRY_WRINKLES		= 32u;	// the vertex color word is PackWrinkle() of skin_wrinkles.glsl
struct PosedBounds {
	vec4	sphere;			// object space
	vec4	cone;			// axis of the drawn sides, cutoff (2 = never faces away)
};

// meshlet limits (meshoptimizer's recommendation for mesh shaders) and linear cluster size
const uint MESHLET_MAX_VERTS		= 64u;
const uint MESHLET_MAX_TRIS			= 124u;
const uint LINEAR_TRIS				= 64u;

struct Meshlet {
	uint	vertexOffset;	// into the meshlet vertex pool (entries are geometry local vertex indexes)
	uint	triangleOffset;	// into the meshlet triangle pool (one uint per triangle: a | b << 8 | c << 16)
	uint	vertexCount;
	uint	triangleCount;
	vec4	sphere;			// object space bounding sphere
	vec4	coneApex;		// normal cone for backface culling (meshoptimizer's cluster bounds)
	vec4	coneAxisCutoff;
	// the piece this cluster is a version of, and the coarser one that replaces it
	vec4	lodSphere;
	vec4	parentSphere;
	float	lodError;		// object space units; negative = full detail
	float	parentError;	// huge = nothing coarser exists
	uint	lodPad0;
	uint	lodPad1;
};

struct Instance {
	vec4	model[3];		// rows of the object to world matrix
	vec4	prevModel[3];	// last frame's
	uint	geometry;
	uint	material;		// material decl index
	uint	flags;
	uint	entity;			// render entity index + 1, 0 = world
	uint	persistentId;	// stable across frames (last frame visibility), see vk_scene.cpp
	uint	alphaTexture;	// perforated: bindless slot | sampler << 24 of the alpha tested stage
	float	alphaRef;		// perforated: alpha test reference
	uint	area;			// the area of the level this is the geometry of + 1, 0 = anything else
	// the alpha tested stage's texture matrix (scale, scroll, rotate)
	vec4	alphaMatrix[2];	// s, t rows: dot( row.xy, st ) + row.w
};

const uint INSTANCE_OPAQUE			= 1u;
const uint INSTANCE_PERFORATED		= 2u;
const uint INSTANCE_TRANSLUCENT		= 4u;
const uint INSTANCE_WEAPON			= 8u;
const uint INSTANCE_MODEL_HACK		= 16u;
const uint INSTANCE_NO_SHADOWS		= 32u;
const uint INSTANCE_TWO_SIDED		= 64u;	// no backface culling
const uint INSTANCE_BACK_SIDED		= 128u;	// culls the other side (CT_BACK_SIDED)
// which pass draws the instance
const uint INSTANCE_VISBUFFER		= 256u;	// opaque / alpha tested: visibility buffer and material passes
const uint INSTANCE_DECAL			= 512u;	// lit decal: blended into the G-buffer by the decal pass
// ray tracing world only
const uint INSTANCE_RT_ONLY			= 1024u;	// a shadow caster outside the view: in the TLAS, not drawn
const uint INSTANCE_CASTS_SHADOWS	= 2048u;	// in a light's caster list this frame
// polygonOffset materials win the depth test against coplanar surfaces
const uint INSTANCE_POLYGON_OFFSET	= 4096u;
const uint INSTANCE_OWN_DEPTH		= 8192u;	// rasterized again for the view's depth (vk_local.h)
// a twin instance draws the other side (vk_local.h)
const uint INSTANCE_BACK_TWIN		= 32768u;
const uint INSTANCE_ANIMATED		= 65536u;
// what the decal volumes need to know (vk_local.h)
const uint INSTANCE_NO_DECALS		= 4194304u;
const uint INSTANCE_LEVEL			= 8388608u;
const uint INSTANCE_HAIR			= 16777216u;

// material inputs of an instance (vkGpuSurface_t), registers already evaluated
struct Surface {
	uint	flags;				// SURFACE_*
	uint	diffuseTexture;		// bindless slot | sampler << 24
	uint	bumpTexture;
	uint	specularTexture;
	uint	emissiveTexture;
	uint	pbrTexture;			// ORM: occlusion, roughness, metalness
	float	roughness;			// < 0: from the ORM map
	float	metalness;			// < 0: from the ORM map
	vec4	diffuseColor;
	vec4	specularColor;
	vec4	emissiveColor;
	vec4	diffuseMatrix[2];	// s, t rows: dot( row.xy, st ) + row.w
	vec4	bumpMatrix[2];
	vec4	specularMatrix[2];
	vec4	emissiveMatrix[2];
	// blend layers (SURFACE_BLEND only)
	vec4	layerScale;			// st scale of layer 1-3, w = number of layers. Transmitting decals: optical depth (rgb)
	uint	layerTextures[9];	// bump, diffuse, specular of layer 1, 2, 3
	float	blendContrast;
	// skin subsurface scattering (SURFACE_SSS only)
	uint	sssTexture;			// subsurfaceMap (white without one), in the diffuse map's texture space
	uint	sssParms;			// unorm16 strength | unorm16 width / 4 << 16
	// virtual texturing: page table region and texture index | max level << 4 | layers << 8 | log2( pages ) << 12
	uint	vtBase;
	uint	vtInfo;
	uint	wetness;			// unorm16 water on floors | unorm16 on walls << 16
	uint	sheen;				// unorm16 wet film on flesh and eyes
	// the fine texture that shows up close (detail_surface.glsl)
	uint	detailTexture;		// bindless slot | sampler << 24
	uint	detailParms;		// 6 bits each: normal, shade, roughness strength (63 = 2.0), fade bias; 8 bits: scale. 0 = none
	uint	weather;			// dust | grime << 10 | rust << 20 the material takes at most, 10 bits each (weather.comp)
	uint	shine;				// brushed metal, lacquer, cloth: kind | 7 bits << 2 | 7 bits << 9 (shine_gbuffer.glsl), 0 = none
	uint	wrinkle;			// skin_wrinkles.glsl, 0 = none: depth / 4 in 15 bits | 32768 debug | unorm16 fold distance / 4 << 16
	uint	unused0, unused1, unused2;
};

const uint SURFACE_LIT					= 1u;
const uint SURFACE_PBR					= 2u;
const uint SURFACE_EMISSIVE				= 4u;
const uint SURFACE_VERTEX_COLOR			= 8u;
const uint SURFACE_INVERSE_VERTEX_COLOR	= 16u;
const uint SURFACE_EMISSIVE_VERTEX_COLOR	= 32u;
const uint SURFACE_BLEND					= 64u;
// skin subsurface scattering (r_sss, vk_sss.cpp)
const uint SURFACE_SSS					= 128u;	// writes the scattering mask into G-buffer params.ba
const uint SURFACE_SSS_TONE				= 256u;	// only skin colored diffuse texels scatter (r_sssAutoMaterials)
const uint SURFACE_VT					= 512u;	// virtual textured (vtBase / vtInfo)
// off screen instance with a record for glass, a neutral grey for everything else
const uint SURFACE_RT_ONLY				= 2048u;
const uint SURFACE_SCREEN				= 4096u;	// a monitor's light, known to rays only
const uint SURFACE_ADDS					= 8192u;	// a decal that lightens what is below and never covers it
const uint SURFACE_ADDS_LINEAR			= 16384u;	// ... in amounts of light (r_vkLinearLight)
const uint SURFACE_SKY					= 32768u;	// the sky of Mars: rays see its map (emissiveTexture) in their direction
const uint SURFACE_WET					= 1024u;	// a clear liquid (decalTransmittance)
const uint SURFACE_HAIR					= 131072u;	// strands (idMaterial::IsHair)
const uint SURFACE_EYE					= 65536u;	// an eyeball worked out from the vertexes of its patch (eye_surface.glsl)

// G-buffer shading models (params.g * 255)
const uint SHADING_DOOM					= 0u;	// diffuse + specular color, Doom 3's lighting model
const uint SHADING_PBR					= 1u;	// GGX metal / roughness (PBRShading.h)
const uint SHADING_UNLIT				= 2u;	// emissive only
const uint SHADING_WET				= 3u;	// diffuse + a smooth liquid's reflection (wet_surface.glsl)
const uint SHADING_HAIR				= 4u;	// strands; the specular color holds their direction (hair_surface.glsl)
const uint SHADING_EYE				= 8u;	// an eye; the specular color holds the normal below its clear front (eye_surface.glsl)
const float EYE_F0					= 0.025;	// what the tear film of an eye mirrors head on
// PBR with a highlight of its own kind; the specular color holds its numbers (shine_gbuffer.glsl)
const uint SHADING_BRUSHED			= 5u;	// brushed metal: the highlight is a streak across the brushing
const uint SHADING_LACQUER			= 6u;	// a clear, smooth coat over the paint
const uint SHADING_CLOTH			= 7u;	// fibres that light up towards the edges

/*
====================
ShadingIsPBR

	Albedo, roughness and metalness mean what they mean for SHADING_PBR
====================
*/
bool ShadingIsPBR( uint model ) {
	return model == SHADING_PBR || ( model >= SHADING_BRUSHED && model <= SHADING_CLOTH );
}

/*
====================
ShadingKeepsSpecular

	The specular color of the G-buffer holds numbers of the model, not a color: never blend or scale it
====================
*/
bool ShadingKeepsSpecular( uint model ) {
	return model >= SHADING_HAIR && model <= SHADING_EYE;
}

// what the visibility buffer draws: one entry per cluster
struct Cluster {
	uint	instance;		// index into this view's instances
	uint	meshlet;		// cluster index within the instance's geometry
};

// visibility buffer pixel: cluster entry << VIS_TRI_BITS | triangle in the cluster; VIS_EMPTY = nothing
const uint VIS_TRI_BITS				= 7u;
const uint VIS_EMPTY				= 0xffffffffu;
const uint VIS_FLAG_NO_OCCLUSION	= 1u;	// counts.w: everything counts as visible last frame
// subviews (mirrors, cameras, portal skies) and GUI 3D views
const uint VIS_FLAG_MIRROR			= 2u;	// counts.w: the view matrix mirrors, screen winding flips
const uint VIS_FLAG_NO_HISTORY		= 4u;	// counts.w: don't write the visibility the next frame reads

// per view constants of the GPU-driven passes, std140. Mirrors vkViewConstants_t in vk_local.h.
struct ViewConstants {
	mat4	viewProj;			// world to Vulkan clip space (depth 0..1)
	mat4	prevViewProj;		// last frame's
	vec4	viewOrigin;			// world space
	vec4	frustum[5];			// world space planes, normals point out
	vec4	renderSize;			// width, height, 1 / width, 1 / height of the rendered area
	vec4	hzbSize;			// mip 0 width, height, number of mips, weapon FOV clip scale
	uvec4	counts;				// instances, cluster capacity per list, frame number, VIS_FLAG_* bits
	vec4	clipPlane;			// world space, visible side positive, (0,0,0,1) when unused
	vec4	lodParms;			// pixels per unit at distance 1 / allowed pixels, 0, 0, 0
};

/*
====================
TransformPoint
====================
*/
vec3 TransformPoint( const vec4 rows[3], vec3 p ) {
	return vec3( dot( rows[0].xyz, p ) + rows[0].w, dot( rows[1].xyz, p ) + rows[1].w, dot( rows[2].xyz, p ) + rows[2].w );
}

/*
====================
TransformST

	A stage's texture matrix applied to texture coordinates
====================
*/
vec2 TransformST( const vec4 rows[2], vec2 st ) {
	return vec2( dot( rows[0].xy, st ) + rows[0].w, dot( rows[1].xy, st ) + rows[1].w );
}

/*
====================
TransformBounds

	World space box of an object space box (Arvo: center moves with the matrix, extents with |matrix|)
====================
*/
void TransformBounds( const vec4 rows[3], vec3 bmin, vec3 bmax, out vec3 center, out vec3 extents ) {
	vec3 c = ( bmin + bmax ) * 0.5;
	vec3 e = ( bmax - bmin ) * 0.5;
	center = TransformPoint( rows, c );
	extents = vec3( dot( abs( rows[0].xyz ), e ), dot( abs( rows[1].xyz ), e ), dot( abs( rows[2].xyz ), e ) );
}
