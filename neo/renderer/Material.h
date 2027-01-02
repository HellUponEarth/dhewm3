/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

#ifndef __MATERIAL_H__
#define __MATERIAL_H__

#include "idlib/containers/List.h"
#include "idlib/containers/StrList.h"	// Code Modification - Blend Layers: blendLayerNames
#include "idlib/Lexer.h"
#include "idlib/math/Vector.h"	// Code Modification - Decal Transmittance
#include "framework/DeclManager.h"

/*
===============================================================================

	Material

===============================================================================
*/

class idImage;
class idCinematic;
class idUserInterface;
class idMegaTexture;

// moved from image.h for default parm
typedef enum {
	TF_LINEAR,
	TF_NEAREST,
	TF_DEFAULT				// use the user-specified r_textureFilter
} textureFilter_t;

typedef enum {
	TR_REPEAT,
	TR_CLAMP,
	TR_CLAMP_TO_BORDER,		// this should replace TR_CLAMP_TO_ZERO and TR_CLAMP_TO_ZERO_ALPHA,
							// but I don't want to risk changing it right now
	TR_CLAMP_TO_ZERO,		// guarantee 0,0,0,255 edge for projected textures,
	// set AFTER image format selection
	TR_CLAMP_TO_ZERO_ALPHA	// guarantee 0 alpha edge for projected textures,
	// set AFTER image format selection
} textureRepeat_t;

typedef struct {
	int		stayTime;		// msec for no change
	int		fadeTime;		// msec to fade vertex colors over
	float	start[4];		// vertex color at spawn (possibly out of 0.0 - 1.0 range, will clamp after calc)
	float	end[4];			// vertex color at fade-out (possibly out of 0.0 - 1.0 range, will clamp after calc)
} decalInfo_t;

typedef enum {
	DFRM_NONE,
	DFRM_SPRITE,
	DFRM_TUBE,
	DFRM_FLARE,
	DFRM_EXPAND,
	DFRM_MOVE,
	DFRM_EYEBALL,
	DFRM_PARTICLE,
	DFRM_PARTICLE2,
	DFRM_TURB
} deform_t;

// Code Modification - GPU Deformation: see idMaterial::GetGpuDeform()
typedef enum {
	GPUDEFORM_NONE,
	GPUDEFORM_SWAY,
	GPUDEFORM_FLUTTER
} gpuDeform_t;
// End of Code Modification - GPU Deformation

typedef enum {
	DI_STATIC,
	DI_SCRATCH,		// video, screen wipe, etc
	DI_CUBE_RENDER,
	DI_MIRROR_RENDER,
	DI_XRAY_RENDER,
	DI_REMOTE_RENDER
} dynamicidImage_t;

// note: keep opNames[] in sync with changes
typedef enum {
	OP_TYPE_ADD,
	OP_TYPE_SUBTRACT,
	OP_TYPE_MULTIPLY,
	OP_TYPE_DIVIDE,
	OP_TYPE_MOD,
	OP_TYPE_TABLE,
	OP_TYPE_GT,
	OP_TYPE_GE,
	OP_TYPE_LT,
	OP_TYPE_LE,
	OP_TYPE_EQ,
	OP_TYPE_NE,
	OP_TYPE_AND,
	OP_TYPE_OR,
	OP_TYPE_SOUND
} expOpType_t;

typedef enum {
	EXP_REG_TIME,

	EXP_REG_PARM0,
	EXP_REG_PARM1,
	EXP_REG_PARM2,
	EXP_REG_PARM3,
	EXP_REG_PARM4,
	EXP_REG_PARM5,
	EXP_REG_PARM6,
	EXP_REG_PARM7,
	EXP_REG_PARM8,
	EXP_REG_PARM9,
	EXP_REG_PARM10,
	EXP_REG_PARM11,

	EXP_REG_GLOBAL0,
	EXP_REG_GLOBAL1,
	EXP_REG_GLOBAL2,
	EXP_REG_GLOBAL3,
	EXP_REG_GLOBAL4,
	EXP_REG_GLOBAL5,
	EXP_REG_GLOBAL6,
	EXP_REG_GLOBAL7,

	EXP_REG_NUM_PREDEFINED
} expRegister_t;

typedef struct {
	expOpType_t		opType;
	int				a, b, c;
} expOp_t;

typedef struct {
	int				registers[4];
} colorStage_t;

typedef enum {
	TG_EXPLICIT,
	TG_DIFFUSE_CUBE,
	TG_REFLECT_CUBE,
	TG_SKYBOX_CUBE,
	TG_WOBBLESKY_CUBE,
	TG_SCREEN,			// screen aligned, for mirrorRenders and screen space temporaries
	TG_SCREEN2,
	TG_GLASSWARP
} texgen_t;

typedef struct {
	idCinematic *		cinematic;
	idImage *			image;
	texgen_t			texgen;
	bool				hasMatrix;
	int					matrix[2][3];	// we only allow a subset of the full projection matrix

	// dynamic image variables
	dynamicidImage_t	dynamic;
	int					width, height;
	int					dynamicFrameCount;
} textureStage_t;

// the order BUMP / DIFFUSE / SPECULAR is necessary for interactions to draw correctly on low end cards
typedef enum {
	SL_AMBIENT,						// execute after lighting
	SL_BUMP,
	SL_DIFFUSE,
	SL_SPECULAR
} stageLighting_t;

// cross-blended terrain textures need to modulate the color by
// the vertex color to smoothly blend between two textures
typedef enum {
	SVC_IGNORE,
	SVC_MODULATE,
	SVC_INVERSE_MODULATE
} stageVertexColor_t;

static const int	MAX_FRAGMENT_IMAGES = 8;
static const int	MAX_VERTEX_PARMS = 4;

typedef struct {
	int					vertexProgram;
	int					numVertexParms;
	int					vertexParms[MAX_VERTEX_PARMS][4];	// evaluated register indexes

	int					fragmentProgram;
	int					numFragmentProgramImages;
	idImage *			fragmentProgramImages[MAX_FRAGMENT_IMAGES];

	idMegaTexture		*megaTexture;		// handles all the binding and parameter setting
} newShaderStage_t;

typedef struct {
	int					conditionRegister;	// if registers[conditionRegister] == 0, skip stage
	stageLighting_t		lighting;			// determines which passes interact with lights
	int					drawStateBits;
	colorStage_t		color;
	bool				hasAlphaTest;
	int					alphaTestRegister;
	textureStage_t		texture;
	stageVertexColor_t	vertexColor;
	bool				ignoreAlphaTest;	// this stage should act as translucent, even
											// if the surface is alpha tested
	float				privatePolygonOffset;	// a per-stage polygon offset

	newShaderStage_t	*newStage;			// vertex / fragment program based stage
} shaderStage_t;

typedef enum {
	MC_BAD,
	MC_OPAQUE,			// completely fills the triangle, will have black drawn on fillDepthBuffer
	MC_PERFORATED,		// may have alpha tested holes
	MC_TRANSLUCENT		// blended with background
} materialCoverage_t;

typedef enum {
	SS_SUBVIEW = -3,	// mirrors, viewscreens, etc
	SS_GUI = -2,		// guis
	SS_BAD = -1,
	SS_OPAQUE,			// opaque

	SS_PORTAL_SKY,

	SS_DECAL,			// scorch marks, etc.

	SS_FAR,
	SS_MEDIUM,			// normal translucent
	SS_CLOSE,

	SS_ALMOST_NEAREST,	// gun smoke puffs

	SS_NEAREST,			// screen blood blobs

	SS_POST_PROCESS = 100	// after a screen copy to texture
} materialSort_t;

typedef enum {
	CT_FRONT_SIDED,
	CT_BACK_SIDED,
	CT_TWO_SIDED
} cullType_t;

// these don't effect per-material storage, so they can be very large
const int MAX_SHADER_STAGES			= 256;

const int MAX_TEXGEN_REGISTERS		= 4;

const int MAX_ENTITY_SHADER_PARMS	= 12;

// material flags
typedef enum {
	MF_DEFAULTED				= BIT(0),
	MF_POLYGONOFFSET			= BIT(1),
	MF_NOSHADOWS				= BIT(2),
	MF_FORCESHADOWS				= BIT(3),
	MF_NOSELFSHADOW				= BIT(4),
	MF_NOPORTALFOG				= BIT(5),	// this fog volume won't ever consider a portal fogged out
	MF_EDITOR_VISIBLE			= BIT(6)	// in use (visible) per editor
} materialFlags_t;

// contents flags, NOTE: make sure to keep the defines in doom_defs.script up to date with these!
typedef enum {
	CONTENTS_SOLID				= BIT(0),	// an eye is never valid in a solid
	CONTENTS_OPAQUE				= BIT(1),	// blocks visibility (for ai)
	CONTENTS_WATER				= BIT(2),	// used for water
	CONTENTS_PLAYERCLIP			= BIT(3),	// solid to players
	CONTENTS_MONSTERCLIP		= BIT(4),	// solid to monsters
	CONTENTS_MOVEABLECLIP		= BIT(5),	// solid to moveable entities
	CONTENTS_IKCLIP				= BIT(6),	// solid to IK
	CONTENTS_BLOOD				= BIT(7),	// used to detect blood decals
	CONTENTS_BODY				= BIT(8),	// used for actors
	CONTENTS_PROJECTILE			= BIT(9),	// used for projectiles
	CONTENTS_CORPSE				= BIT(10),	// used for dead bodies
	CONTENTS_RENDERMODEL		= BIT(11),	// used for render models for collision detection
	CONTENTS_TRIGGER			= BIT(12),	// used for triggers
	CONTENTS_AAS_SOLID			= BIT(13),	// solid for AAS
	CONTENTS_AAS_OBSTACLE		= BIT(14),	// used to compile an obstacle into AAS that can be enabled/disabled
	CONTENTS_FLASHLIGHT_TRIGGER	= BIT(15),	// used for triggers that are activated by the flashlight

	// Code Modification - Quake 4 Support: Quake 4's extra content types, in bits Doom 3 leaves unused.
	// Only Quake 4 data (game profile quake4) sets them, so Doom 3 content masks never see them.
	CONTENTS_SIGHTCLIP			= BIT(16),	// blocks AI sight only
	CONTENTS_LARGESHOTCLIP		= BIT(17),	// blocks large projectiles
	CONTENTS_SHOTCLIP			= BIT(18),	// blocks projectiles and hitscans
	CONTENTS_VEHICLECLIP		= BIT(19),	// solid to vehicles
	CONTENTS_ITEMCLIP			= BIT(22),	// solid to items
	CONTENTS_FLYCLIP			= BIT(23),	// solid to flying AI
	CONTENTS_NOTACTICALFEATURES	= BIT(24),	// AAS compiler hint: no tactical features here
	CONTENTS_PROJECTILECLIP		= BIT(25),	// blocks projectiles but not hitscans (Quake 4 game code adds it to projectile clip masks)
	// End of Code Modification - Quake 4 Support

	// contents used by utils
	CONTENTS_AREAPORTAL			= BIT(20),	// portal separating renderer areas
	CONTENTS_NOCSG				= BIT(21),	// don't cut this brush with CSG operations in the editor

	CONTENTS_REMOVE_UTIL		= ~(CONTENTS_AREAPORTAL|CONTENTS_NOCSG)
} contentsFlags_t;

// surface types
const int NUM_SURFACE_BITS		= 4;
const int MAX_SURFACE_TYPES		= 1 << NUM_SURFACE_BITS;

typedef enum {
	SURFTYPE_NONE,					// default type
	SURFTYPE_METAL,
	SURFTYPE_STONE,
	SURFTYPE_FLESH,
	SURFTYPE_WOOD,
	SURFTYPE_CARDBOARD,
	SURFTYPE_LIQUID,
	SURFTYPE_GLASS,
	SURFTYPE_PLASTIC,
	SURFTYPE_RICOCHET,
	SURFTYPE_10,
	SURFTYPE_11,
	SURFTYPE_12,
	SURFTYPE_13,
	SURFTYPE_14,
	SURFTYPE_15
} surfTypes_t;

// surface flags
typedef enum {
	SURF_TYPE_BIT0				= BIT(0),	// encodes the material type (metal, flesh, concrete, etc.)
	SURF_TYPE_BIT1				= BIT(1),	// "
	SURF_TYPE_BIT2				= BIT(2),	// "
	SURF_TYPE_BIT3				= BIT(3),	// "
	SURF_TYPE_MASK				= ( 1 << NUM_SURFACE_BITS ) - 1,

	SURF_NODAMAGE				= BIT(4),	// never give falling damage
	SURF_SLICK					= BIT(5),	// effects game physics
	SURF_COLLISION				= BIT(6),	// collision surface
	SURF_LADDER					= BIT(7),	// player can climb up this surface
	SURF_NOIMPACT				= BIT(8),	// don't make missile explosions
	SURF_NOSTEPS				= BIT(9),	// no footstep sounds
	SURF_DISCRETE				= BIT(10),	// not clipped or merged by utilities
	SURF_NOFRAGMENT				= BIT(11),	// dmap won't cut surface at each bsp boundary
	SURF_NULLNORMAL				= BIT(12),	// renderbump will draw this surface as 0x80 0x80 0x80, which
											// won't collect light from any angle
	SURF_BOUNCE					= BIT(13)	// Code Modification - Quake 4 Support: projectiles bounce off it
} surfaceFlags_t;

class idSoundEmitter;

class idMaterial : public idDecl {
public:
						idMaterial();
	virtual				~idMaterial();

	virtual size_t		Size( void ) const;
	virtual bool		SetDefaultText( void );
	virtual const char *DefaultDefinition( void ) const;
	virtual bool		Parse( const char *text, const int textLength );
	virtual void		FreeData( void );
	virtual void		Print( void ) const;

	//BSM Nerve: Added for material editor
	bool				Save( const char *fileName = NULL );

						// returns the internal image name for stage 0, which can be used
						// for the renderer CaptureRenderToImage() call
						// I'm not really sure why this needs to be virtual...
	virtual const char	*ImageName( void ) const;

	void				ReloadImages( bool force ) const;

						// returns number of stages this material contains
	const int			GetNumStages( void ) const { return numStages; }

						// get a specific stage
	const shaderStage_t *GetStage( const int index ) const { assert(index >= 0 && index < numStages); return &stages[index]; }

						// returns true if the material will draw anything at all.  Triggers, portals,
						// etc, will not have anything to draw.  A not drawn surface can still castShadow,
						// which can be used to make a simplified shadow hull for a complex object set
						// as noShadow
	bool				IsDrawn( void ) const { return ( numStages > 0 || entityGui != 0 || gui != NULL ); }

						// returns true if the material will draw any non light interaction stages
	bool				HasAmbient( void ) const { return ( numAmbientStages > 0 ); }

						// returns true if material has a gui
	bool				HasGui( void ) const { return ( entityGui != 0 || gui != NULL ); }

						// returns true if the material will generate another view, either as
						// a mirror or dynamic rendered image
	bool				HasSubview( void ) const { return hasSubview; }

						// returns true if the material will generate shadows, not making a
						// distinction between global and no-self shadows
	bool				SurfaceCastsShadow( void ) const { return TestMaterialFlag( MF_FORCESHADOWS ) || !TestMaterialFlag( MF_NOSHADOWS ); }

						// returns true if the material will generate interactions with fog/blend lights
						// All non-translucent surfaces receive fog unless they are explicitly noFog
	bool				ReceivesFog( void ) const { return ( IsDrawn() && !noFog && coverage != MC_TRANSLUCENT ); }

						// returns true if the material will generate interactions with normal lights
						// Many special effect surfaces don't have any bump/diffuse/specular
						// stages, and don't interact with lights at all
	bool				ReceivesLighting( void ) const { return numAmbientStages != numStages; }

						// returns true if the material should generate interactions on sides facing away
						// from light centers, as with noshadow and noselfshadow options
	bool				ReceivesLightingOnBackSides( void ) const { return ( materialFlags & (MF_NOSELFSHADOW|MF_NOSHADOWS) ) != 0; }

						// Standard two-sided triangle rendering won't work with bump map lighting, because
						// the normal and tangent vectors won't be correct for the back sides.  When two
						// sided lighting is desired. typically for alpha tested surfaces, this is
						// addressed by having CleanupModelSurfaces() create duplicates of all the triangles
						// with apropriate order reversal.
	bool				ShouldCreateBackSides( void ) const { return shouldCreateBackSides; }

						// characters and models that are created by a complete renderbump can use a faster
						// method of tangent and normal vector generation than surfaces which have a flat
						// renderbump wrapped over them.
	bool				UseUnsmoothedTangents( void ) const { return unsmoothedTangents; }

	// Code Modification - Virtual Texturing: name of the virtual texture ("virtualTexture <name>" keyword)
	// the light interactions sample when r_virtualTexture is on, NULL if the material has none.
	const char *		GetVirtualTexture( void ) const { return virtualTexture.Length() ? virtualTexture.c_str() : NULL; }
	// End of Code Modification - Virtual Texturing

	// Code Modification - Mesh Decals: 1 = "meshDecal" keyword, -1 = "noMeshDecal" keyword, 0 = automatic
	// (see R_MeshDecals_IsDecalMaterial in tr_meshdecals.cpp).
	int					GetMeshDecalMode( void ) const { return meshDecalMode; }
	float				GetWetness( void ) const { return wetness; }	// Code Modification - Wet Rooms: "wetness <0-1>", < 0 = not set
	// Code Modification - Skin Wrinkles: "wrinkles <depth> [<distance>]" scales how deep the folds of an animated model's
	// skin get and how far apart they are (1 1 = as r_vkSkinWrinkleStrength and r_vkSkinWrinkleSize say),
	// "noWrinkles" is depth 0. < 0 = not set, the renderer decides by the material's name
	float				GetWrinkleDepth( void ) const { return wrinkleDepth; }
	float				GetWrinkleDistance( void ) const { return wrinkleDistance; }
	// End of Code Modification - Skin Wrinkles
	// Code Modification - Detail Textures: the fine second texture that shows up close (DetailTextures.h).
	// "detailKind <kind> [strength]" picks a built-in one (metal, stone, rock, skin, cloth, plastic, wood) or "none";
	// "detailMap <image> [size]" brings the material's own, size = units of the world one repeat covers.
	int					GetDetailKind( void ) const { return detailKind; }			// detailKind_t, DETAIL_AUTOMATIC = not set
	float				GetDetailStrength( void ) const { return detailStrength; }	// 1 = as the kind is made
	float				GetDetailSize( void ) const { return detailSize; }			// <= 0: the kind's own
	idImage *			GetDetailImage( void ) const;								// NULL without "detailMap"
	// End of Code Modification - Detail Textures
	// Code Modification - Weathering: "weathering <dust> <grime> <rust>", 0-1 each: how much of each the engine adds to this
	// material instead of the guess from its name (Vulkan/vk_weather.cpp). NULL = not set.
	const float *		GetWeathering( void ) const { return weathering[0] >= 0.0f ? weathering : NULL; }
	// End of Code Modification - Weathering
	// Code Modification - Particle Stop At Hit: "particleStopAtHit" keyword, particles of this material vanish at
	// their first hit with r_vkParticleCollisions instead of bouncing
	bool				ParticleStopsAtHit( void ) const { return particleStopAtHit; }
	// End of Code Modification - Particle Stop At Hit
	// End of Code Modification - Mesh Decals

	// Code Modification - PBR Materials: optional physically based reflectance data, read by the
	// reflection passes (SSR, reflection probes, ray traced reflections) when r_pbr is enabled.
	// "pbrMap <image>" is an ORM image in the diffuse map's texture space (glTF convention:
	// R = ambient occlusion, G = roughness, B = metalness); "pbrParms <roughness> <metalness>"
	// gives constants that override the map's channels (-1 = from the map).
	// Code Modification - PBR Direct Lighting: with r_pbr 1 direct lighting uses them as well
	// (GGX model of PBRShading.h); the specular stage is then replaced by the microfacet lobe.
	bool				HasPBR( void ) const { return pbrImageName.Length() > 0 || pbrRoughness >= 0.0f || pbrMetalness >= 0.0f; }
	idImage *			GetPBRImage( void ) const;	// white when the material only has pbrParms
	float				GetPBRRoughness( void ) const { return pbrRoughness; }	// < 0: from the map
	float				GetPBRMetalness( void ) const { return pbrMetalness; }	// < 0: from the map
	// End of Code Modification - PBR Materials

	// Code Modification - Decal Transmittance: a lit decal that is a clear, coloured liquid (blood). It has no
	// colour of its own: light passes it on the way to the surface below and back, so it tints that surface.
	// An opaque material with it (the 3D blood) reflects like a liquid and gets blood's red from r_vkLiquidBody.
	// "decalTransmittance <r> <g> <b> <depthMM>" is the light left after depthMM millimetres, "decalThickness
	// <maxMM>" the thickness where the diffuse map is white (its rgb is the thickness, its alpha the coverage).
	bool				HasDecalTransmittance( void ) const { return decalThickness > 0.0f && decalTransmittanceDepth > 0.0f; }
	// optical depth of the way in and out where the diffuse map is white: light left = 2 ^ -( depth * map )
	idVec3				GetDecalOpticalDepth( void ) const;
	// End of Code Modification - Decal Transmittance

	// Code Modification - Liquid Overlay: "postProcessOverlay <material>" draws a second material on
	// the same geometry, sorted as a post process (it can sample _currentRender), while this
	// material keeps its own sort, coverage and lighting. Used by the d3remaster liquids to ripple
	// and reflect lava, slime and water that are drawn and lit normally.
	const idMaterial *	GetPostProcessOverlay( void ) const;	// NULL when none
	// End of Code Modification - Liquid Overlay

	// Code Modification - Blend Layers: "blendLayer <material> [scale]" (up to MAX_BLEND_LAYERS) adds
	// materials that are painted over this one with the level editor's paint tool, Doom Eternal
	// style. The painted weights live in a per map volume (maps/<map>.blendpaint) and are only drawn
	// with r_blendLayers 1; otherwise the material renders exactly as its own stages say.
	// "blendContrast <value>" sets how much the layers' height (diffuse brightness) sharpens the
	// transition (0 = plain cross fade).
	static const int	MAX_BLEND_LAYERS = 3;
	int					GetNumBlendLayers( void ) const { return blendLayerNames.Num(); }
	const char *		GetBlendLayerName( int index ) const { return blendLayerNames[index].c_str(); }
	const idMaterial *	GetBlendLayer( int index ) const;	// NULL if missing (looked up on first use)
	float				GetBlendLayerScale( int index ) const { return blendLayerScales[index]; }
	float				GetBlendContrast( void ) const { return blendContrast; }
	// End of Code Modification - Blend Layers

	// Code Modification - Subsurface Scattering: screen space skin scattering (r_sss, tr_postprocess.cpp).
	// "subsurface" marks a material as skin, "subsurfaceParms <strength> <width>" sets how much light
	// scatters (0..1) and the scatter radius relative to r_sssWidth, "subsurfaceMap <image>" scales the
	// strength per texel in the diffuse map's texture space (e.g. black for teeth, eyes, eyebrows), and
	// "noSubsurface" stops r_sssAutoMaterials from picking the material.
	float				GetSubsurfaceStrength( void ) const;	// 0 = no scattering
	float				GetSubsurfaceWidth( void ) const { return subsurfaceWidth; }
	bool				IsSubsurfaceAuto( void ) const;			// strength comes from r_sssAutoMaterials (skin tone test applies)
	idImage *			GetSubsurfaceImage( void ) const;		// white when the material has no subsurfaceMap
	// End of Code Modification - Subsurface Scattering

	// Code Modification - GPU Deformation: wind motion of foliage and cloth, computed on the GPU by the
	// Vulkan renderer every frame (vk_deform.cpp, r_vkDeform). The CPU deforms above stay as they are.
	// "sway <amplitude> <frequency> <height>": plants and trees bend in the wind, held at their base: the
	// displacement grows with the square of the height above the model's lowest point, amplitude world
	// units at <height> units up. "flutter <amplitude> <frequency> <length>": banners, flags and cloth
	// ripple in waves travelling <length> units along the wind, held at their top edge.
	gpuDeform_t			GetGpuDeform( void ) const { return gpuDeform; }
	const float *		GetGpuDeformParms( void ) const { return gpuDeformParms; }	// amplitude, frequency, height / length
	// End of Code Modification - GPU Deformation

	// Code Modification - Texture Relief: real 3D geometry from a texture, built by the Vulkan renderer for map brushes
	// and patches (vk_relief.cpp, r_vkRelief).
	// "displacementMap <image>" is a height map (white = high) in the bump map's texture space;
	// "displacementParms <scale> <bias>": scale is the depth in world units from white to black (default 2), bias the
	// height that stays on the surface when r_vkReliefOutward is on (default 0.5). Without a displacementMap the
	// heights are recovered from the normal map (r_vkReliefAuto); "noDisplacement" turns both off.
	const char *		GetDisplacementImageName( void ) const { return displacementImageName.c_str(); }	// "" = none
	float				GetDisplacementScale( void ) const { return displacementScale; }
	float				GetDisplacementBias( void ) const { return displacementBias; }
	bool				NoDisplacement( void ) const { return noDisplacement; }
	// End of Code Modification - Texture Relief

						// by default, monsters can have blood overlays placed on them, but this can
						// be overrided on a per-material basis with the "noOverlays" material command.
						// This will always return false for translucent surfaces
	bool				AllowOverlays( void ) const { return allowOverlays; }

						// MC_OPAQUE, MC_PERFORATED, or MC_TRANSLUCENT, for interaction list linking and
						// dmap flood filling
						// The depth buffer will not be filled for MC_TRANSLUCENT surfaces
						// FIXME: what do nodraw surfaces return?
	materialCoverage_t	Coverage( void ) const { return coverage; }

						// returns true if this material takes precedence over other in coplanar cases
	bool				HasHigherDmapPriority( const idMaterial &other ) const { return ( IsDrawn() && !other.IsDrawn() ) ||
																						( Coverage() < other.Coverage() ); }

						// returns a idUserInterface if it has a global gui, or NULL if no gui
	idUserInterface	*	GlobalGui( void ) const { return gui; }

						// a discrete surface will never be merged with other surfaces by dmap, which is
						// necessary to prevent mutliple gui surfaces, mirrors, autosprites, and some other
						// special effects from being combined into a single surface
						// guis, merging sprites or other effects, mirrors and remote views are always discrete
	bool				IsDiscrete( void ) const { return ( entityGui || gui || deform != DFRM_NONE || (int)sort == SS_SUBVIEW ||
												( surfaceFlags & SURF_DISCRETE ) != 0 ); }

						// Normally, dmap chops each surface by every BSP boundary, then reoptimizes.
						// For gigantic polygons like sky boxes, this can cause a huge number of planar
						// triangles that make the optimizer take forever to turn back into a single
						// triangle.  The "noFragment" option causes dmap to only break the polygons at
						// area boundaries, instead of every BSP boundary.  This has the negative effect
						// of not automatically fixing up interpenetrations, so when this is used, you
						// should manually make the edges of your sky box exactly meet, instead of poking
						// into each other.
	bool				NoFragment( void ) const { return ( surfaceFlags & SURF_NOFRAGMENT ) != 0; }

	//------------------------------------------------------------------
	// light shader specific functions, only called for light entities

						// lightshader option to fill with fog from viewer instead of light from center
	bool				IsFogLight() const { return fogLight; }

						// perform simple blending of the projection, instead of interacting with bumps and textures
	bool				IsBlendLight() const { return blendLight; }

						// an ambient light has non-directional bump mapping and no specular
	bool				IsAmbientLight() const { return ambientLight; }

						// implicitly no-shadows lights (ambients, fogs, etc) will never cast shadows
						// but individual light entities can also override this value
	bool				LightCastsShadows() const { return TestMaterialFlag( MF_FORCESHADOWS ) ||
								( !fogLight && !ambientLight && !blendLight && !TestMaterialFlag( MF_NOSHADOWS ) ); }

						// fog lights, blend lights, ambient lights, etc will all have to have interaction
						// triangles generated for sides facing away from the light as well as those
						// facing towards the light.  It is debatable if noshadow lights should effect back
						// sides, making everything "noSelfShadow", but that would make noshadow lights
						// potentially slower than normal lights, which detracts from their optimization
						// ability, so they currently do not.
	bool				LightEffectsBackSides() const { return fogLight || ambientLight || blendLight; }

						// NULL unless an image is explicitly specified in the shader with "lightFalloffShader <image>"
	idImage	*			LightFalloffImage() const { return lightFalloffImage; }

	//------------------------------------------------------------------

						// returns the renderbump command line for this shader, or an empty string if not present
	const char *		GetRenderBump() const { return renderBump; };

						// set specific material flag(s)
	void				SetMaterialFlag( const int flag ) const { materialFlags |= flag; }

						// clear specific material flag(s)
	void				ClearMaterialFlag( const int flag ) const { materialFlags &= ~flag; }

						// test for existance of specific material flag(s)
	bool				TestMaterialFlag( const int flag ) const { return ( materialFlags & flag ) != 0; }

						// get content flags
	const int			GetContentFlags( void ) const { return contentFlags; }

						// get surface flags
	const int			GetSurfaceFlags( void ) const { return surfaceFlags; }

						// gets name for surface type (stone, metal, flesh, etc.)
	const surfTypes_t	GetSurfaceType( void ) const { return static_cast<surfTypes_t>( surfaceFlags & SURF_TYPE_MASK ); }

						// get material description
	const char *		GetDescription( void ) const { return desc; }

						// get sort order
	const float			GetSort( void ) const { return sort; }
						// this is only used by the gui system to force sorting order
						// on images referenced from tga's instead of materials.
						// this is done this way as there are 2000 tgas the guis use
	void				SetSort( float s ) const { sort = s; };

						// DFRM_NONE, DFRM_SPRITE, etc
	deform_t			Deform( void ) const { return deform; }

						// flare size, expansion size, etc
	const int			GetDeformRegister( int index ) const { return deformRegisters[index]; }

						// particle system to emit from surface and table for turbulent
	const idDecl		*GetDeformDecl( void ) const { return deformDecl; }

						// currently a surface can only have one unique texgen for all the stages
	texgen_t			Texgen() const;

						// wobble sky parms
	const int *			GetTexGenRegisters( void ) const { return texGenRegisters; }

						// get cull type
	const cullType_t	GetCullType( void ) const { return cullType; }

	float				GetEditorAlpha( void ) const { return editorAlpha; }

	int					GetEntityGui( void ) const { return entityGui; }

	decalInfo_t			GetDecalInfo( void ) const { return decalInfo; }

						// spectrums are used for "invisible writing" that can only be
						// illuminated by a light of matching spectrum
	int					Spectrum( void ) const { return spectrum; }

	float				GetPolygonOffset( void ) const { return polygonOffset; }

	float				GetSurfaceArea( void ) const { return surfaceArea; }
	void				AddToSurfaceArea( float area ) { surfaceArea += area; }

	//------------------------------------------------------------------

						// returns the length, in milliseconds, of the videoMap on this material,
						// or zero if it doesn't have one
	int					CinematicLength( void ) const;


	void				ResetCinematicTime( int time ) const;

	void				UpdateCinematic( int time ) const;

	//------------------------------------------------------------------

						// gets an image for the editor to use
	idImage *			GetEditorImage( void ) const;
	int					GetImageWidth( void ) const;
	int					GetImageHeight( void ) const;


						// just for resource tracking
	void				SetImageClassifications( int tag ) const;

	//------------------------------------------------------------------

						// returns number of registers this material contains
	const int			GetNumRegisters() const { return numRegisters; }

						// regs should point to a float array large enough to hold GetNumRegisters() floats
	void				EvaluateRegisters( float *regs, const float entityParms[MAX_ENTITY_SHADER_PARMS],
											const struct viewDef_s *view, idSoundEmitter *soundEmitter = NULL ) const;

						// if a material only uses constants (no entityParm or globalparm references), this
						// will return a pointer to an internal table, and EvaluateRegisters will not need
						// to be called.  If NULL is returned, EvaluateRegisters must be used.
	const float *		ConstantRegisters() const;

	bool				SuppressInSubview() const				{ return suppressInSubview; };
	bool				IsPortalSky() const						{ return portalSky; };
	void				AddReference();

private:
	// parse the entire material
	void				CommonInit();
	void				ParseMaterial( idLexer &src );
	bool				MatchToken( idLexer &src, const char *match );
	void				ParseSort( idLexer &src );
	void				ParseBlend( idLexer &src, shaderStage_t *stage );
	void				ParseVertexParm( idLexer &src, newShaderStage_t *newStage );
	void				ParseFragmentMap( idLexer &src, newShaderStage_t *newStage );
	void				ParseStage( idLexer &src, const textureRepeat_t trpDefault = TR_REPEAT );
	void				ParseDeform( idLexer &src );
	void				ParseDecalInfo( idLexer &src );
	bool				CheckSurfaceParm( idToken *token );
	int					GetExpressionConstant( float f );
	int					GetExpressionTemporary( void );
	expOp_t	*			GetExpressionOp( void );
	int					EmitOp( int a, int b, expOpType_t opType );
	int					ParseEmitOp( idLexer &src, int a, expOpType_t opType, int priority );
	int					ParseTerm( idLexer &src );
	int					ParseExpressionPriority( idLexer &src, int priority );
	int					ParseExpression( idLexer &src );
	void				ClearStage( shaderStage_t *ss );
	int					NameToSrcBlendMode( const idStr &name );
	int					NameToDstBlendMode( const idStr &name );
	void				MultiplyTextureMatrix( textureStage_t *ts, int registers[2][3] );	// FIXME: for some reason the const is bad for gcc and Mac
	void				SortInteractionStages();
	void				AddImplicitStages( const textureRepeat_t trpDefault = TR_REPEAT );
	void				AddVirtualTextureStages( const textureRepeat_t trpDefault = TR_REPEAT );	// Code Modification - Virtual Texturing
	void				CheckForConstantRegisters();

private:
	idStr				desc;				// description
	idStr				renderBump;			// renderbump command options, without the "renderbump" at the start

	idImage	*			lightFalloffImage;

	int					entityGui;			// draw a gui with the idUserInterface from the renderEntity_t
											// non zero will draw gui, gui2, or gui3 from renderEnitty_t
	mutable idUserInterface	*gui;			// non-custom guis are shared by all users of a material

	bool				noFog;				// surface does not create fog interactions

	int					spectrum;			// for invisible writing, used for both lights and surfaces

	float				polygonOffset;

	int					contentFlags;		// content flags
	int					surfaceFlags;		// surface flags
	mutable int			materialFlags;		// material flags

	decalInfo_t			decalInfo;


	mutable	float		sort;				// lower numbered shaders draw before higher numbered
	deform_t			deform;
	int					deformRegisters[4];		// numeric parameter for deforms
	const idDecl		*deformDecl;			// for surface emitted particle deforms and tables

	int					texGenRegisters[MAX_TEXGEN_REGISTERS];	// for wobbleSky

	materialCoverage_t	coverage;
	cullType_t			cullType;			// CT_FRONT_SIDED, CT_BACK_SIDED, or CT_TWO_SIDED
	bool				shouldCreateBackSides;

	bool				fogLight;
	bool				blendLight;
	bool				ambientLight;
	bool				unsmoothedTangents;
	bool				hasSubview;			// mirror, remote render, etc
	bool				allowOverlays;

	int					numOps;
	expOp_t *			ops;				// evaluate to make expressionRegisters

	int					numRegisters;																			//
	float *				expressionRegisters;

	float *				constantRegisters;	// NULL if ops ever reference globalParms or entityParms

	int					numStages;
	int					numAmbientStages;

	shaderStage_t *		stages;

	struct mtrParsingData_s	*pd;			// only used during parsing

	float				surfaceArea;		// only for listSurfaceAreas

	// we defer loading of the editor image until it is asked for, so the game doesn't load up
	// all the invisible and uncompressed images.
	// If editorImage is NULL, it will atempt to load editorImageName, and set editorImage to that or defaultImage
	idStr				editorImageName;
	mutable idImage *	editorImage;		// image used for non-shaded preview
	float				editorAlpha;

	bool				suppressInSubview;
	bool				portalSky;
	int					refCount;

	// Code Modification - GPU Deformation
	gpuDeform_t			gpuDeform;
	float				gpuDeformParms[3];
	// End of Code Modification - GPU Deformation

	// Code Modification - Texture Relief (appended, so the game DLLs' view of the earlier members stays the same)
	idStr				displacementImageName;	// image program, empty = none
	float				displacementScale;
	float				displacementBias;
	bool				noDisplacement;
	// End of Code Modification - Texture Relief

	// Keep everything of ours below refCount: inline accessors like HasSubview() are compiled into game libraries, and
	// one that was built for dhewm3 would read the wrong member.
	idStr				virtualTexture;		// Code Modification - Virtual Texturing: empty = none
	float				wetness;			// Code Modification - Wet Rooms
	float				wrinkleDepth, wrinkleDistance;	// Code Modification - Skin Wrinkles
	// Code Modification - Detail Textures
	int					detailKind;
	float				detailStrength;
	float				detailSize;
	idStr				detailImageName;	// empty = no map of its own
	mutable idImage *	detailImage;		// loaded with the material
	// End of Code Modification - Detail Textures
	float				weathering[3];		// Code Modification - Weathering: dust, grime, rust; [0] < 0 = not set
	int					meshDecalMode;		// Code Modification - Mesh Decals: 1 force, -1 never, 0 automatic
	bool				particleStopAtHit;	// Code Modification - Particle Stop At Hit
	// Code Modification - PBR Materials
	idStr				pbrImageName;		// empty = no map
	mutable idImage *	pbrImage;			// loaded with the material
	float				pbrRoughness;		// < 0 = from the map
	float				pbrMetalness;		// < 0 = from the map
	// End of Code Modification - PBR Materials
	// Code Modification - Decal Transmittance
	idVec3				decalTransmittance;
	float				decalTransmittanceDepth;	// mm, 0 = not a transmitting decal
	float				decalThickness;		// mm where the diffuse map is white
	// End of Code Modification - Decal Transmittance
	// Code Modification - Liquid Overlay
	idStr						postOverlayName;	// empty = none
	mutable const idMaterial *	postOverlay;		// looked up on first use, so materials can be in any order
	mutable bool				postOverlayResolved;
	// End of Code Modification - Liquid Overlay
	// Code Modification - Blend Layers
	idStrList					blendLayerNames;
	idList<float>				blendLayerScales;
	float						blendContrast;
	mutable const idMaterial *	blendLayers[MAX_BLEND_LAYERS];	// looked up on first use, so materials can be in any order
	mutable bool				blendLayersResolved;
	// End of Code Modification - Blend Layers
	// Code Modification - Subsurface Scattering
	float				subsurfaceStrength;		// < 0 = not set in the material (r_sssAutoMaterials decides), 0 = never
	float				subsurfaceWidth;		// scale of r_sssWidth
	idStr				subsurfaceImageName;	// empty = no map
	mutable idImage *	subsurfaceImage;		// loaded with the material
	mutable int			subsurfaceAutoGen;		// r_sssAutoMaterials generation the cached match belongs to
	mutable bool		subsurfaceAutoMatch;
	// End of Code Modification - Subsurface Scattering

	// Code Modification - Glass Reflections: cache of R_GlassReflectStage(). At the end, so that the inline
	// accessors compiled into game libraries keep their offsets.
public:
	mutable int			glassStage;
	// End of Code Modification - Glass Reflections
	// Code Modification - Real Hair: also at the end, for the same reason
	bool				IsHair( void ) const { return hair; }
						// the skin of the head this hair grows on, NULL if the material doesn't name it
	const idMaterial *	HairOn( void ) const { return hairOn; }
						// this hair when a skin decl has turned HairOn() into head: another colour, or none
	const idMaterial *	HairFor( const idMaterial *head ) const;
private:
	struct hairLook_t {
		const idMaterial *	head;
		const idMaterial *	hair;
	};
	bool				hair;					// "hair"
	const idMaterial *	hairOn;					// "hairOn"
	idList<hairLook_t>	hairLooks;				// "hairWith"
	// End of Code Modification - Real Hair
	// Code Modification - Realistic Eyes: also at the end, for the same reason (Eyes.h)
public:
						// the stage with the picture of the iris that a lit eye takes the place of, -1 = not an eye
	int					EyeStage( void ) const { return eyeStage; }
						// radius of the iris in that picture, in widths of the picture
	float				EyeIrisRadius( void ) const { return eyeIrisRadius; }
private:
	int					eyeStage;
	float				eyeIrisRadius;			// "eyeIris"
	// End of Code Modification - Realistic Eyes
	// Code Modification - Surface Shine: "shine <kind> [first] [second]", brushed metal, lacquer or cloth (SurfaceShine.h).
	// Also at the end, for the same reason.
public:
	int					GetShineKind( void ) const { return shineKind; }	// shineKind_t, SHINE_UNSET (-1) without the keyword
	float				GetShineFirst( void ) const { return shineFirst; }
	float				GetShineSecond( void ) const { return shineSecond; }
private:
	int					shineKind;
	float				shineFirst;
	float				shineSecond;
	// End of Code Modification - Surface Shine
};

typedef idList<const idMaterial *> idMatList;

#endif /* !__MATERIAL_H__ */
