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
// Dear ImGui (settings menu, Studio editor windows) on the new renderer.
//
// sys_imgui.cpp keeps using ImGui's OpenGL2 backend for texture management: its GL calls go through the
// qgl pointers into the texture emulation (vk_glemu.cpp), so ImGui's font atlas and the editor's
// textures are ordinary emulated GL textures in the bindless table and an ImTextureID is a GL texture
// name. Only the drawing is done here, directly into the swapchain image after the game picture
// (so the UI is never scaled with the game resolution and gamma isn't applied to it twice).
// End of Code Modification - Vulkan Renderer ////////////////////////////////////////////////////////

// NVRHI pulls in C++ standard headers, which must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/nvrhi.h>

#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "libs/imgui/imgui.h"

#include "renderer/Vulkan/vk_local.h"

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////

#ifdef IMGUI_DISABLE

// built without Dear ImGui: nothing to draw
void VK_ImGui_RenderDrawData( ImDrawData * ) {}
void VK_ImGui_Draw( nvrhi::ICommandList *, nvrhi::IFramebuffer *, int, int ) {}
void VK_ImGui_Shutdown( void ) {}

#else // !IMGUI_DISABLE

static struct {
	ImDrawData *					drawData;		// from the last ImGuiHooks::EndFrame(), valid until NewFrame()
	nvrhi::ShaderHandle				vs;
	nvrhi::ShaderHandle				fs;
	nvrhi::InputLayoutHandle		inputLayout;
	nvrhi::BindingLayoutHandle		layout;
	nvrhi::BindingSetHandle			set;
	nvrhi::GraphicsPipelineHandle	pipeline;
	nvrhi::Format					pipelineFormat;
} vki;

static bool VK_ImGui_CreateObjects( nvrhi::IFramebuffer *fb ) {
	nvrhi::IDevice *device = vkr.device;
	if ( !vki.vs ) {
		const vkShaderBinary_t *vs = VK_FindShaderBinary( "imgui.vert" );
		const vkShaderBinary_t *fs = VK_FindShaderBinary( "imgui.frag" );
		if ( !vs || !fs ) {
			return false;
		}
		vki.vs = device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Vertex ).setDebugName( "imgui.vert" ), vs->code, vs->size );
		vki.fs = device->createShader( nvrhi::ShaderDesc().setShaderType( nvrhi::ShaderType::Pixel ).setDebugName( "imgui.frag" ), fs->code, fs->size );

		nvrhi::VertexAttributeDesc attribs[3];
		attribs[0].setName( "POSITION" ).setFormat( nvrhi::Format::RG32_FLOAT ).setBufferIndex( 0 )
			.setOffset( offsetof( ImDrawVert, pos ) ).setElementStride( sizeof( ImDrawVert ) );
		attribs[1].setName( "TEXCOORD" ).setFormat( nvrhi::Format::RG32_FLOAT ).setBufferIndex( 0 )
			.setOffset( offsetof( ImDrawVert, uv ) ).setElementStride( sizeof( ImDrawVert ) );
		attribs[2].setName( "COLOR" ).setFormat( nvrhi::Format::RGBA8_UNORM ).setBufferIndex( 0 )
			.setOffset( offsetof( ImDrawVert, col ) ).setElementStride( sizeof( ImDrawVert ) );
		vki.inputLayout = device->createInputLayout( attribs, 3 );

		nvrhi::BindingLayoutDesc layout;
		layout.setVisibility( nvrhi::ShaderType::All );
		layout.addItem( nvrhi::BindingLayoutItem::Sampler( 0 ).setSize( VK_NUM_SAMPLERS ) );
		layout.addItem( nvrhi::BindingLayoutItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 32 ) );
		vki.layout = device->createBindingLayout( layout );

		nvrhi::BindingSetDesc set;
		for ( int i = 0; i < VK_NUM_SAMPLERS; i++ ) {
			set.addItem( nvrhi::BindingSetItem::Sampler( 0, VK_Sampler( i ) ).setArrayElement( i ) );
		}
		set.addItem( nvrhi::BindingSetItem::PushConstants( VK_PUSH_CONSTANT_SLOT, 32 ) );
		vki.set = device->createBindingSet( set, vki.layout );
	}
	if ( !vki.pipeline || vki.pipelineFormat != vkr.swapFormat ) {
		nvrhi::GraphicsPipelineDesc desc;
		desc.setPrimType( nvrhi::PrimitiveType::TriangleList );
		desc.setInputLayout( vki.inputLayout );
		desc.setVertexShader( vki.vs );
		desc.setPixelShader( vki.fs );
		desc.addBindingLayout( vki.layout );
		desc.addBindingLayout( VK_BindlessLayout() );
		nvrhi::BlendState::RenderTarget &rt = desc.renderState.blendState.targets[0];
		rt.enableBlend().setSrcBlend( nvrhi::BlendFactor::SrcAlpha ).setDestBlend( nvrhi::BlendFactor::InvSrcAlpha )
			.setSrcBlendAlpha( nvrhi::BlendFactor::One ).setDestBlendAlpha( nvrhi::BlendFactor::InvSrcAlpha );
		desc.renderState.depthStencilState.setDepthTestEnable( false ).setDepthWriteEnable( false ).setStencilEnable( false );
		desc.renderState.rasterState.setCullNone().setDepthClipEnable( true ).setScissorEnable( true );
		vki.pipeline = device->createGraphicsPipeline( desc, fb->getFramebufferInfo() );
		vki.pipelineFormat = vkr.swapFormat;
	}
	return vki.pipeline != NULL;
}

void VK_ImGui_RenderDrawData( ImDrawData *drawData ) {
	vki.drawData = drawData;
}

void VK_ImGui_Draw( nvrhi::ICommandList *cmd, nvrhi::IFramebuffer *fb, int width, int height ) {
	ImDrawData *dd = vki.drawData;
	vki.drawData = NULL;
	if ( !dd || !dd->Valid || dd->CmdListsCount == 0 || dd->DisplaySize.x <= 0.0f || dd->DisplaySize.y <= 0.0f ) {
		return;
	}
	if ( !VK_ImGui_CreateObjects( fb ) ) {
		return;
	}

	// ImGui's coordinates are top-down like the render target, the viewport is NVRHI's (see vk_local.h)
	struct {
		float	scaleTranslate[4];
		int		texInfo[4];
	} pc;
	pc.scaleTranslate[0] = 2.0f / dd->DisplaySize.x;
	pc.scaleTranslate[1] = -2.0f / dd->DisplaySize.y;
	pc.scaleTranslate[2] = -1.0f - dd->DisplayPos.x * pc.scaleTranslate[0];
	pc.scaleTranslate[3] = 1.0f - dd->DisplayPos.y * pc.scaleTranslate[1];

	const ImVec2 clipOff = dd->DisplayPos;
	const ImVec2 clipScale = dd->FramebufferScale;
	vkStreamBuffer &stream = VK_CurrentFrame().stream;

	for ( int n = 0; n < dd->CmdListsCount; n++ ) {
		const ImDrawList *list = dd->CmdLists[n];
		uint64_t vertexOffset, indexOffset;
		nvrhi::IBuffer *vb = stream.Alloc( list->VtxBuffer.Data, (uint64_t)list->VtxBuffer.Size * sizeof( ImDrawVert ), 16, &vertexOffset );
		nvrhi::IBuffer *ib = stream.Alloc( list->IdxBuffer.Data, (uint64_t)list->IdxBuffer.Size * sizeof( ImDrawIdx ), 16, &indexOffset );
		if ( !vb || !ib ) {
			return;
		}
		for ( int c = 0; c < list->CmdBuffer.Size; c++ ) {
			const ImDrawCmd *dc = &list->CmdBuffer[c];
			if ( dc->UserCallback ) {
				// ImDrawCallback_ResetRenderState needs nothing here, every draw sets the whole state
				if ( dc->UserCallback != ImDrawCallback_ResetRenderState ) {
					dc->UserCallback( list, dc );
				}
				continue;
			}
			int x1 = (int)( ( dc->ClipRect.x - clipOff.x ) * clipScale.x );
			int y1 = (int)( ( dc->ClipRect.y - clipOff.y ) * clipScale.y );
			int x2 = (int)( ( dc->ClipRect.z - clipOff.x ) * clipScale.x );
			int y2 = (int)( ( dc->ClipRect.w - clipOff.y ) * clipScale.y );
			x1 = Max( x1, 0 );
			y1 = Max( y1, 0 );
			x2 = Min( x2, width );
			y2 = Min( y2, height );
			if ( x2 <= x1 || y2 <= y1 ) {
				continue;
			}

			vkTextureRef_t tex = VK_GetTexture( (unsigned int)dc->GetTexID() );

			nvrhi::GraphicsState state;
			state.setPipeline( vki.pipeline );
			state.setFramebuffer( fb );
			state.viewport.addViewport( nvrhi::Viewport( (float)width, (float)height ) );
			state.viewport.addScissorRect( nvrhi::Rect( x1, x2, y1, y2 ) );
			state.bindings.push_back( vki.set );
			state.bindings.push_back( VK_BindlessTable() );
			nvrhi::VertexBufferBinding vbb;
			vbb.buffer = vb;
			vbb.slot = 0;
			vbb.offset = vertexOffset;
			state.vertexBuffers.push_back( vbb );
			nvrhi::IndexBufferBinding ibb;
			ibb.buffer = ib;
			ibb.format = ( sizeof( ImDrawIdx ) == 2 ) ? nvrhi::Format::R16_UINT : nvrhi::Format::R32_UINT;
			ibb.offset = (uint32_t)indexOffset;
			state.setIndexBuffer( ibb );
			cmd->setGraphicsState( state );

			pc.texInfo[0] = tex.slot;
			pc.texInfo[1] = tex.sampler;
			pc.texInfo[2] = vkr.hdrOutput;	// Code Modification - HDR Output
			pc.texInfo[3] = r_vkHDRPaperWhite.GetInteger();
			cmd->setPushConstants( &pc, sizeof( pc ) );

			nvrhi::DrawArguments args;
			args.setVertexCount( dc->ElemCount ).setStartIndexLocation( dc->IdxOffset ).setStartVertexLocation( dc->VtxOffset );
			cmd->drawIndexed( args );
		}
	}
}

void VK_ImGui_Shutdown( void ) {
	vki.drawData = NULL;
	vki.pipeline = nullptr;
	vki.set = nullptr;
	vki.layout = nullptr;
	vki.inputLayout = nullptr;
	vki.fs = nullptr;
	vki.vs = nullptr;
}

#endif // !IMGUI_DISABLE

// End of Code Modification - Vulkan Renderer ////////////////////////////////////////////////////////
