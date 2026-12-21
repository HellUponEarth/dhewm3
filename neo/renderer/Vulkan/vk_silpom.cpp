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

// Code Modification - SilPOM /////////////////////////////////////////////////////////////////////////
//
// Silhouette parallax occlusion mapping (SilPOM) of walls, floors and ceilings on the Vulkan renderer.
//
// Why: the d3remaster tool makes a height map for every lit material. Compute tessellation turns it into
// real geometry, but brush walls need millions of vertexes for bolt sized detail. Parallax occlusion
// mapping gets that detail per pixel for a fixed cost, and the silhouette variant also cuts the outline
// where a wall ends, so corners, pillars and floor edges show the relief instead of a straight edge.
//
// How (shaders/silpom_common.glsl for the math):
//   * Materials opt in with "silPOM" (the tool writes it for the materials of map walls, floors and
//     ceilings). With r_vkSilPOM 1 their instances get VK_INSTANCE_SILPOM (vk_scene.cpp) and go into a
//     third cluster list of the visibility buffer.
//   * The mesh shader (visbuffer_silpom.mesh) extrudes every triangle into a prism along its face normal
//     (height 0..1 = depth world units, the polygon at height bias). The fragment shader marches the view
//     ray through the height field from the face it entered through, writes the hit's depth and the
//     triangle's ID, and discards rays that leave the prism without a hit (the silhouettes). Neighbors'
//     prisms share their side walls, so a ray that leaves one through a side is picked up by the next.
//   * The material pass (material_eval.glsl) reads the hit's depth back, maps the hit point into the
//     triangle's prism and shades with those texture coordinates; view distance and motion vectors come
//     from the hit point too, so SSDO, shadows, fog, reflections and TAA all see the displaced surface.
//   * The lighting pass (lighting.comp) marches the height field from the hit point towards EVERY light
//     of the pixel's light tile (soft self shadowing), then starts the ray traced shadow above the
//     polygon, so the base mesh in the TLAS doesn't shadow the surface it belongs to.
//   * SilPOM surfaces are not tessellated (vk_tessellation.cpp): the two would displace twice.
//
// Cost: SilPOM surfaces lose the plain visibility buffer's early depth test for the ray march (it uses
// conservative depth, so occluded prisms are still rejected), and draw 7 triangles per source triangle
// (the side walls are culled unless the eye is outside them). Per covered pixel: r_vkSilPOMSteps height
// samples plus a few refinement samples in the raster pass, and r_vkSilPOMShadowSteps samples per light
// in the lighting pass. Memory: the cluster list grows by one third (8 bytes per r_vkMaxClusters).
// r_vkSilPOM 0 draws the same surfaces as before (tessellated or flat) and runs none of this.
//
// Limits: the march treats a triangle's prism as straight (face normal); on curved, smoothed meshes the
// neighbors' prisms don't share their walls exactly. The self shadow continues past a triangle's edge in
// its own plane (right for walls and floors). The path tracer (r_vkPathTracing) shades the base polygon.

#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

idCVar r_vkSilPOM( "r_vkSilPOM", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: silhouette parallax occlusion mapping of materials with the silPOM keyword (walls, floors "
	"and ceilings of the d3remaster mod); 0 draws them as before (tessellated or flat)" );
idCVar r_vkSilPOMScale( "r_vkSilPOMScale", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: scale of every SilPOM depth", 0.0f, 4.0f );
idCVar r_vkSilPOMOutward( "r_vkSilPOMOutward", "0", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: 1 = SilPOM raises the bright parts above the polygon by the material's bias (mid grey on the "
	"polygon), 0 = the height field only goes into the surface (white on the polygon, like r_vkTessOutward 0)" );
idCVar r_vkSilPOMSteps( "r_vkSilPOMSteps", "32", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: SilPOM height samples of a grazing view ray (a ray along the normal takes a quarter)", 4, 128 );
idCVar r_vkSilPOMShadows( "r_vkSilPOMShadows", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: SilPOM surfaces shadow themselves from every light" );
idCVar r_vkSilPOMShadowSteps( "r_vkSilPOMShadowSteps", "16", CVAR_RENDERER | CVAR_INTEGER | CVAR_ARCHIVE,
	"Vulkan renderer: height samples of a SilPOM self shadow, per pixel and light", 2, 64 );
idCVar r_vkSilPOMShadowSoftness( "r_vkSilPOMShadowSoftness", "12", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: SilPOM self shadow hardness: occlusion per unit of height a sample lies under the surface "
	"(larger = harder edges)", 1.0f, 256.0f );

bool VK_SilPom_Active( void ) {
	return r_vkSilPOM.GetBool() && r_vkSilPOMScale.GetFloat() > 0.0f;
}

// the surfaces SilPOM draws: the material asks for it and nothing else changes where its polygons are
bool VK_SilPom_Wanted( const drawSurf_t *surf ) {
	if ( !VK_SilPom_Active() || !surf->material || !surf->space ) {
		return false;
	}
	const idMaterial *material = surf->material;
	// alpha tested edges, wind deformation, both sided and back sided faces keep their own paths: the
	// prism lies on the front side of an opaque polygon
	if ( material->Coverage() != MC_OPAQUE || material->GetGpuDeform() != GPUDEFORM_NONE || material->GetCullType() != CT_FRONT_SIDED ) {
		return false;
	}
	// depth hacked spaces (weapons, first person models) and overlays that rely on polygon offset sit on
	// another surface and must stay flat on it
	if ( surf->space->weaponDepthHack || surf->space->modelDepthHack != 0.0f || material->TestMaterialFlag( MF_POLYGONOFFSET ) ) {
		return false;
	}
	// animated models (MD5) get new vertexes every frame: a material shared by a wall and a character stays
	// flat (or tessellated) on the character
	if ( surf->space->entityDef && surf->space->hModel && surf->space->hModel->IsDynamicModel() != DM_STATIC ) {
		return false;
	}
	return material->IsSilPOM();
}

float VK_SilPom_Depth( const idMaterial *material ) {
	return material->GetSilPOMDepth() * r_vkSilPOMScale.GetFloat();
}

float VK_SilPom_Bias( const idMaterial *material ) {
	return r_vkSilPOMOutward.GetBool() ? material->GetSilPOMBias() : 1.0f;
}

// the visibility buffer's push constant: minimum | maximum << 16
uint32_t VK_SilPom_Steps( void ) {
	uint32_t maxSteps = (uint32_t)idMath::ClampInt( 4, 128, r_vkSilPOMSteps.GetInteger() );
	uint32_t minSteps = Max( 2u, maxSteps / 4 );
	return minSteps | ( maxSteps << 16 );
}

// the lighting pass: 0 = no self shadows, else the samples per light
uint32_t VK_SilPom_ShadowSteps( void ) {
	if ( !VK_SilPom_Active() || !r_vkSilPOMShadows.GetBool() ) {
		return 0;
	}
	return (uint32_t)idMath::ClampInt( 2, 64, r_vkSilPOMShadowSteps.GetInteger() );
}

float VK_SilPom_ShadowSoftness( void ) {
	return idMath::ClampFloat( 1.0f, 256.0f, r_vkSilPOMShadowSoftness.GetFloat() );
}
// End of Code Modification - SilPOM ///////////////////////////////////////////////////////////////////
