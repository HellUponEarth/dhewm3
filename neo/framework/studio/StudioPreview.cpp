/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Live previews of the material and FX editors: one model and one light in a private render world,
// rendered into a corner of the frame and captured into an image that the ImGui panel shows. It uses
// the engine's own renderer, so a preview looks exactly like the material or particle does in game.

#include "framework/Common.h"

#if !defined( IMGUI_DISABLE ) && !defined( ID_DEDICATED )

#define IMGUI_DEFINE_MATH_OPERATORS
#include "framework/studio/StudioLocal.h"

#include "framework/DeclManager.h"
#include "renderer/tr_local.h"
#include "renderer/ModelManager.h"
#include "sys/sys_imgui.h"
#include "libs/imgui/imgui_internal.h"

static const int STUDIO_PREVIEW_SIZE = 256;

/*
====================
idStudioPreview::idStudioPreview
====================
*/
idStudioPreview::idStudioPreview( const char *name ) {
	imageName = name;
	world = NULL;
	entity = light = -1;
	model = NULL;
	customShader = NULL;
	modelDirty = false;
	frame = idBounds( vec3_origin ).Expand( 32.0f );
	wanted = ready = false;
	yaw = 45.0f;
	pitch = 20.0f;
	zoom = 1.0f;
	lightColor.Set( 1.0f, 1.0f, 1.0f );
	startTime = 0;
}

/*
====================
idStudioPreview::SetModel
====================
*/
void idStudioPreview::SetModel( idRenderModel *newModel, const idMaterial *shader, bool reframe ) {
	model = newModel;
	customShader = shader;
	modelDirty = true;
	if ( reframe ) {
		frame = model ? model->Bounds( NULL ) : idBounds();
		if ( frame.IsCleared() || frame.GetRadius() < 1.0f ) {
			frame = idBounds( vec3_origin ).Expand( 32.0f );
		}
	}
}

/*
====================
idStudioPreview::DropModel
====================
*/
void idStudioPreview::DropModel( void ) {
	if ( world && entity >= 0 ) {
		world->FreeEntityDef( entity );
	}
	entity = -1;
	model = NULL;
	customShader = NULL;
	modelDirty = false;
}

/*
====================
idStudioPreview::Restart
====================
*/
void idStudioPreview::Restart( void ) {
	startTime = com_frameTime;
	modelDirty = true;
}

/*
====================
idStudioPreview::Free
====================
*/
void idStudioPreview::Free( void ) {
	if ( world ) {
		renderSystem->FreeRenderWorld( world );
		world = NULL;
	}
	entity = light = -1;
	modelDirty = model != NULL;
	ready = false;
}

/*
====================
StudioEditorPreviewImage

	The capture target exists from the start, so looking it up never tries to load a file of that name
====================
*/
static void StudioEditorPreviewImage( idImage *image ) {
	byte data[8][8][4];
	memset( data, 0, sizeof( data ) );
	image->GenerateImage( (byte *)data, 8, 8, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

/*
====================
idStudioPreview::Render
====================
*/
void idStudioPreview::Render( void ) {
	if ( !wanted ) {
		return;
	}
	wanted = false;	// the widget asks again every frame it is on screen
	globalImages->ImageFromFunction( imageName, StudioEditorPreviewImage );
	if ( !world ) {
		world = renderSystem->AllocRenderWorld();
		world->InitFromMap( NULL );
		entity = light = -1;
		modelDirty = true;
	}
	if ( modelDirty ) {
		// a new entity every time: dynamic models (particles) cache their surfaces per entity
		if ( entity >= 0 ) {
			world->FreeEntityDef( entity );
			entity = -1;
		}
		if ( model ) {
			renderEntity_t rent;
			memset( &rent, 0, sizeof( rent ) );
			rent.hModel = model;
			rent.customShader = customShader;
			rent.axis.Identity();
			rent.shaderParms[ SHADERPARM_RED ] = 1.0f;
			rent.shaderParms[ SHADERPARM_GREEN ] = 1.0f;
			rent.shaderParms[ SHADERPARM_BLUE ] = 1.0f;
			rent.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
			rent.shaderParms[ SHADERPARM_TIMEOFFSET ] = -MS2SEC( startTime );
			rent.bounds = model->Bounds( &rent );
			entity = world->AddEntityDef( &rent );
		}
		modelDirty = false;
	}

	const float radius = Max( frame.GetRadius(), 16.0f );
	const idVec3 center = frame.GetCenter();
	const idMat3 axis = idAngles( pitch, yaw, 0.0f ).ToMat3();
	// 60 degree view: twice the radius fits the whole model
	const idVec3 eye = center - axis[0] * ( radius * 2.0f * zoom );

	// the light sits above the camera, so the lit side always faces the viewer
	renderLight_t rl;
	memset( &rl, 0, sizeof( rl ) );
	rl.origin = eye + axis[2] * radius - axis[1] * radius * 0.5f;
	rl.axis.Identity();
	rl.lightRadius.Set( radius * 8.0f, radius * 8.0f, radius * 8.0f );
	rl.pointLight = true;
	rl.noShadows = true;
	rl.shaderParms[ SHADERPARM_RED ] = lightColor.x;
	rl.shaderParms[ SHADERPARM_GREEN ] = lightColor.y;
	rl.shaderParms[ SHADERPARM_BLUE ] = lightColor.z;
	rl.shaderParms[ SHADERPARM_ALPHA ] = 1.0f;
	if ( light < 0 ) {
		light = world->AddLightDef( &rl );
	} else {
		world->UpdateLightDef( light, &rl );
	}

	renderSystem->CropRenderSize( STUDIO_PREVIEW_SIZE, STUDIO_PREVIEW_SIZE, true, true );
	renderSystem->SetColor4( 0.11f, 0.12f, 0.14f, 1.0f );
	renderSystem->DrawStretchPic( 0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, 0, 0, 1, 1, declManager->FindMaterial( "_white" ) );
	renderSystem->SetColor4( 1.0f, 1.0f, 1.0f, 1.0f );
	renderView_t rv;
	memset( &rv, 0, sizeof( rv ) );
	rv.width = SCREEN_WIDTH;
	rv.height = SCREEN_HEIGHT;
	rv.fov_x = rv.fov_y = 60.0f;	// the crop is square
	rv.vieworg = eye;
	rv.viewaxis = axis;
	rv.time = com_frameTime;
	world->RenderScene( &rv );
	renderSystem->CaptureRenderToImage( imageName );
	renderSystem->UnCrop();
	ready = true;
}

/*
====================
idStudioPreview::DrawWidget
====================
*/
void idStudioPreview::DrawWidget( float size, const char *emptyText ) {
	const ImVec2 pos = ImGui::GetCursorScreenPos();
	ImGui::InvisibleButton( "##preview", ImVec2( size, size ) );
	ImDrawList *dl = ImGui::GetWindowDrawList();
	idImage *img = model ? globalImages->GetImage( imageName ) : NULL;
	if ( img && img->texnum != idImage::TEXTURE_NOT_LOADED && ready ) {
		// captured like the asset browser's preview: row 0 is the bottom
		dl->AddImage( ImTextureRef( (ImTextureID)img->texnum ), pos, pos + ImVec2( size, size ), ImVec2( 0, 1 ), ImVec2( 1, 0 ) );
	} else {
		dl->AddRectFilled( pos, pos + ImVec2( size, size ), IM_COL32( 24, 26, 30, 255 ) );
		dl->AddText( pos + ImVec2( 8, 8 ), IM_COL32( 160, 160, 160, 255 ), model ? "loading..." : emptyText );
	}
	if ( ImGui::IsItemActive() ) {
		yaw -= ImGui::GetIO().MouseDelta.x * 0.5f;
		pitch = idMath::ClampFloat( -89.0f, 89.0f, pitch + ImGui::GetIO().MouseDelta.y * 0.5f );
	}
	if ( ImGui::IsItemHovered() && ImGui::GetIO().MouseWheel != 0.0f ) {
		zoom = idMath::ClampFloat( 0.2f, 5.0f, zoom * idMath::Pow( 0.85f, ImGui::GetIO().MouseWheel ) );
	}
	if ( ImGui::IsItemHovered() && model ) {
		ImGui::SetTooltip( "Drag to turn, wheel to zoom" );
	}
	wanted = model != NULL;
}

/*
====================
Studio_InputString

	An ImGui text field (or text box) that edits an idStr of any length.
====================
*/
static idList<char> inputBuffer;

/*
====================
InputStringResize
====================
*/
static int InputStringResize( ImGuiInputTextCallbackData *data ) {
	if ( data->EventFlag == ImGuiInputTextFlags_CallbackResize ) {
		inputBuffer.SetNum( data->BufSize + 256 );
		data->Buf = inputBuffer.Ptr();
	}
	return 0;
}

/*
====================
Studio_InputString
====================
*/
bool Studio_InputString( const char *label, idStr &value, bool multiline, float height, int flags ) {
	inputBuffer.SetNum( value.Length() + 256 );
	memcpy( inputBuffer.Ptr(), value.c_str(), value.Length() + 1 );
	flags |= ImGuiInputTextFlags_CallbackResize;
	bool changed;
	if ( multiline ) {
		changed = ImGui::InputTextMultiline( label, inputBuffer.Ptr(), inputBuffer.Num(), ImVec2( -FLT_MIN, height ), flags, InputStringResize );
	} else {
		changed = ImGui::InputText( label, inputBuffer.Ptr(), inputBuffer.Num(), flags, InputStringResize );
	}
	if ( changed ) {
		value = inputBuffer.Ptr();
	}
	return changed;
}

#endif // ImGui available
