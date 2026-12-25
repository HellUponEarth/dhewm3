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


// Code Modification - Half Resolution Particles ///////////////////////////////////////////////////////
// Smoke, steam and fire up close cover the screen many times over, and every layer is blended at full resolution although
// the pictures on the particles are soft and magnified. Surfaces that qualify (VK_HalfResSurface in vk_backend.cpp) are
// drawn into a layer of a quarter of the pixels instead, which goes over the picture when something else has to be drawn on
// top of it or the particles are done.
//
// The layer holds premultiplied light and the share of the picture that shows through, which can express the blend modes
// that add or cover, not those that multiply. It has no depth buffer: these surfaces are soft particles, whose shader
// fades them to nothing where they reach the scene, against the layer's own depth picture.
//
// Cost when it runs: a depth pass of a quarter of the pixels per view, and per composite a clear of the layer and up to
// 12 texel reads per covered pixel. With r_vkHalfResParticles 0 nothing here is made or run.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Vulkan/vk_local.h"

typedef struct {
	int			rect[4];
	float		projection[4];
} vkHalfResParms_t;

static struct {
	nvrhi::TextureHandle			color;
	nvrhi::TextureHandle			depth;
	nvrhi::FramebufferHandle		colorFramebuffer;
	nvrhi::FramebufferHandle		depthFramebuffer;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::GraphicsPipelineHandle	depthPipeline;
	nvrhi::GraphicsPipelineHandle	compositePipeline;
	nvrhi::BindingSetHandle			depthSet;
	nvrhi::BindingSetHandle			compositeSet;
	nvrhi::ITexture *				setsFor;		// the full resolution depth that the sets read
	bool							failed;
} vkhr;

void VK_HalfRes_Shutdown( void ) {
	vkhr.compositeSet = vkhr.depthSet = nullptr;
	vkhr.compositePipeline = vkhr.depthPipeline = nullptr;
	vkhr.layout = nullptr;
	vkhr.colorFramebuffer = vkhr.depthFramebuffer = nullptr;
	vkhr.color = vkhr.depth = nullptr;
	vkhr.setsFor = NULL;
	vkhr.failed = false;
}

static nvrhi::ShaderHandle VK_HalfRes_Shader( const char *name, nvrhi::ShaderType type ) {
	const vkShaderBinary_t *bin = VK_FindShaderBinary( name );
	if ( !bin ) {
		return nullptr;
	}
	nvrhi::ShaderDesc desc;
	desc.setShaderType( type ).setDebugName( name ).setEntryName( "main" );
	return vkr.device->createShader( desc, bin->code, bin->size );
}

static nvrhi::TextureHandle VK_HalfRes_Texture( nvrhi::Format format, const char *name, const nvrhi::Color &clear ) {
	nvrhi::TextureDesc desc;
	desc.width = ( vkr.width + 1 ) / 2;
	desc.height = ( vkr.height + 1 ) / 2;
	desc.format = format;
	desc.debugName = name;
	desc.isRenderTarget = true;
	desc.setClearValue( clear );
	desc.initialState = nvrhi::ResourceStates::ShaderResource;
	desc.keepInitialState = true;
	return vkr.device->createTexture( desc );
}

static nvrhi::GraphicsPipelineHandle VK_HalfRes_Pipeline( const char *fragment, bool blend, const nvrhi::FramebufferInfo &info ) {
	nvrhi::GraphicsPipelineDesc desc;
	desc.VS = VK_HalfRes_Shader( "fullscreen.vert", nvrhi::ShaderType::Vertex );
	desc.PS = VK_HalfRes_Shader( fragment, nvrhi::ShaderType::Pixel );
	desc.primType = nvrhi::PrimitiveType::TriangleList;
	desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
	desc.renderState.rasterState.setCullNone().setScissorEnable( true );
	if ( blend ) {
		// picture = layer light + picture * share that shows through; the picture's own alpha stays for the glass masks
		desc.renderState.blendState.targets[0].enableBlend().setSrcBlend( nvrhi::BlendFactor::One ).setDestBlend( nvrhi::BlendFactor::SrcAlpha )
			.setColorWriteMask( nvrhi::ColorMask::Red | nvrhi::ColorMask::Green | nvrhi::ColorMask::Blue );
	}
	desc.bindingLayouts = { vkhr.layout };
	if ( !desc.VS || !desc.PS ) {
		return nullptr;
	}
	return vkr.device->createGraphicsPipeline( desc, info );
}

// textures of the window's size, pipelines and sets; false when the driver refuses something
static bool VK_HalfRes_Ensure( nvrhi::ITexture *sceneDepth ) {
	if ( vkhr.failed ) {
		return false;
	}
	const uint32_t width = ( vkr.width + 1 ) / 2, height = ( vkr.height + 1 ) / 2;
	if ( !vkhr.color || vkhr.color->getDesc().width != width || vkhr.color->getDesc().height != height ) {
		vkhr.setsFor = NULL;
		vkhr.color = VK_HalfRes_Texture( nvrhi::Format::RGBA16_FLOAT, "half resolution particles", nvrhi::Color( 0.0f, 0.0f, 0.0f, 1.0f ) );
		vkhr.depth = VK_HalfRes_Texture( nvrhi::Format::R32_FLOAT, "half resolution depth", nvrhi::Color( 1.0f ) );
		if ( vkhr.color && vkhr.depth ) {
			vkhr.colorFramebuffer = vkr.device->createFramebuffer( nvrhi::FramebufferDesc().addColorAttachment( vkhr.color ) );
			vkhr.depthFramebuffer = vkr.device->createFramebuffer( nvrhi::FramebufferDesc().addColorAttachment( vkhr.depth ) );
		}
	}
	if ( !vkhr.layout ) {
		nvrhi::BindingLayoutDesc layout;
		layout.setVisibility( nvrhi::ShaderType::Pixel );
		for ( int i = 0; i < 3; i++ ) {
			layout.addItem( nvrhi::BindingLayoutItem::Texture_SRV( i ) );
		}
		layout.addItem( nvrhi::BindingLayoutItem::PushConstants( 0, sizeof( vkHalfResParms_t ) ) );
		vkhr.layout = vkr.device->createBindingLayout( layout );
	}
	if ( !vkhr.colorFramebuffer || !vkhr.depthFramebuffer || !vkhr.layout ) {
		vkhr.failed = true;
	}
	if ( !vkhr.failed && !vkhr.depthPipeline ) {
		vkhr.depthPipeline = VK_HalfRes_Pipeline( "halfres_depth.frag", false, vkhr.depthFramebuffer->getFramebufferInfo() );
		vkhr.compositePipeline = VK_HalfRes_Pipeline( "halfres_composite.frag", true, vkr.backFramebuffer->getFramebufferInfo() );
		vkhr.failed = !vkhr.depthPipeline || !vkhr.compositePipeline;
	}
	if ( vkhr.failed ) {
		common->Warning( "Vulkan: half resolution particles are off, their pipelines couldn't be created" );
		return false;
	}
	if ( vkhr.setsFor != sceneDepth ) {
		nvrhi::BindingSetDesc set;
		set.addItem( nvrhi::BindingSetItem::Texture_SRV( 0, sceneDepth ) );
		set.addItem( nvrhi::BindingSetItem::Texture_SRV( 1, vkhr.color ) );
		set.addItem( nvrhi::BindingSetItem::Texture_SRV( 2, vkhr.depth ) );
		set.addItem( nvrhi::BindingSetItem::PushConstants( 0, sizeof( vkHalfResParms_t ) ) );
		vkhr.compositeSet = vkr.device->createBindingSet( set, vkhr.layout );
		// the depth pass writes the depth picture: something else has to sit in the slots it doesn't read
		nvrhi::BindingSetDesc depthSet;
		for ( int i = 0; i < 3; i++ ) {
			depthSet.addItem( nvrhi::BindingSetItem::Texture_SRV( i, sceneDepth ) );
		}
		depthSet.addItem( nvrhi::BindingSetItem::PushConstants( 0, sizeof( vkHalfResParms_t ) ) );
		vkhr.depthSet = vkr.device->createBindingSet( depthSet, vkhr.layout );
		vkhr.setsFor = sceneDepth;
	}
	return vkhr.compositeSet && vkhr.depthSet;
}

static void VK_HalfRes_Fullscreen( nvrhi::ICommandList *cmd, nvrhi::IGraphicsPipeline *pipeline, nvrhi::IFramebuffer *framebuffer,
								   nvrhi::IBindingSet *set, const nvrhi::Rect &rect, const vkHalfResParms_t &parms ) {
	const nvrhi::FramebufferInfoEx &info = framebuffer->getFramebufferInfo();
	nvrhi::GraphicsState state;
	state.pipeline = pipeline;
	state.framebuffer = framebuffer;
	state.viewport.addViewport( nvrhi::Viewport( (float)info.width, (float)info.height ) );
	state.viewport.addScissorRect( rect );
	state.bindings = { set };
	cmd->setGraphicsState( state );
	cmd->setPushConstants( &parms, sizeof( parms ) );
	cmd->draw( nvrhi::DrawArguments().setVertexCount( 3 ) );
}

// the layer's depth picture for the part of the window that the view covers
bool VK_HalfRes_BeginView( nvrhi::ICommandList *cmd, nvrhi::ITexture *sceneDepth, const nvrhi::Rect &view ) {
	if ( !VK_HalfRes_Ensure( sceneDepth ) ) {
		return false;
	}
	vkHalfResParms_t parms;
	memset( &parms, 0, sizeof( parms ) );
	const nvrhi::Rect rect( view.minX / 2, Min( ( view.maxX + 1 ) / 2, (int)vkhr.depth->getDesc().width ),
		view.minY / 2, Min( ( view.maxY + 1 ) / 2, (int)vkhr.depth->getDesc().height ) );
	VK_HalfRes_Fullscreen( cmd, vkhr.depthPipeline, vkhr.depthFramebuffer, vkhr.depthSet, rect, parms );
	return true;
}

void VK_HalfRes_Clear( nvrhi::ICommandList *cmd ) {
	cmd->clearTextureFloat( vkhr.color, nvrhi::AllSubresources, nvrhi::Color( 0.0f, 0.0f, 0.0f, 1.0f ) );
}

nvrhi::IFramebuffer *VK_HalfRes_Framebuffer( void ) {
	return vkhr.colorFramebuffer;
}

nvrhi::ITexture *VK_HalfRes_Depth( void ) {
	return vkhr.depth;
}

// rect: window pixels that the layer covers
void VK_HalfRes_Composite( nvrhi::ICommandList *cmd, const nvrhi::Rect &rect, const float *projection ) {
	vkHalfResParms_t parms;
	parms.rect[0] = rect.minX / 2;
	parms.rect[1] = rect.minY / 2;
	parms.rect[2] = Min( ( rect.maxX + 1 ) / 2, (int)vkhr.color->getDesc().width ) - 1;
	parms.rect[3] = Min( ( rect.maxY + 1 ) / 2, (int)vkhr.color->getDesc().height ) - 1;
	parms.projection[0] = projection[10];
	parms.projection[1] = projection[14];
	parms.projection[2] = parms.projection[3] = 0.0f;
	VK_HalfRes_Fullscreen( cmd, vkhr.compositePipeline, vkr.backFramebuffer, vkhr.compositeSet, rect, parms );
}
// End of Code Modification - Half Resolution Particles ////////////////////////////////////////////////
