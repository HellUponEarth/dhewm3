// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Realistic eyes, see Eyes.h. Start with R_Eye_SetVertexes(); how an eye looks is in Vulkan/shaders/eye_surface.glsl.
#include "sys/platform.h"
#include "renderer/tr_local.h"

#include "renderer/Eyes.h"

idCVar r_eyes( "r_eyes", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"eyes of characters with a clear, wet front and the iris behind it. 0 = the flat picture of an iris, as in the original, at no cost" );

// the patch is flat and lies in the opening of the lids; the ball it stands for is a little larger than the patch is far from
// its middle, or the corners of the eye would face sideways
static const float EYE_BALL_SCALE = 1.15f;

/*
====================
R_Eye_IsLit
====================
*/
bool R_Eye_IsLit( const idMaterial *material ) {
	return material->EyeStage() >= 0 && r_eyes.GetBool();
}

/*
====================
R_Eye_SetVertexes

	The lids are told apart by the height in the model: heads are built upright. A body that lies on its side can get
	the shade of the upper lid on the lower one.
====================
*/
void R_Eye_SetVertexes( const idMaterial *material, idDrawVert *ac, const int *verts, int numVerts, const idVec3 &origin,
					   const idVec3 &dir, const idVec3 &across, const idVec3 &up ) {
	// the picture's axes follow a hidden triangle of the model and can lie any way round, so the lids are found
	// by the height in the model and the corners by what is level and across the gaze
	idVec3 lidAxis = idVec3( 0.0f, 0.0f, 1.0f ) - dir * dir.z;
	if ( lidAxis.Normalize() < 0.01f ) {
		lidAxis = up;	// looks straight up or down
	}
	const idVec3 cornerAxis = dir.Cross( lidAxis );
	float radius = 0.0f;
	float low = idMath::INFINITY, high = -idMath::INFINITY, left = idMath::INFINITY, right = -idMath::INFINITY;
	for ( int i = 0; i < numVerts; i++ ) {
		const idVec3 local = ac[verts[i]].xyz - origin;
		radius = Max( radius, local.LengthFast() );
		const float v = local * lidAxis, u = local * cornerAxis;
		low = Min( low, v );
		high = Max( high, v );
		left = Min( left, u );
		right = Max( right, u );
	}
	const float height = Max( high - low, 1e-4f ), width = Max( right - left, 1e-4f );
	const byte ball = (byte)idMath::ClampInt( 1, 255, idMath::FtoiFast( radius * EYE_BALL_SCALE * ( 255.0f / EYE_RADIUS_RANGE ) + 0.5f ) );
	const byte iris = (byte)idMath::ClampInt( 1, 255, idMath::FtoiFast( material->EyeIrisRadius() * ( 255.0f / EYE_IRIS_RANGE ) + 0.5f ) );
	for ( int i = 0; i < numVerts; i++ ) {
		idDrawVert &vert = ac[verts[i]];
		const idVec3 local = vert.xyz - origin;
		vert.normal = dir;
		vert.tangents[0] = across;
		vert.tangents[1] = up;
		vert.color[0] = ball;
		vert.color[1] = (byte)idMath::FtoiFast( ( local * lidAxis - low ) / height * 255.0f );
		vert.color[2] = iris;
		vert.color[3] = (byte)idMath::FtoiFast( ( local * cornerAxis - left ) / width * 255.0f );
	}
}
