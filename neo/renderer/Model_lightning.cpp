/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/Vulkan/vk_public.h"

/*
===============================================================================

	Lightning model, "_LIGHTNING"

	id declared this class and never wrote it. It is an electric arc: forked, a new shape many times a second, and
	it lights what is around it. A beam entity with "lightning" "1" shows one between itself and its target, or from
	itself to the surfaces next to it if it has no target, like the end of a broken cable.

	The model has no triangles of its own. An arc is drawn with the sparks, as glowing quads, and its light is no
	light of the level: both are made for the frame in vk_arcs.cpp. What the shader parms of the entity mean is
	written at VK_Arcs_AddBolt() there.

===============================================================================
*/

static const float LIGHTNING_REACH = 256.0f;	// the farthest that an arc without an end can jump

/*
===============
idRenderModelLightning::IsDynamicModel
===============
*/
dynamicModel_t idRenderModelLightning::IsDynamicModel() const {
	return DM_CONTINUOUS;	// regenerate for every view
}

/*
===============
idRenderModelLightning::IsLoaded
===============
*/
bool idRenderModelLightning::IsLoaded() const {
	return true;	// don't ever need to load
}

/*
===============
idRenderModelLightning::InstantiateDynamicModel
===============
*/
idRenderModel *idRenderModelLightning::InstantiateDynamicModel( const struct renderEntity_s *renderEntity, const struct viewDef_s *viewDef, idRenderModel *cachedModel ) {
	if ( cachedModel ) {
		delete cachedModel;
	}
	if ( renderEntity && viewDef ) {
		VK_Arcs_AddBolt( renderEntity, viewDef );
	}
	return NULL;
}

/*
===============
idRenderModelLightning::Bounds
===============
*/
idBounds idRenderModelLightning::Bounds( const struct renderEntity_s *renderEntity ) const {
	idBounds b;

	b.Zero();
	if ( !renderEntity ) {
		b.ExpandSelf( 8.0f );
		return b;
	}
	const idVec3 target( renderEntity->shaderParms[SHADERPARM_BEAM_END_X], renderEntity->shaderParms[SHADERPARM_BEAM_END_Y], renderEntity->shaderParms[SHADERPARM_BEAM_END_Z] );
	const float size = renderEntity->shaderParms[SHADERPARM_BEAM_WIDTH];
	if ( target == vec3_origin ) {
		b.ExpandSelf( size > 0.0f ? Min( size, LIGHTNING_REACH ) : 64.0f );
		return b;
	}
	b.AddPoint( ( target - renderEntity->origin ) * renderEntity->axis.Transpose() );
	// its branches leave the straight way
	b.ExpandSelf( 0.3f * b.GetRadius() + 8.0f );
	return b;
}
