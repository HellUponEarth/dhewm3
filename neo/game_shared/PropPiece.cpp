/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "renderer/ModelManager.h"
#include "gamesys/SysCvar.h"
#include "Entity.h"
#include "Projectile.h"
#include "Game_local.h"

#include "PropPiece.h"

static const char *		PROP_PIECE_MODEL	= "_PropPiece_Snapshot_";

/*
====================
idPropPiece::idPropPiece
====================
*/
idPropPiece::idPropPiece( void ) {
	bitMaterial = NULL;
	random.SetSeed( gameLocal.random.RandomInt() );
}

/*
====================
idPropPiece::~idPropPiece
====================
*/
idPropPiece::~idPropPiece( void ) {
	parts.DeleteContents( true );
}

/*
====================
idPropPiece::PartFor
====================
*/
idPropPiece::piecePart_t *idPropPiece::PartFor( const idMaterial *material ) {
	for ( int i = 0; i < parts.Num(); i++ ) {
		if ( parts[i]->material == material ) {
			return parts[i];
		}
	}
	piecePart_t *part = new piecePart_t;
	part->material = material;
	part->verts.SetGranularity( 64 );
	part->indexes.SetGranularity( 128 );
	parts.Append( part );
	return part;
}

/*
====================
idPropPiece::AddVert
====================
*/
int idPropPiece::AddVert( piecePart_t *part, idHashIndex &hash, const idDrawVert &v ) {
	// the sum of the coordinates that idHashIndex would take is the same for half of a flat piece
	const int key = idMath::Ftoi( v.xyz.x * 4.0f ) * 73 + idMath::Ftoi( v.xyz.y * 4.0f ) * 1291 + idMath::Ftoi( v.xyz.z * 4.0f ) * 7919;
	for ( int i = hash.First( key ); i != -1; i = hash.Next( i ) ) {
		const idDrawVert &other = part->verts[i];
		if ( other.xyz.Compare( v.xyz, 0.001f ) && other.st.Compare( v.st, 0.0001f ) && other.normal * v.normal > 0.999f ) {
			return i;
		}
	}
	const int num = part->verts.Append( v );
	hash.Add( key, num );
	return num;
}

/*
====================
idPropPiece::GetBounds
====================
*/
idBounds idPropPiece::GetBounds( void ) const {
	idBounds bounds;

	bounds.Clear();
	for ( int i = 0; i < parts.Num(); i++ ) {
		for ( int j = 0; j < parts[i]->verts.Num(); j++ ) {
			bounds.AddPoint( parts[i]->verts[j].xyz );
		}
	}
	if ( bits.Num() > 0 ) {
		bounds.AddBounds( bits.GetBounds().Expand( 4.0f ) );
	}
	return bounds;
}

/*
====================
idPropPiece::FillModel
====================
*/
void idPropPiece::FillModel( idRenderModel *model ) const {
	modelSurface_t surface;

	model->InitEmpty( PROP_PIECE_MODEL );
	for ( int i = 0; i < parts.Num(); i++ ) {
		const piecePart_t *part = parts[i];
		srfTriangles_t *tris = model->AllocSurfaceTriangles( part->verts.Num(), part->indexes.Num() );
		memcpy( tris->verts, part->verts.Ptr(), part->verts.Num() * sizeof( idDrawVert ) );
		for ( int j = 0; j < part->indexes.Num(); j++ ) {
			tris->indexes[j] = part->indexes[j];
		}
		tris->numVerts = part->verts.Num();
		tris->numIndexes = part->indexes.Num();
		tris->generateNormals = false;

		memset( &surface, 0, sizeof( surface ) );
		surface.shader = part->material;
		surface.id = i;
		surface.geometry = tris;
		model->AddSurface( surface );
	}
	model->FinishSurfaces();

	// Added afterwards, because bits know all about themselves already, and there are hundreds of them in every frame while they fly
	if ( bits.Num() > 0 ) {
		int numVerts = 0;
		int numIndexes = 0;
		bits.CountTriangles( numVerts, numIndexes, true );
		srfTriangles_t *tris = model->AllocSurfaceTriangles( numVerts, numIndexes );
		bits.AddTriangles( tris, PackColor( colorWhite ), true );
		tris->tangentsCalculated = true;
		SIMDProcessor->MinMax( tris->bounds[0], tris->bounds[1], tris->verts, tris->numVerts );

		memset( &surface, 0, sizeof( surface ) );
		surface.shader = bitMaterial;
		surface.id = parts.Num();
		surface.geometry = tris;
		model->AddSurface( surface );
	}
}

/*
====================
idPropPiece::Save
====================
*/
void idPropPiece::Save( idSaveGame *savefile ) const {
	savefile->WriteInt( parts.Num() );
	for ( int i = 0; i < parts.Num(); i++ ) {
		const piecePart_t *part = parts[i];
		savefile->WriteMaterial( part->material );
		savefile->WriteInt( part->verts.Num() );
		for ( int j = 0; j < part->verts.Num(); j++ ) {
			savefile->WriteVec3( part->verts[j].xyz );
			savefile->WriteVec2( part->verts[j].st );
			savefile->WriteVec3( part->verts[j].normal );
		}
		savefile->WriteInt( part->indexes.Num() );
		for ( int j = 0; j < part->indexes.Num(); j++ ) {
			savefile->WriteInt( part->indexes[j] );
		}
	}
	savefile->WriteMaterial( bitMaterial );
	savefile->WriteInt( random.GetSeed() );
	bits.Save( savefile );
}

/*
====================
idPropPiece::Restore
====================
*/
void idPropPiece::Restore( idRestoreGame *savefile ) {
	int num;

	savefile->ReadInt( num );
	for ( int i = 0; i < num; i++ ) {
		piecePart_t *part = new piecePart_t;
		int numVerts, numIndexes;

		parts.Append( part );
		savefile->ReadMaterial( part->material );
		savefile->ReadInt( numVerts );
		part->verts.SetNum( numVerts );
		for ( int j = 0; j < numVerts; j++ ) {
			part->verts[j].Clear();
			savefile->ReadVec3( part->verts[j].xyz );
			savefile->ReadVec2( part->verts[j].st );
			savefile->ReadVec3( part->verts[j].normal );
		}
		savefile->ReadInt( numIndexes );
		part->indexes.SetNum( numIndexes );
		for ( int j = 0; j < numIndexes; j++ ) {
			savefile->ReadInt( part->indexes[j] );
			if ( part->indexes[j] < 0 || part->indexes[j] >= numVerts ) {
				savefile->Error( "idPropPiece::Restore: index out of range" );
			}
		}
	}
	savefile->ReadMaterial( bitMaterial );
	savefile->ReadInt( num );
	random.SetSeed( num );
	bits.Restore( savefile );
}

/*
===============================================================================

	idDebris as a piece

===============================================================================
*/

/*
====================
idDebris::SetPiece

	Takes over the piece.
====================
*/
void idDebris::SetPiece( idPropPiece *newPiece ) {
	piece = newPiece;
	pieceChanged = true;
	renderEntity.hModel = renderModelManager->AllocModel();
	piece->FillModel( renderEntity.hModel );
	renderEntity.bounds = piece->GetBounds();
	if ( piece->HasBits() ) {
		renderEntity.callback = idDebris::PieceCallback;
		renderEntity.noShadow = true;		// a shadow for each of a thousand splinters would cost more than all the rest
		renderEntity.noSelfShadow = true;
	}
}

/*
====================
idDebris::LaunchPiece

	Launch() for a piece: nothing about it comes from a def, and it stays where it comes to rest.
	Bits are in the space of the level and move themselves.
====================
*/
void idDebris::LaunchPiece( idPropPiece *newPiece, const idVec3 &origin, const idMat3 &axis, const idVec3 &velocity, const idVec3 &spin, const float mass, const float bounce, const idSoundShader *bounceSound ) {
	SetPiece( newPiece );
	fl.takedamage = false;
	if ( piece->HasBits() ) {
		BecomeActive( TH_THINK );
	} else if ( mass > 0.0f ) {
		sndBounce = bounceSound;
		physicsObj.SetSelf( this );
		physicsObj.SetClipBox( PieceClipBounds( renderEntity.bounds ), 1.0f );
		physicsObj.SetMass( mass );
		physicsObj.SetFriction( 0.4f, 0.6f, 0.4f );
		physicsObj.SetBouncyness( bounce );
		physicsObj.SetGravity( gameLocal.GetGravity() );
		physicsObj.SetContents( 0 );		// nobody trips over it, and it can't block a way
		physicsObj.SetClipMask( MASK_SOLID | CONTENTS_MOVEABLECLIP );
		physicsObj.SetOrigin( origin );
		physicsObj.SetAxis( axis );
		physicsObj.SetLinearVelocity( velocity );
		physicsObj.SetAngularVelocity( spin );
		SetPhysics( &physicsObj );
	}
	UpdateVisuals();
}

/*
====================
idDebris::PieceClipBounds

	The solver has trouble with anything as thin as cardboard. The other way the box is a little smaller than the piece, or
	nothing that broke out of a prop would have room between the floor and the props beside it.
====================
*/
idBounds idDebris::PieceClipBounds( const idBounds &bounds ) {
	idBounds clip = bounds;
	for ( int i = 0; i < 3; i++ ) {
		const float spare = 0.1f * ( clip[1][i] - clip[0][i] );
		clip[0][i] += spare;
		clip[1][i] -= spare;
		const float missing = 1.0f - ( clip[1][i] - clip[0][i] );
		if ( missing > 0.0f ) {
			clip[0][i] -= 0.5f * missing;
			clip[1][i] += 0.5f * missing;
		}
	}
	return clip;
}

/*
====================
idDebris::ThinkPiece
====================
*/
void idDebris::ThinkPiece( void ) {
	if ( !piece->HasBits() || !( thinkFlags & TH_THINK ) ) {
		return;
	}
	piece->bits.Think( this, piece->random );
	if ( !piece->bits.IsMoving() ) {
		BecomeInactive( TH_THINK );
	}
	pieceChanged = true;
	renderEntity.bounds = piece->GetBounds();
	renderEntity.forceUpdate = true;		// they move while the entity stays where it is
	UpdateVisuals();
}

/*
====================
idDebris::PieceCallback
====================
*/
bool idDebris::PieceCallback( renderEntity_s *renderEntity, const renderView_s *renderView ) {
	const idDebris *debris = static_cast<const idDebris *>( gameLocal.entities[renderEntity->entityNum] );
	if ( debris == NULL ) {
		gameLocal.Error( "idDebris::PieceCallback: callback with NULL game entity" );
	}
	// a trace asks without a view, and has to leave the model alone
	if ( !renderView || !debris->pieceChanged ) {
		return false;
	}
	debris->pieceChanged = false;
	debris->piece->FillModel( renderEntity->hModel );
	return true;
}

/*
====================
idDebris::FreePiece
====================
*/
void idDebris::FreePiece( void ) {
	if ( piece ) {
		FreeModelDef();		// before its model goes
		renderModelManager->FreeModel( renderEntity.hModel );
		renderEntity.hModel = NULL;
		delete piece;
		piece = NULL;
	}
}

/*
====================
idDebris::SavePiece
====================
*/
void idDebris::SavePiece( idSaveGame *savefile ) const {
	if ( piece ) {
		idSaveBlock block( savefile, "propPiece" );
		piece->Save( savefile );
	}
}

/*
====================
idDebris::RestorePiece
====================
*/
void idDebris::RestorePiece( idRestoreGame *savefile ) {
	idRestoreBlock block( savefile, "propPiece" );
	if ( block.Found() ) {
		idPropPiece *saved = new idPropPiece;
		saved->Restore( savefile );
		FreeModelDef();		// it was made with the model of the savegame, which only has a name
		SetPiece( saved );
		UpdateVisuals();
	}
}
