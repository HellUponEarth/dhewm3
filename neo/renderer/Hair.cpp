// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

//
// Hair as layers of strips, see Hair.h
//

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/Model_local.h"
#include "renderer/Hair.h"

idCVar r_hair( "r_hair", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"characters have real hair where there is a model of it, 0 = the hair painted on the original heads" );
idCVar r_hairDistance( "r_hairDistance", "512", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"farther away than this many units the painted hair is enough; zooming in counts as coming closer", 0.0f, 100000.0f );

static bool	hairShown = true;

/*
====================
R_Hair_Show
====================
*/
void R_Hair_Show( bool show ) {
	hairShown = show;
}

/*
====================
R_Hair_IsShown
====================
*/
bool R_Hair_IsShown( void ) {
	return hairShown;
}

/*
====================
R_Hair_Update

	The snapshot belongs to all views of a frame, so only the first one decides, and never a mirror's or a monitor's: the hair
	would switch back and forth between two views of the same head.
====================
*/
bool R_Hair_Update( idRenderEntityLocal *def ) {
	if ( !tr.viewDef || tr.viewDef->isSubview || !def->parms.joints || def->hairFrame == tr.frameCount ) {
		return false;
	}
	def->hairFrame = tr.frameCount;
	bool show = r_hair.GetBool();
	if ( show ) {
		// 1.33: a field of view of 90 degrees, 4:3
		const float zoom = tr.viewDef->projectionMatrix[5] / 1.333f;
		const float distance = ( def->parms.origin - tr.viewDef->renderView.vieworg ).LengthFast() / Max( zoom, 0.01f );
		// a head right at the limit must not flicker
		show = distance < r_hairDistance.GetFloat() * ( def->hairShown ? 1.1f : 1.0f );
	}
	if ( show == def->hairShown ) {
		return false;
	}
	def->hairShown = show;
	return true;
}

/*
====================
idMD5Mesh::Take
====================
*/
void idMD5Mesh::Take( idMD5Mesh &from ) {
	texCoords.Swap( from.texCoords );
	idSwap( numWeights, from.numWeights );
	idSwap( scaledWeights, from.scaledWeights );
	idSwap( weightIndex, from.weightIndex );
	idSwap( shader, from.shader );
	idSwap( numTris, from.numTris );
	idSwap( deformInfo, from.deformInfo );
	idSwap( surfaceNum, from.surfaceNum );
	idSwap( shared, from.shared );
}

/*
====================
idRenderModelMD5::LoadHair

	The weights are offsets from the joints, so they fit any head whose joints stand like those of the hair's own skeleton. The
	meshes of the head stay the first ones: decals, wounds and skins go by their numbers.
====================
*/
void idRenderModelMD5::LoadHair( void ) {
	idStr hairName = name;
	hairName.StripFileExtension();
	const char *suffix = "_hair";
	if ( hairName.Length() > (int)strlen( suffix ) && !hairName.Right( (int)strlen( suffix ) ).Icmp( suffix ) ) {
		return;		// this is the hair
	}
	hairName += suffix;
	hairName += ".md5mesh";
	if ( fileSystem->ReadFile( hairName, NULL, NULL ) <= 0 ) {
		return;
	}
	idRenderModelMD5 hair;
	hair.InitFromFile( hairName );
	if ( hair.IsDefaultModel() || !hair.meshes.Num() ) {
		return;
	}

	// tools/models/hair weights an eyebrow or a beard to the head where a face has no joint for it, so all of them are known
	idList<int> jointFor;
	jointFor.SetNum( hair.joints.Num() );
	for ( int i = 0; i < jointFor.Num(); i++ ) {
		jointFor[i] = -1;
		for ( int j = 0; j < joints.Num() && jointFor[i] < 0; j++ ) {
			if ( !joints[j].name.Icmp( hair.joints[i].name ) ) {
				jointFor[i] = j;
			}
		}
		if ( jointFor[i] < 0 ) {
			common->Warning( "%s: no joint '%s' in %s, the hair is left out", hairName.c_str(), hair.joints[i].name.c_str(), name.c_str() );
			return;
		}
	}

	idList<idMD5Mesh> all;
	all.SetGranularity( 1 );
	all.SetNum( meshes.Num() + hair.meshes.Num() );
	for ( int i = 0; i < meshes.Num(); i++ ) {
		all[i].Take( meshes[i] );
	}
	for ( int i = 0; i < hair.meshes.Num(); i++ ) {
		idMD5Mesh &mesh = all[meshes.Num() + i];
		mesh.Take( hair.meshes[i] );
		for ( int w = 0; w < mesh.numWeights; w++ ) {
			int &joint = mesh.weightIndex[w * 2];
			joint = jointFor[joint / (int)sizeof( idJointMat )] * (int)sizeof( idJointMat );
		}
	}
	meshes.Swap( all );
	bounds.AddBounds( hair.bounds );
}
