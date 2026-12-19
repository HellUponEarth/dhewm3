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

===========================================================================
*/

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// Back end of the new renderer, stage 1 (foundation).
//
// It executes the same render command list as the old back end (RB_ExecuteBackEndCommands), so the
// front end, the GUIs, the console, cinematics and the in-world screens work unchanged:
//  - 2D views (menus, HUD, console, GUI surfaces) are drawn exactly like the old renderer's shader
//    passes: every material stage with its blend, alpha test, texgen and texture matrix.
//  - 3D views get a preview until the lighting stages of the new pipeline replace this file's
//    view drawing: a depth pass, the diffuse map of lit materials with a headlight term, then the
//    ambient stages (lights, glows, skies, decals, translucent and _currentRender stages) as before.
//    Interaction lighting, stencil shadows, fog lights and ARB program stages are not drawn yet.
//
// Geometry still comes from the CPU vertex cache: each frame the vertexes and indexes of the drawn
// surfaces are copied into the frame's stream buffer (once per surface and frame). The GPU scene of
// stage 2 replaces this.
//
// The window framebuffer (vkr.backColor / backDepth) is drawn into at the old renderer's resolution
// and blitted into the swapchain image with r_brightness / r_gamma applied (VK_Backend_Present).
// End of Code Modification - Vulkan Renderer ////////////////////////////////////////////////////////

// NVRHI pulls in C++ standard headers, which must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>
#include <unordered_map>

#include "sys/platform.h"
#include "sys/sys_imgui.h"
#include "renderer/VertexCache.h"
#include "renderer/Cinematic.h"
#include "renderer/tr_local.h"

#include <unordered_map>

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////

// must match StageParms in shaders/common.glsl (std140, every member 16 byte aligned)
typedef struct {
	float	mvp[16];
	float	texMatrixS[4];
	float	texMatrixT[4];
	float	texGenS[4];
	float	texGenT[4];
	float	texGenQ[4];
	float	modelMatrixX[4];
	float	modelMatrixY[4];
	float	modelMatrixZ[4];
	float	localViewOrigin[4];
	float	color[4];
	float	vertexColorScale[4];
	float	vertexColorAdd[4];
	float	clipPlane[4];
	int		texInfo[4];
	int		bumpInfo[4];
	float	alphaTest[4];
} vkStageUniforms_t;

// texgen and texture type values of common.glsl
enum {
	VK_TG_EXPLICIT,
	VK_TG_DIFFUSE_CUBE,
	VK_TG_SKYBOX_CUBE,
	VK_TG_SCREEN,
	VK_TG_REFLECT_CUBE
};
enum {
	VK_TT_2D,
	VK_TT_CUBE,
	VK_TT_3D
};
enum {
	VK_ATEST_NONE,
	VK_ATEST_GREATER,
	VK_ATEST_EQ_255,
	VK_ATEST_LT_128,
	VK_ATEST_GE_128
};

// stage draws per frame; every draw writes a new version of the volatile constant buffer, and NVRHI
// keeps the versions of all frames in flight in one ring
static const uint32_t VK_MAX_STAGE_DRAWS = 32768;

// geometry of a surface copied into the stream buffer this frame
typedef struct {
	nvrhi::IBuffer *	vertexBuffer;
	uint64_t			vertexOffset;
	nvrhi::IBuffer *	indexBuffer;
	uint64_t			indexOffset;
	nvrhi::IBuffer *	texCoordBuffer;		// skybox texgen coordinates, NULL when not needed
	uint64_t			texCoordOffset;
} vkGeometry_t;

// a framebuffer for drawing into one mip level / cube face of a texture (copies)
typedef struct {
	nvrhi::FramebufferHandle	fb;
	uint64_t					lastUsed;
} vkTargetFramebuffer_t;

static struct {
	bool							initialized;

	// shaders
	nvrhi::ShaderHandle				stageVS;
	nvrhi::ShaderHandle				stageFS;
	nvrhi::ShaderHandle				fullscreenVS;
	nvrhi::ShaderHandle				presentFS;
	nvrhi::ShaderHandle				copyFS;

	// material stages
	nvrhi::InputLayoutHandle		stageInput;
	nvrhi::BindingLayoutHandle		stageLayout;
	nvrhi::BufferHandle				stageCB;
	nvrhi::BindingSetHandle			stageSet;
	std::unordered_map<uint64_t, nvrhi::GraphicsPipelineHandle> stagePipelines;
	idList<idVec2>					depthBiases;		// (factor, units) pairs, indexed by the pipeline key

	// present / copies: one texture and push constants
	nvrhi::BindingLayoutHandle		blitLayout;
	std::unordered_map<nvrhi::ITexture *, nvrhi::BindingSetHandle> blitSets;
	nvrhi::ITexture *				blitSetsFor;		// backColor the blit sets were made for
	nvrhi::GraphicsPipelineHandle	presentPipeline;
	nvrhi::Format					presentFormat;
	std::unordered_map<int, nvrhi::GraphicsPipelineHandle> copyPipelines;	// by format
	std::unordered_map<uint64_t, vkTargetFramebuffer_t> copyTargets;

	// per frame geometry of the surfaces, keyed by the vertex cache block
	std::unordered_map<const void *, vkGeometry_t> geometry;
	uint64_t						geometrySerial;

	// current view
	const viewDef_t *				view;
	bool							is3D;
	bool							lit;		// Code Modification - Vulkan Renderer Stage 5: the lit image was composited
	nvrhi::Viewport					viewport;			// top-down window framebuffer pixels
	int								draws;				// stage draws this frame
} vkb;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

static nvrhi::ShaderHandle VK_CreateShader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		common->FatalError( "Vulkan: shader %s is missing", name );
	}
	nvrhi::ShaderDesc desc;
	desc.setShaderType( type ).setDebugName( name ).setEntryName( "main" );
	nvrhi::ShaderHandle shader = vkr.device->createShader( desc, bin->code, bin->size );
	if ( !shader ) {
		common->FatalError( "Vulkan: creating shader %s failed", name );
	}
	return shader;
}

void VK_Backend_Init( void ) {
	nvrhi::IDevice *device = vkr.device;

	vkb.stageVS = VK_CreateShader( "stage.vert", nvrhi::ShaderType::Vertex );
	vkb.stageFS = VK_CreateShader( "stage.frag", nvrhi::ShaderType::Pixel );
	vkb.fullscreenVS = VK_CreateShader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	vkb.presentFS = VK_CreateShader( "present.frag", nvrhi::ShaderType::Pixel );
	vkb.copyFS = VK_CreateShader( "copy.frag", nvrhi::ShaderType::Pixel );

	// idDrawVert in buffer 0 (locations follow the attribute order), skybox coordinates in buffer 1
	nvrhi::VertexAttributeDesc attribs[5];
	attribs[0].setName( "POSITION" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, xyz ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[1].setName( "TEXCOORD" ).setFormat( nvrhi::Format::RG32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, st ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[2].setName( "NORMAL" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, normal ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[3].setName( "COLOR" ).setFormat( nvrhi::Format::RGBA8_UNORM ).setBufferIndex( 0 )
		.setOffset( offsetof( idDrawVert, color ) ).setElementStride( sizeof( idDrawVert ) );
	attribs[4].setName( "TEXCOORD3" ).setFormat( nvrhi::Format::RGB32_FLOAT ).setBufferIndex( 1 )
		.setOffset( 0 ).setElementStride( sizeof( idVec3 ) );
	vkb.stageInput = device->createInputLayout( attribs, 5 );

	nvrhi::BindingLayoutDesc stageLayout;
	stageLayout.setVisibility( nvrhi::ShaderType::All );
	stageLayout.addItem( nvrhi::BindingLayoutItem::VolatileConstantBuffer( 0 ) );
	stageLayout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
	vkb.stageLayout = device->createBindingLayout( stageLayout );

	nvrhi::BufferDesc cbDesc;
	cbDesc.setByteSize( sizeof( vkStageUniforms_t ) ).setIsConstantBuffer( true ).setIsVolatile( true )
		.setMaxVersions( VK_MAX_STAGE_DRAWS * ( VK_MAX_FRAMES + 1 ) ).setDebugName( "stage uniforms" );
	vkb.stageCB = device->createBuffer( cbDesc );

	nvrhi::BindingSetDesc stageSet;
	stageSet.addItem( nvrhi::BindingSetItem::ConstantBuffer( 0, vkb.stageCB ) );
	for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
		stageSet.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
	}
	vkb.stageSet = device->createBindingSet( stageSet, vkb.stageLayout );

	nvrhi::BindingLayoutDesc blitLayout;
	blitLayout.setVisibility( nvrhi::ShaderType::All );
	blitLayout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( 0 ) );
	blitLayout.addItem( nvrhi::BindingLayoutItem::PushConstants( 0, 32 ) );
	vkb.blitLayout = device->createBindingLayout( blitLayout );

	vkb.depthBiases.Clear();
	vkb.depthBiases.Append( idVec2( 0.0f, 0.0f ) );
	vkb.geometrySerial = 0;
	vkb.initialized = true;
}

void VK_Backend_Shutdown( void ) {
	if ( !vkb.initialized ) {
		return;
	}
	vkb.geometry.clear();
	vkb.copyTargets.clear();
	vkb.copyPipelines.clear();
	vkb.presentPipeline = nullptr;
	vkb.blitSets.clear();
	vkb.blitSetsFor = NULL;
	vkb.blitLayout = nullptr;
	vkb.stagePipelines.clear();
	vkb.stageSet = nullptr;
	vkb.stageCB = nullptr;
	vkb.stageLayout = nullptr;
	vkb.stageInput = nullptr;
	vkb.copyFS = nullptr;
	vkb.presentFS = nullptr;
	vkb.fullscreenVS = nullptr;
	vkb.stageFS = nullptr;
	vkb.stageVS = nullptr;
	vkb.initialized = false;
}

/*
================================================================================================

	Pipelines

================================================================================================
*/

static nvrhi::BlendFactor VK_SrcBlend( int bits ) {
	switch ( bits & GLS_SRCBLEND_BITS ) {
		case GLS_SRCBLEND_ZERO:					return nvrhi::BlendFactor::Zero;
		case GLS_SRCBLEND_DST_COLOR:			return nvrhi::BlendFactor::DstColor;
		case GLS_SRCBLEND_ONE_MINUS_DST_COLOR:	return nvrhi::BlendFactor::InvDstColor;
		case GLS_SRCBLEND_SRC_ALPHA:			return nvrhi::BlendFactor::SrcAlpha;
		case GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA:	return nvrhi::BlendFactor::InvSrcAlpha;
		case GLS_SRCBLEND_DST_ALPHA:			return nvrhi::BlendFactor::DstAlpha;
		case GLS_SRCBLEND_ONE_MINUS_DST_ALPHA:	return nvrhi::BlendFactor::InvDstAlpha;
		case GLS_SRCBLEND_ALPHA_SATURATE:		return nvrhi::BlendFactor::SrcAlphaSaturate;
		default:								return nvrhi::BlendFactor::One;
	}
}

static nvrhi::BlendFactor VK_DstBlend( int bits ) {
	switch ( bits & GLS_DSTBLEND_BITS ) {
		case GLS_DSTBLEND_ONE:					return nvrhi::BlendFactor::One;
		case GLS_DSTBLEND_SRC_COLOR:			return nvrhi::BlendFactor::SrcColor;
		case GLS_DSTBLEND_ONE_MINUS_SRC_COLOR:	return nvrhi::BlendFactor::InvSrcColor;
		case GLS_DSTBLEND_SRC_ALPHA:			return nvrhi::BlendFactor::SrcAlpha;
		case GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA:	return nvrhi::BlendFactor::InvSrcAlpha;
		case GLS_DSTBLEND_DST_ALPHA:			return nvrhi::BlendFactor::DstAlpha;
		case GLS_DSTBLEND_ONE_MINUS_DST_ALPHA:	return nvrhi::BlendFactor::InvDstAlpha;
		default:								return nvrhi::BlendFactor::Zero;
	}
}

// the state bits that are pipeline state (the alpha test bits are handled in the shader)
static const int VK_PIPELINE_STATE_BITS = GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS | GLS_DEPTHMASK | GLS_REDMASK | GLS_GREENMASK
										| GLS_BLUEMASK | GLS_ALPHAMASK | GLS_POLYMODE_LINE | GLS_DEPTHFUNC_ALWAYS | GLS_DEPTHFUNC_EQUAL;

static int VK_DepthBiasIndex( float factor, float units ) {
	if ( factor == 0.0f && units == 0.0f ) {
		return 0;
	}
	for ( int i = 1; i < vkb.depthBiases.Num(); i++ ) {
		if ( vkb.depthBiases[i].x == factor && vkb.depthBiases[i].y == units ) {
			return i;
		}
	}
	if ( vkb.depthBiases.Num() >= 255 ) {
		return 0;	// r_offsetFactor / r_offsetUnits changed a lot at runtime, give up on the bias
	}
	return vkb.depthBiases.Append( idVec2( factor, units ) );
}

// GL_Cull() as a Vulkan cull mode: Doom 3's triangles are clockwise, so "front sided" materials cull the
// front faces of OpenGL's default (counter clockwise) winding, and mirrors swap the culled side
static nvrhi::RasterCullMode VK_CullMode( int cullType, bool mirror ) {
	if ( cullType == CT_TWO_SIDED ) {
		return nvrhi::RasterCullMode::None;
	}
	bool cullFront = ( cullType != CT_BACK_SIDED );
	if ( mirror ) {
		cullFront = !cullFront;
	}
	return cullFront ? nvrhi::RasterCullMode::Front : nvrhi::RasterCullMode::Back;
}

static nvrhi::IGraphicsPipeline *VK_StagePipeline( int stateBits, nvrhi::RasterCullMode cull, bool depthTest, int biasIndex ) {
	stateBits &= VK_PIPELINE_STATE_BITS;
	uint64_t key = (uint64_t)(uint32_t)stateBits | ( (uint64_t)cull << 32 ) | ( (uint64_t)depthTest << 34 ) | ( (uint64_t)biasIndex << 35 );
	auto it = vkb.stagePipelines.find( key );
	if ( it != vkb.stagePipelines.end() ) {
		return it->second;
	}

	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
	desc.setInputLayout( vkb.stageInput );
	desc.setVertexShader( vkb.stageVS );
	desc.setPixelShader( vkb.stageFS );
	desc.addBindingLayout( vkb.stageLayout );
	desc.addBindingLayout( VK_BindlessLayout() );

	nvrhi::RenderState &rs = desc.renderState;

	// GL_State(): blending is off for ( ONE, ZERO )
	nvrhi::BlendState::RenderTarget &rt = rs.blendState.targets[0];
	nvrhi::BlendFactor src = VK_SrcBlend( stateBits );
	nvrhi::BlendFactor dst = VK_DstBlend( stateBits );
	if ( src != nvrhi::BlendFactor::One || dst != nvrhi::BlendFactor::Zero ) {
		rt.enableBlend().setSrcBlend( src ).setDestBlend( dst ).setSrcBlendAlpha( src ).setDestBlendAlpha( dst );
	}
	int mask = 0;
	if ( !( stateBits & GLS_REDMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Red;
	}
	if ( !( stateBits & GLS_GREENMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Green;
	}
	if ( !( stateBits & GLS_BLUEMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Blue;
	}
	if ( !( stateBits & GLS_ALPHAMASK ) ) {
		mask |= (int)nvrhi::ColorMask::Alpha;
	}
	rt.setColorWriteMask( (nvrhi::ColorMask)mask );

	nvrhi::DepthStencilState &ds = rs.depthStencilState;
	ds.setDepthTestEnable( depthTest );
	ds.setDepthWriteEnable( depthTest && !( stateBits & GLS_DEPTHMASK ) );
	if ( stateBits & GLS_DEPTHFUNC_EQUAL ) {
		ds.setDepthFunc( nvrhi::ComparisonFunc::Equal );
	} else if ( stateBits & GLS_DEPTHFUNC_ALWAYS ) {
		ds.setDepthFunc( nvrhi::ComparisonFunc::Always );
	} else {
		ds.setDepthFunc( nvrhi::ComparisonFunc::LessOrEqual );
	}
	ds.setStencilEnable( false );

	nvrhi::RasterState &raster = rs.rasterState;
	raster.setCullMode( cull );
	raster.setFrontCounterClockwise( true );
	raster.setDepthClipEnable( true );
	raster.setScissorEnable( true );
	if ( stateBits & GLS_POLYMODE_LINE ) {
		raster.setFillWireframe();
	}
	if ( biasIndex > 0 ) {
		raster.setSlopeScaleDepthBias( vkb.depthBiases[biasIndex].x );
		raster.setDepthBias( (int)vkb.depthBiases[biasIndex].y );
	}

	nvrhi::GraphicsPipelineHandle pipeline = vkr.device->createGraphicsPipeline( desc, vkr.backFramebuffer->getFramebufferInfo() );
	if ( !pipeline ) {
		common->Warning( "Vulkan: creating a stage pipeline failed (state 0x%x)", stateBits );
	}
	vkb.stagePipelines[key] = pipeline;
	return pipeline;
}

/*
================================================================================================

	Geometry

================================================================================================
*/

static bool VK_GetGeometry( const drawSurf_t *surf, bool needSkyCoords, vkGeometry_t &out ) {
	const srfTriangles_t *tri = surf->geo;
	if ( !tri || !tri->ambientCache || tri->numIndexes <= 0 || tri->numVerts <= 0 ) {
		return false;
	}
	if ( vkb.geometrySerial != vkr.frameSerial ) {
		vkb.geometry.clear();
		vkb.geometrySerial = vkr.frameSerial;
	}

	vkStreamBuffer &stream = VK_CurrentFrame().stream;
	const void *key = tri->ambientCache;
	auto it = vkb.geometry.find( key );
	if ( it == vkb.geometry.end() ) {
		vkGeometry_t geo = {};
		const void *verts = vertexCache.Position( tri->ambientCache );
		const void *indexes = tri->indexCache ? vertexCache.Position( tri->indexCache ) : tri->indexes;
		if ( !verts || !indexes ) {
			return false;
		}
		geo.vertexBuffer = stream.Alloc( verts, (uint64_t)tri->numVerts * sizeof( idDrawVert ), 16, &geo.vertexOffset );
		geo.indexBuffer = stream.Alloc( indexes, (uint64_t)tri->numIndexes * sizeof( glIndex_t ), 16, &geo.indexOffset );
		if ( !geo.vertexBuffer || !geo.indexBuffer ) {
			return false;
		}
		it = vkb.geometry.insert( std::make_pair( key, geo ) ).first;
	}
	out = it->second;
	out.texCoordBuffer = NULL;
	out.texCoordOffset = 0;

	if ( needSkyCoords ) {
		// sky box coordinates are per view and per surface, never shared
		const void *tc = surf->dynamicTexCoords ? vertexCache.Position( surf->dynamicTexCoords ) : NULL;
		if ( !tc ) {
			return false;
		}
		out.texCoordBuffer = stream.Alloc( tc, (uint64_t)tri->numVerts * sizeof( idVec3 ), 16, &out.texCoordOffset );
		if ( !out.texCoordBuffer ) {
			return false;
		}
	} else {
		// the shader reads the second stream anyway; any buffer with enough data will do
		out.texCoordBuffer = out.vertexBuffer;
		out.texCoordOffset = out.vertexOffset;
	}
	return true;
}

/*
================================================================================================

	Stage drawing

================================================================================================
*/

static void VK_SetVec4( float *dst, float x, float y, float z, float w ) {
	dst[0] = x;
	dst[1] = y;
	dst[2] = z;
	dst[3] = w;
}

// the uniforms every draw of a surface shares (matrices, clip plane, view origin)
static void VK_SetupSurfaceUniforms( const drawSurf_t *surf, vkStageUniforms_t &u ) {
	memset( &u, 0, sizeof( u ) );

	const viewEntity_t *space = surf->space;
	float projection[16];
	memcpy( projection, vkb.view->projectionMatrix, sizeof( projection ) );
	// RB_EnterModelDepthHack(), soft particles don't want it (#3878)
	if ( space->modelDepthHack != 0.0f && !( surf->dsFlags & DSF_SOFT_PARTICLE ) ) {
		projection[14] -= space->modelDepthHack;
	}
	// RB_EnterWeaponDepthHack(): the depth range is set in the viewport, the projection is changed here
	if ( space->weaponDepthHack ) {
		projection[14] *= 0.25f;
	}
	myGlMultMatrix( space->modelViewMatrix, projection, u.mvp );

	VK_SetVec4( u.texMatrixS, 1, 0, 0, 0 );
	VK_SetVec4( u.texMatrixT, 0, 1, 0, 0 );

	// screen texgen planes (RB_PrepareStageTexturing)
	float mat[16];
	myGlMultMatrix( space->modelViewMatrix, vkb.view->projectionMatrix, mat );
	VK_SetVec4( u.texGenS, mat[0], mat[4], mat[8], mat[12] );
	VK_SetVec4( u.texGenT, mat[1], mat[5], mat[9], mat[13] );
	VK_SetVec4( u.texGenQ, mat[3], mat[7], mat[11], mat[15] );

	const float *m = space->modelMatrix;
	VK_SetVec4( u.modelMatrixX, m[0], m[4], m[8], 0 );
	VK_SetVec4( u.modelMatrixY, m[1], m[5], m[9], 0 );
	VK_SetVec4( u.modelMatrixZ, m[2], m[6], m[10], 0 );

	idVec3 localViewOrigin;
	R_GlobalPointToLocal( m, vkb.view->renderView.vieworg, localViewOrigin );
	VK_SetVec4( u.localViewOrigin, localViewOrigin.x, localViewOrigin.y, localViewOrigin.z, 1 );

	// mirrors and portals keep the positive side of their clip plane
	if ( vkb.is3D && vkb.view->numClipPlanes ) {
		idPlane plane;
		R_GlobalPlaneToLocal( m, vkb.view->clipPlanes[0], plane );
		VK_SetVec4( u.clipPlane, plane[0], plane[1], plane[2], plane[3] );
	} else {
		VK_SetVec4( u.clipPlane, 0, 0, 0, 1 );
	}

	VK_SetVec4( u.color, 1, 1, 1, 1 );
	VK_SetVec4( u.vertexColorScale, 0, 0, 0, 0 );
	VK_SetVec4( u.vertexColorAdd, 1, 1, 1, 1 );
	u.bumpInfo[0] = -1;
}

// RB_BindVariableStageImage() for the new renderer: the texture of a stage, cinematics are uploaded first
static vkTextureRef_t VK_StageTexture( const textureStage_t *texture, const float *regs ) {
	idImage *image = texture->image;
	if ( texture->cinematic ) {
		if ( r_skipDynamicTextures.GetBool() ) {
			image = globalImages->defaultImage;
		} else {
			cinData_t cin = texture->cinematic->ImageForTime( (int)( 1000 * ( vkb.view->floatTime + vkb.view->renderView.shaderParms[11] ) ) );
			if ( cin.image ) {
				globalImages->cinematicImage->UploadScratch( cin.image, cin.imageWidth, cin.imageHeight );
				image = globalImages->cinematicImage;
			} else {
				image = globalImages->blackImage;
			}
		}
	}
	if ( !image ) {
		return VK_WhiteTexture( false );
	}
	// Bind() loads the image on demand and counts it as used, our glBindTexture keeps it
	image->Bind();
	return VK_GetTexture( image->texnum );
}

static void VK_SetStageTexture( const shaderStage_t *pStage, const drawSurf_t *surf, vkStageUniforms_t &u, bool *needSkyCoords ) {
	const textureStage_t *texture = &pStage->texture;
	vkTextureRef_t ref = VK_StageTexture( texture, surf->shaderRegisters );
	u.texInfo[0] = ref.slot;
	u.texInfo[1] = ref.sampler;
	u.texInfo[2] = ref.cube ? VK_TT_CUBE : ( ref.is3D ? VK_TT_3D : VK_TT_2D );

	*needSkyCoords = false;
	switch ( texture->texgen ) {
		case TG_DIFFUSE_CUBE:
			u.texInfo[3] = VK_TG_DIFFUSE_CUBE;
			break;
		case TG_SKYBOX_CUBE:
		case TG_WOBBLESKY_CUBE:
			u.texInfo[3] = VK_TG_SKYBOX_CUBE;
			*needSkyCoords = true;
			break;
		case TG_SCREEN:
		case TG_SCREEN2:
		case TG_GLASSWARP:	// the glass warp program is drawn by the new material passes
			u.texInfo[3] = VK_TG_SCREEN;
			break;
		case TG_REFLECT_CUBE:
			u.texInfo[3] = VK_TG_REFLECT_CUBE;
			break;
		default:
			u.texInfo[3] = VK_TG_EXPLICIT;
			break;
	}

	if ( texture->hasMatrix ) {
		float matrix[16];
		RB_GetShaderTextureMatrix( surf->shaderRegisters, texture, matrix );
		// rows of the column major matrix that transform ( s, t, r, q )
		VK_SetVec4( u.texMatrixS, matrix[0], matrix[4], matrix[8], matrix[12] );
		VK_SetVec4( u.texMatrixT, matrix[1], matrix[5], matrix[9], matrix[13] );
	}
}

static void VK_SetVertexColor( stageVertexColor_t vertexColor, const float color[4], vkStageUniforms_t &u ) {
	VK_SetVec4( u.color, color[0], color[1], color[2], color[3] );
	switch ( vertexColor ) {
		case SVC_MODULATE:
			VK_SetVec4( u.vertexColorScale, 1, 1, 1, 1 );
			VK_SetVec4( u.vertexColorAdd, 0, 0, 0, 0 );
			break;
		case SVC_INVERSE_MODULATE:
			// the texture environment combines with ( 1 - vertex rgb ), the alpha stays modulated
			VK_SetVec4( u.vertexColorScale, -1, -1, -1, 1 );
			VK_SetVec4( u.vertexColorAdd, 1, 1, 1, 0 );
			break;
		default:
			VK_SetVec4( u.vertexColorScale, 0, 0, 0, 0 );
			VK_SetVec4( u.vertexColorAdd, 1, 1, 1, 1 );
			break;
	}
}

static void VK_SetAlphaTest( int stateBits, vkStageUniforms_t &u ) {
	switch ( stateBits & GLS_ATEST_BITS ) {
		case GLS_ATEST_EQ_255:	u.alphaTest[0] = VK_ATEST_EQ_255; break;
		case GLS_ATEST_LT_128:	u.alphaTest[0] = VK_ATEST_LT_128; break;
		case GLS_ATEST_GE_128:	u.alphaTest[0] = VK_ATEST_GE_128; break;
		default:				break;	// keeps a GREATER test that was set by the caller
	}
}

// records one draw of a surface with the given uniforms and GL state bits
static void VK_DrawSurface( const drawSurf_t *surf, const vkStageUniforms_t &u, int stateBits, float polygonOffset, bool needSkyCoords ) {
	if ( vkb.draws >= (int)VK_MAX_STAGE_DRAWS ) {
		return;		// the constant buffer ring is exhausted, drop the rest of the frame
	}
	vkGeometry_t geo;
	if ( !VK_GetGeometry( surf, needSkyCoords, geo ) ) {
		return;
	}

	int biasIndex = 0;
	if ( polygonOffset != 0.0f ) {
		biasIndex = VK_DepthBiasIndex( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() * polygonOffset );
	}
	const idMaterial *material = surf->material;
	nvrhi::RasterCullMode cull = VK_CullMode( material ? material->GetCullType() : CT_FRONT_SIDED, vkb.view->isMirror );
	if ( !vkb.is3D ) {
		stateBits |= GLS_DEPTHMASK;
	}
	nvrhi::IGraphicsPipeline *pipeline = VK_StagePipeline( stateBits, cull, vkb.is3D, biasIndex );
	if ( !pipeline ) {
		return;
	}

	nvrhi::ICommandList *cmd = VK_FrameList();

	// viewport, with the weapon depth hack's depth range
	nvrhi::Viewport viewport = vkb.viewport;
	if ( surf->space->weaponDepthHack ) {
		viewport.minZ = 0.0f;
		viewport.maxZ = 0.5f;
	}
	// scissor: the surface's scissor rectangle is local inside the view's viewport
	const idScreenRect &vp = vkb.view->viewport;
	nvrhi::Rect scissor;
	if ( r_useScissor.GetBool() ) {
		const idScreenRect &sc = surf->scissorRect;
		scissor = VK_GLRectToTopDown( vp.x1 + sc.x1, vp.y1 + sc.y1, sc.x2 + 1 - sc.x1, sc.y2 + 1 - sc.y1, vkr.height );
	} else {
		scissor = VK_GLRectToTopDown( vp.x1, vp.y1, vp.x2 + 1 - vp.x1, vp.y2 + 1 - vp.y1, vkr.height );
	}
	scissor.minX = Max( scissor.minX, 0 );
	scissor.minY = Max( scissor.minY, 0 );
	scissor.maxX = Min( scissor.maxX, vkr.width );
	scissor.maxY = Min( scissor.maxY, vkr.height );
	if ( scissor.maxX <= scissor.minX || scissor.maxY <= scissor.minY ) {
		return;
	}

	nvrhi::GraphicsState state;
	state.setPipeline( pipeline );
	state.setFramebuffer( vkr.backFramebuffer );
	state.viewport.addViewport( viewport );
	state.viewport.addScissorRect( scissor );
	state.bindings.push_back( vkb.stageSet );
	state.bindings.push_back( VK_BindlessTable() );

	nvrhi::VertexBufferBinding vb0;
	vb0.buffer = geo.vertexBuffer;
	vb0.slot = 0;
	vb0.offset = geo.vertexOffset;
	nvrhi::VertexBufferBinding vb1;
	vb1.buffer = geo.texCoordBuffer;
	vb1.slot = 1;
	vb1.offset = geo.texCoordOffset;
	state.vertexBuffers.push_back( vb0 );
	state.vertexBuffers.push_back( vb1 );

	nvrhi::IndexBufferBinding ib;
	ib.buffer = geo.indexBuffer;
	ib.format = ( sizeof( glIndex_t ) == 4 ) ? nvrhi::Format::R32_UINT : nvrhi::Format::R16_UINT;
	ib.offset = (uint32_t)geo.indexOffset;
	state.setIndexBuffer( ib );

	cmd->writeBuffer( vkb.stageCB, &u, sizeof( u ) );
	cmd->setGraphicsState( state );

	nvrhi::DrawArguments args;
	args.setVertexCount( (uint32_t)surf->geo->numIndexes );
	cmd->drawIndexed( args );

	vkb.draws++;
	backEnd.pc.c_drawElements++;
	backEnd.pc.c_drawIndexes += surf->geo->numIndexes;
	backEnd.pc.c_drawVertexes += surf->geo->numVerts;
}

/*
================================================================================================

	Views

================================================================================================
*/

// RB_T_FillDepthBuffer(): opaque surfaces black, perforated ones through their alpha tested stages
static void VK_FillDepth( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	if ( !shader->IsDrawn() || shader->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	const float *regs = surf->shaderRegisters;
	int stage;
	for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
		if ( regs[ shader->GetStage( stage )->conditionRegister ] != 0 ) {
			break;
		}
	}
	if ( stage == shader->GetNumStages() ) {
		return;
	}
	float polygonOffset = shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f;

	vkStageUniforms_t u;
	VK_SetupSurfaceUniforms( surf, u );
	const float black[4] = { 0, 0, 0, 1 };
	int stateBits = GLS_DEPTHFUNC_LESS;
	if ( shader->GetSort() == SS_SUBVIEW ) {
		// keep the subview's picture that was drawn into the framebuffer before
		const float keep[4] = { 1.0f / backEnd.overBright, 1.0f / backEnd.overBright, 1.0f / backEnd.overBright, 1 };
		VK_SetVertexColor( SVC_IGNORE, keep, u );
		stateBits = GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO | GLS_DEPTHFUNC_LESS;
	} else {
		VK_SetVertexColor( SVC_IGNORE, black, u );
	}
	vkTextureRef_t white = VK_WhiteTexture( false );

	if ( shader->Coverage() == MC_OPAQUE ) {
		u.texInfo[0] = white.slot;
		u.texInfo[1] = white.sampler;
		VK_DrawSurface( surf, u, stateBits, polygonOffset, false );
		return;
	}

	// perforated: every enabled stage with an alpha test
	for ( stage = 0; stage < shader->GetNumStages(); stage++ ) {
		const shaderStage_t *pStage = shader->GetStage( stage );
		if ( !pStage->hasAlphaTest || regs[ pStage->conditionRegister ] <= 0 ) {
			continue;
		}
		float color[4];
		color[0] = black[0];
		color[1] = black[1];
		color[2] = black[2];
		color[3] = regs[ pStage->color.registers[3] ];
		if ( color[3] <= 0 ) {
			continue;		// a fully transparent stage doesn't fill depth
		}
		vkStageUniforms_t su = u;
		bool needSkyCoords;
		VK_SetStageTexture( pStage, surf, su, &needSkyCoords );
		VK_SetVertexColor( SVC_IGNORE, color, su );
		su.alphaTest[0] = VK_ATEST_GREATER;
		su.alphaTest[1] = regs[ pStage->alphaTestRegister ];
		float offset = pStage->privatePolygonOffset != 0.0f ? pStage->privatePolygonOffset : polygonOffset;
		VK_DrawSurface( surf, su, stateBits, offset, needSkyCoords );
	}
}

// Creates the pipelines VK_FillDepth, VK_DrawDiffusePreview and VK_DrawShaderPasses ask for when they draw
// the material in a 3D view (normal and mirrored) or in 2D, so a level never compiles one mid game.
// Called for every material the level loaded; the depth biases come from the current r_offset cvars.
void VK_Backend_PrecompileMaterial( const idMaterial *material ) {
	if ( !material || !material->IsDrawn() || !vkr.backFramebuffer ) {
		return;
	}
	float polygonOffset = material->TestMaterialFlag( MF_POLYGONOFFSET ) ? material->GetPolygonOffset() : 0.0f;
	int materialBias = polygonOffset != 0.0f ? VK_DepthBiasIndex( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() * polygonOffset ) : 0;

	for ( int mirror = 0; mirror < 2; mirror++ ) {
		nvrhi::RasterCullMode cull = VK_CullMode( material->GetCullType(), mirror != 0 );
		// depth fill and preview lighting
		if ( material->Coverage() != MC_TRANSLUCENT ) {
			VK_StagePipeline( GLS_DEPTHFUNC_LESS, cull, true, materialBias );
			VK_StagePipeline( GLS_SRCBLEND_DST_COLOR | GLS_DSTBLEND_ZERO | GLS_DEPTHFUNC_LESS, cull, true, materialBias );
			VK_StagePipeline( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL, cull, true, materialBias );
		}
		for ( int i = 0; i < material->GetNumStages(); i++ ) {
			const shaderStage_t *stage = material->GetStage( i );
			float offset = stage->privatePolygonOffset != 0.0f ? stage->privatePolygonOffset : polygonOffset;
			int bias = offset != 0.0f ? VK_DepthBiasIndex( r_offsetFactor.GetFloat(), r_offsetUnits.GetFloat() * offset ) : 0;
			VK_StagePipeline( stage->drawStateBits, cull, true, bias );
			if ( material->Coverage() == MC_PERFORATED && stage->hasAlphaTest ) {
				VK_StagePipeline( GLS_DEPTHFUNC_LESS, cull, true, bias );
			}
			if ( !mirror ) {
				// GUIs and the HUD: no depth test, no depth writes
				VK_StagePipeline( stage->drawStateBits | GLS_DEPTHMASK, cull, false, bias );
			}
		}
	}
}

void VK_EndLevelLoad( void ) {
	if ( !vkr.active ) {
		return;
	}
	int start = Sys_Milliseconds();
	size_t before = vkb.stagePipelines.size();
	int numMaterials = declManager->GetNumDecls( DECL_MATERIAL );
	for ( int i = 0; i < numMaterials; i++ ) {
		// only what the level parsed; DeclByIndex( ..., false ) doesn't parse the rest
		const idDecl *decl = declManager->DeclByIndex( DECL_MATERIAL, i, false );
		if ( decl && decl->GetState() == DS_PARSED ) {
			VK_Backend_PrecompileMaterial( static_cast<const idMaterial *>( decl ) );
		}
	}
	VK_SavePipelineCache();
	common->Printf( "Vulkan: %d pipelines created for the level in %d ms\n", (int)( vkb.stagePipelines.size() - before ),
		Sys_Milliseconds() - start );
}

// preview lighting: the diffuse stage of a lit material with a headlight term, added on the black depth pass
static void VK_DrawDiffusePreview( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	if ( !shader->ReceivesLighting() || shader->Coverage() == MC_TRANSLUCENT ) {
		return;
	}
	const float *regs = surf->shaderRegisters;
	float polygonOffset = shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f;
	for ( int stage = 0; stage < shader->GetNumStages(); stage++ ) {
		const shaderStage_t *pStage = shader->GetStage( stage );
		if ( pStage->lighting != SL_DIFFUSE || regs[ pStage->conditionRegister ] == 0 ) {
			continue;
		}
		float color[4];
		for ( int i = 0; i < 4; i++ ) {
			color[i] = regs[ pStage->color.registers[i] ];
		}
		vkStageUniforms_t u;
		VK_SetupSurfaceUniforms( surf, u );
		bool needSkyCoords;
		VK_SetStageTexture( pStage, surf, u, &needSkyCoords );
		VK_SetVertexColor( pStage->vertexColor, color, u );
		u.bumpInfo[2] = 1;
		VK_DrawSurface( surf, u, GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE | GLS_DEPTHMASK | GLS_DEPTHFUNC_EQUAL, polygonOffset, needSkyCoords );
		return;		// the first diffuse stage is enough for a preview
	}
}

// RB_STD_T_RenderShaderPasses(): the ambient stages of a surface
static void VK_RenderShaderPasses( const drawSurf_t *surf ) {
	const idMaterial *shader = surf->material;
	if ( !shader->HasAmbient() || shader->IsPortalSky() ) {
		return;
	}
	const float *regs = surf->shaderRegisters;
	float polygonOffset = shader->TestMaterialFlag( MF_POLYGONOFFSET ) ? shader->GetPolygonOffset() : 0.0f;

	vkStageUniforms_t base;
	VK_SetupSurfaceUniforms( surf, base );

	for ( int stage = 0; stage < shader->GetNumStages(); stage++ ) {
		const shaderStage_t *pStage = shader->GetStage( stage );
		if ( regs[ pStage->conditionRegister ] == 0 ) {
			continue;
		}
		if ( pStage->lighting != SL_AMBIENT ) {
			continue;
		}
		const int blendBits = pStage->drawStateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS );
		// ( GL_ZERO, GL_ONE ) stages are only used for some alpha masks
		if ( blendBits == ( GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE ) ) {
			continue;
		}
		// ARB program stages are drawn by the material evaluation of the new pipeline
		if ( pStage->newStage ) {
			continue;
		}
		// Code Modification - Vulkan Renderer Stage 5: the material pass took this stage as the surface's
		// emissive, which the lit image already holds
		if ( vkb.lit && stage == VK_Scene_EmissiveStage( surf ) ) {
			continue;
		}
		// End of Code Modification - Vulkan Renderer Stage 5

		float color[4];
		for ( int i = 0; i < 4; i++ ) {
			color[i] = regs[ pStage->color.registers[i] ];
		}
		// skip the entire stage if an add would be black, or a blend completely transparent
		if ( blendBits == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) && color[0] <= 0 && color[1] <= 0 && color[2] <= 0 ) {
			continue;
		}
		if ( blendBits == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) && color[3] <= 0 ) {
			continue;
		}

		vkStageUniforms_t u = base;
		bool needSkyCoords;
		VK_SetStageTexture( pStage, surf, u, &needSkyCoords );
		VK_SetVertexColor( pStage->vertexColor, color, u );
		VK_SetAlphaTest( pStage->drawStateBits, u );

		float offset = pStage->privatePolygonOffset != 0.0f ? pStage->privatePolygonOffset : polygonOffset;
		VK_DrawSurface( surf, u, pStage->drawStateBits, offset, needSkyCoords );
	}
}

// RB_STD_DrawShaderPasses()
static int VK_DrawShaderPasses( drawSurf_t **drawSurfs, int numDrawSurfs ) {
	if ( numDrawSurfs <= 0 ) {
		return 0;
	}
	if ( vkb.is3D && r_skipAmbient.GetBool() ) {
		return numDrawSurfs;
	}
	bool copied = false;
	if ( drawSurfs[0]->material->GetSort() >= SS_POST_PROCESS ) {
		if ( r_skipPostProcess.GetBool() ) {
			return 0;
		}
		if ( vkb.is3D ) {
			const idScreenRect &vp = vkb.view->viewport;
			globalImages->currentRenderImage->CopyFramebuffer( vp.x1, vp.y1, vp.x2 - vp.x1 + 1, vp.y2 - vp.y1 + 1, true );
		}
		backEnd.currentRenderCopied = true;
		copied = true;
	}

	int i;
	for ( i = 0; i < numDrawSurfs; i++ ) {
		const drawSurf_t *surf = drawSurfs[i];
		if ( surf->material->SuppressInSubview() ) {
			continue;
		}
		if ( vkb.view->isXraySubview && surf->space->entityDef ) {
			if ( surf->space->entityDef->parms.xrayIndex != 2 ) {
				continue;
			}
		}
		if ( !copied && surf->material->GetSort() >= SS_POST_PROCESS && !backEnd.currentRenderCopied ) {
			break;
		}
		VK_RenderShaderPasses( surf );
	}
	return i;
}

static void VK_DrawView( const viewDef_t *view ) {
	backEnd.viewDef = view;
	backEnd.currentSpace = NULL;
	backEnd.currentRenderCopied = false;
	vkb.view = view;
	vkb.is3D = ( view->viewEntitys != NULL );
	vkb.lit = false;	// Code Modification - Vulkan Renderer Stage 5

	// skip render bypasses everything that has models, assuming them to be 3D views
	if ( r_skipRender.GetBool() && vkb.is3D ) {
		return;
	}

	const idScreenRect &vp = view->viewport;
	nvrhi::Rect rect = VK_GLRectToTopDown( vp.x1, vp.y1, vp.x2 + 1 - vp.x1, vp.y2 + 1 - vp.y1, vkr.height );
	vkb.viewport = nvrhi::Viewport( (float)rect.minX, (float)rect.maxX, (float)rect.minY, (float)rect.maxY, 0.0f, 1.0f );

	if ( vkb.is3D ) {
		// RB_BeginDrawingView(): depth and the stencil value 128 for the views with models
		VK_FrameList()->clearDepthStencilTexture( vkr.backDepth, nvrhi::AllSubresources, true, 1.0f, true, 128 );
	}

	drawSurf_t **drawSurfs = view->drawSurfs;
	int numDrawSurfs = view->numDrawSurfs;
	if ( numDrawSurfs <= 0 ) {
		return;
	}

	if ( vkb.is3D ) {
		// the GPU-driven passes: scene upload (stage 2), the visibility buffer (stage 3), materials (stage 4)
		// and lighting (stage 5); the lit image is composited from the frame list below.
		VK_Graph_Begin();
		int scenePass = VK_Scene_BuildView( view );
		// Code Modification - Vulkan Renderer Stage 3: two phase culling and the visibility buffer raster.
		VK_VisBuffer_AddPasses( view, scenePass );
		// End of Code Modification - Vulkan Renderer Stage 3
		// Code Modification - Vulkan Renderer Stage 4: compute materials, decals, G-buffer update.
		VK_Material_AddPasses( view );
		// End of Code Modification - Vulkan Renderer Stage 4
		// Code Modification - Vulkan Renderer Stage 5: the ray tracing world (BLAS builds, TLAS on async
		// compute), then light tiles, SSDO and deferred lighting with ray traced shadows.
		int tlasPass = VK_RT_AddPasses( scenePass );
		VK_Lighting_AddPasses( view, tlasPass );
		// End of Code Modification - Vulkan Renderer Stage 5
		VK_Graph_Execute();

		for ( int i = 0; i < numDrawSurfs; i++ ) {
			if ( drawSurfs[i]->material->GetSort() >= SS_POST_PROCESS ) {
				break;
			}
			VK_FillDepth( drawSurfs[i] );
		}
		// Code Modification - Vulkan Renderer Stage 5: the lit image replaces the unlit preview, which stays
		// for r_vkLighting 0 (or when the lighting pipelines are missing)
		vkb.lit = VK_Lighting_Composite( VK_FrameList() );
		if ( !vkb.lit && !r_skipInteractions.GetBool() ) {
		// End of Code Modification - Vulkan Renderer Stage 5
			for ( int i = 0; i < numDrawSurfs; i++ ) {
				if ( drawSurfs[i]->material->GetSort() >= SS_POST_PROCESS ) {
					break;
				}
				VK_DrawDiffusePreview( drawSurfs[i] );
			}
		}
		// Code Modification - Vulkan Renderer Stage 3: r_vkShowVisBuffer draws the IDs over the preview.
		VK_VisBuffer_DrawDebug( VK_FrameList() );
		// End of Code Modification - Vulkan Renderer Stage 3
		// Code Modification - Vulkan Renderer Stage 4: r_vkShowGBuffer draws the G-buffer over it.
		VK_Material_DrawDebug( VK_FrameList() );
		// End of Code Modification - Vulkan Renderer Stage 4
	}

	int processed = VK_DrawShaderPasses( drawSurfs, numDrawSurfs );
	// the post processing stages read _currentRender
	if ( processed < numDrawSurfs ) {
		VK_DrawShaderPasses( drawSurfs + processed, numDrawSurfs - processed );
	}
}

/*
================================================================================================

	Commands

================================================================================================
*/

static void VK_SetBuffer( const setBufferCommand_t *cmd ) {
	backEnd.frameCount = cmd->frameCount;
	VK_EnsureBackBuffer();

	// clear the screen for debugging, like RB_SetBuffer()
	if ( r_clear.GetFloat() || idStr::Length( r_clear.GetString() ) != 1 || r_lockSurfaces.GetBool() || r_singleArea.GetBool() || r_showOverDraw.GetBool() ) {
		float c[3];
		nvrhi::Color color( 0.4f, 0.0f, 0.25f, 1.0f );
		if ( sscanf( r_clear.GetString(), "%f %f %f", &c[0], &c[1], &c[2] ) == 3 ) {
			color = nvrhi::Color( c[0], c[1], c[2], 1.0f );
		} else if ( r_clear.GetInteger() == 2 ) {
			color = nvrhi::Color( 0.0f, 0.0f, 0.0f, 1.0f );
		} else if ( r_showOverDraw.GetBool() ) {
			color = nvrhi::Color( 1.0f, 1.0f, 1.0f, 1.0f );
		}
		VK_FrameList()->clearTextureFloat( vkr.backColor, nvrhi::AllSubresources, color );
	}
}

void RB_VK_ExecuteBackEndCommands( const emptyCommand_t *cmds ) {
	if ( cmds->commandId == RC_NOP && !cmds->next ) {
		return;
	}
	int startTime = Sys_Milliseconds();

	VK_EnsureBackBuffer();
	globalImages->CompleteBackgroundImageLoads();

	for ( ; cmds; cmds = (const emptyCommand_t *)cmds->next ) {
		switch ( cmds->commandId ) {
			case RC_NOP:
				break;
			case RC_DRAW_VIEW:
				VK_DrawView( ( (const drawSurfsCommand_t *)cmds )->viewDef );
				break;
			case RC_SET_BUFFER:
				VK_SetBuffer( (const setBufferCommand_t *)cmds );
				break;
			case RC_SWAP_BUFFERS:
				// ImGui's draw data is drawn into the swapchain image by VK_Backend_Present()
				D3::ImGuiHooks::EndFrame();
				VK_EndFrame();
				vkb.draws = 0;
				break;
			case RC_COPY_RENDER: {
				const copyRenderCommand_t *copy = (const copyRenderCommand_t *)cmds;
				if ( !r_skipCopyTexture.GetBool() && copy->image ) {
					copy->image->CopyFramebuffer( copy->x, copy->y, copy->imageWidth, copy->imageHeight, false );
				}
				break;
			}
			default:
				common->Error( "RB_VK_ExecuteBackEndCommands: bad commandId" );
				break;
		}
	}
	backEnd.viewDef = NULL;
	backEnd.pc.msec = Sys_Milliseconds() - startTime;
}

/*
================================================================================================

	Copies and present

================================================================================================
*/

static nvrhi::IBindingSet *VK_BlitSet( nvrhi::ITexture *texture ) {
	// the sets keep their textures alive, so they are dropped whenever the window framebuffer changes
	if ( vkb.blitSetsFor != vkr.backColor.Get() ) {
		vkb.blitSets.clear();
		vkb.blitSetsFor = vkr.backColor.Get();
	}
	auto it = vkb.blitSets.find( texture );
	if ( it != vkb.blitSets.end() ) {
		return it->second;
	}
	nvrhi::BindingSetDesc desc;
	desc.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, texture ) );
	desc.addItem( nvrhi::BindingSetItem::PushConstants( 0, 32 ) );
	nvrhi::BindingSetHandle set = vkr.device->createBindingSet( desc, vkb.blitLayout );
	vkb.blitSets[texture] = set;
	return set;
}

static nvrhi::GraphicsPipelineDesc VK_BlitPipelineDesc( nvrhi::IShader *fs ) {
	nvrhi::GraphicsPipelineDesc desc;
	desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
	desc.setVertexShader( vkb.fullscreenVS );
	desc.setPixelShader( fs );
	desc.addBindingLayout( vkb.blitLayout );
	desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
	desc.renderState.rasterState.setCullNone().setDepthClipEnable( true ).setScissorEnable( true );
	return desc;
}

void VK_Backend_CopyToTexture( nvrhi::ITexture *dst, int dstLevel, int dstFace, int dstX, int dstY,
							   nvrhi::ITexture *src, int srcX, int srcY, int w, int h ) {
	if ( !dst || !src || w <= 0 || h <= 0 ) {
		return;
	}
	const nvrhi::TextureDesc &dstDesc = dst->getDesc();
	const nvrhi::TextureDesc &srcDesc = src->getDesc();

	// a framebuffer for the destination level / face, kept while it is used
	uint64_t key = (uint64_t)(uintptr_t)dst ^ ( (uint64_t)dstLevel << 56 ) ^ ( (uint64_t)dstFace << 60 );
	vkTargetFramebuffer_t &target = vkb.copyTargets[key];
	if ( !target.fb || target.fb->getDesc().colorAttachments[0].texture != dst ) {
		nvrhi::FramebufferDesc fbDesc;
		fbDesc.addColorAttachment( dst, nvrhi::TextureSubresourceSet( dstLevel, 1, dstFace, 1 ) );
		target.fb = vkr.device->createFramebuffer( fbDesc );
	}
	target.lastUsed = vkr.frameSerial;
	if ( !target.fb ) {
		return;
	}

	nvrhi::GraphicsPipelineHandle &pipeline = vkb.copyPipelines[(int)dstDesc.format];
	if ( !pipeline ) {
		pipeline = vkr.device->createGraphicsPipeline( VK_BlitPipelineDesc( vkb.copyFS ), target.fb->getFramebufferInfo() );
		if ( !pipeline ) {
			return;
		}
	}

	int levelW = Max( 1, (int)dstDesc.width >> dstLevel );
	int levelH = Max( 1, (int)dstDesc.height >> dstLevel );
	// the destination keeps OpenGL's row order, its rows are not flipped (see vk_local.h)
	nvrhi::Rect rect( dstX, Min( dstX + w, levelW ), dstY, Min( dstY + h, levelH ) );
	if ( rect.maxX <= rect.minX || rect.maxY <= rect.minY ) {
		return;
	}

	nvrhi::ICommandList *cmd = VK_FrameList();
	nvrhi::GraphicsState state;
	state.setPipeline( pipeline );
	state.setFramebuffer( target.fb );
	state.viewport.addViewport( nvrhi::Viewport( (float)levelW, (float)levelH ) );
	state.viewport.addScissorRect( rect );
	state.bindings.push_back( VK_BlitSet( src ) );
	cmd->setGraphicsState( state );

	int pc[8] = { dstX, dstY, srcX, srcY, (int)srcDesc.width, (int)srcDesc.height, 0, 0 };
	cmd->setPushConstants( pc, sizeof( pc ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );

	backEnd.c_copyFrameBuffer++;
}

void VK_Backend_Present( nvrhi::ICommandList *cmd, int swapIndex ) {
	if ( swapIndex < 0 || swapIndex >= vkr.numSwapImages || !vkr.backColor ) {
		return;
	}
	nvrhi::IFramebuffer *fb = vkr.swapFramebuffers[swapIndex];

	if ( !vkb.presentPipeline || vkb.presentFormat != vkr.swapFormat ) {
		vkb.presentPipeline = vkr.device->createGraphicsPipeline( VK_BlitPipelineDesc( vkb.presentFS ), fb->getFramebufferInfo() );
		vkb.presentFormat = vkr.swapFormat;
		if ( !vkb.presentPipeline ) {
			return;
		}
	}

	nvrhi::GraphicsState state;
	state.setPipeline( vkb.presentPipeline );
	state.setFramebuffer( fb );
	state.viewport.addViewportAndScissorRect( nvrhi::Viewport( (float)vkr.swapWidth, (float)vkr.swapHeight ) );
	state.bindings.push_back( VK_BlitSet( vkr.backColor ) );
	cmd->setGraphicsState( state );

	// r_brightness and r_gamma like r_gammaInShader (the old renderer's hardware gamma ramps don't exist here)
	struct {
		int		sourceSize[4];
		float	gamma[4];
	} pc;
	pc.sourceSize[0] = vkr.width;
	pc.sourceSize[1] = vkr.height;
	pc.sourceSize[2] = vkr.swapWidth;
	pc.sourceSize[3] = vkr.swapHeight;
	float brightness = r_brightness.GetFloat();
	float gamma = r_gamma.GetFloat() > 0.1f ? r_gamma.GetFloat() : 1.0f;
	pc.gamma[0] = pc.gamma[1] = pc.gamma[2] = brightness;
	pc.gamma[3] = 1.0f / gamma;
	cmd->setPushConstants( &pc, sizeof( pc ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );

	VK_ImGui_Draw( cmd, fb, vkr.swapWidth, vkr.swapHeight );

	// copy framebuffers of textures that weren't copied into for a while
	for ( auto it = vkb.copyTargets.begin(); it != vkb.copyTargets.end(); ) {
		if ( it->second.lastUsed + 8 < vkr.frameSerial ) {
			it = vkb.copyTargets.erase( it );
		} else {
			++it;
		}
	}
}

/*
================================================================================================

	Engine setup

================================================================================================
*/

void VK_InitGLEmulation( void ) {
	VK_GLEmu_InstallProcs();
}

void VK_SetupGLConfig( void ) {
	glConfig.vendor_string = (const char *)qglGetString( GL_VENDOR );
	glConfig.renderer_string = (const char *)qglGetString( GL_RENDERER );
	glConfig.version_string = (const char *)qglGetString( GL_VERSION );
	glConfig.extensions_string = (const char *)qglGetString( GL_EXTENSIONS );
	glConfig.glVersion = 2.1f;		// what the old code paths that test the version should assume

	glConfig.maxTextureSize = 16384;
	glConfig.maxTextureUnits = 8;
	glConfig.maxTextureCoords = 8;
	glConfig.maxTextureImageUnits = 16;
	glConfig.maxTextureAnisotropy = vkr.maxAnisotropy;
	glConfig.colorBits = 24;
	glConfig.alphabits = 8;
	glConfig.depthBits = 24;
	glConfig.stencilBits = 8;

	// what the GL texture emulation (vk_glemu.cpp) handles
	glConfig.multitextureAvailable = true;
	glConfig.textureCompressionAvailable = true;
	glConfig.bptcTextureCompressionAvailable = true;
	glConfig.anisotropicAvailable = vkr.maxAnisotropy > 1.0f;
	glConfig.textureLODBiasAvailable = true;
	glConfig.textureEnvAddAvailable = true;
	glConfig.textureEnvCombineAvailable = true;
	glConfig.registerCombinersAvailable = false;
	glConfig.cubeMapAvailable = true;
	glConfig.envDot3Available = true;
	glConfig.texture3DAvailable = true;
	glConfig.sharedTexturePaletteAvailable = false;
	glConfig.textureNonPowerOfTwoAvailable = true;

	// the vertex cache keeps its data in system memory: the back end copies what it draws into the
	// frame's stream buffer, there are no GL buffer objects
	glConfig.ARBVertexBufferObjectAvailable = false;

	// the old ARB2 back end never runs, but the material parser and the front end check these
	glConfig.ARBVertexProgramAvailable = true;
	glConfig.ARBFragmentProgramAvailable = true;
	glConfig.allowARB2Path = true;
	glConfig.twoSidedStencilAvailable = false;
	glConfig.depthBoundsTestAvailable = false;
	glConfig.glDebugOutputAvailable = false;
	glConfig.haveDebugContext = false;
}

// End of Code Modification - Vulkan Renderer ////////////////////////////////////////////////////////
