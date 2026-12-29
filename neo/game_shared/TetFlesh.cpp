/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "renderer/RenderWorld.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "Actor.h"
#include "Tear.h"
#include "TetFlesh.h"
#include "GoreLevel.h"

extern idCVar g_tearStretch;
extern idCVar g_tearWobble;

static const float	FLESH_STIFFNESS		= 1.0e4f;	// it sags a little under its own weight
static const float	FLESH_VOLUME		= 8.0f;
static const float	FLESH_DAMPING		= 5.0f;
static const float	STRETCH_ALONG		= 1.5f;		// how much longer it can get before it tears
static const float	STRETCH_ACROSS		= 0.8f;
static const float	RIP_TIE				= 0.004f;	// how hard the wound holds on while a piece is torn off, for all of its grains:
static const float	RIP_TIE_HINGE		= 0.5f;		// hardly at all on one side, hard on the other. It peels off and is drawn out
static const float	SPLAT_SPEED			= 90.0f;	// units/s that the level has to take off a piece for it to be heard
static const float	SKIN_RADIUS			= 0.5f;
static const float	RESTING_MOVE		= 0.03f;	// units a node next to a wall may want to move in a frame and still rest

CLASS_DECLARATION( idTornFlesh, idTetFlesh )
END_CLASS

/*
====================
idTetFlesh::idTetFlesh
====================
*/
idTetFlesh::idTetFlesh( void ) {
	memset( &tetra, 0, sizeof( tetra ) );
	for ( int i = 0; i < MAX_TETRA_NODES; i++ ) {
		nodeHomes[i].Zero();
	}
	for ( int i = 0; i < MAX_TETRA_TETS; i++ ) {
		turns[i].Identity();
	}
}

/*
====================
idTetFlesh::Save
====================
*/
void idTetFlesh::Save( idSaveGame *savefile ) const {
	savefile->Write( strands, sizeof( strands ) );
	savefile->Write( &flesh, sizeof( flesh ) );
}

/*
====================
idTetFlesh::Restore

	idTornFlesh::Restore came before this one and left the model to us
====================
*/
void idTetFlesh::Restore( idRestoreGame *savefile ) {
	savefile->Read( strands, sizeof( strands ) );
	savefile->Read( &flesh, sizeof( flesh ) );

	// the savegame has the name of the monster's model: cut the piece out of it again
	softBody_t unused;
	idRenderModel *model = tearManager.TearAgain( renderEntity.hModel, spawnArgs, unused, &tetra );
	if ( !model || tetra.numTets != flesh.numTets || tetra.numNodes != flesh.numSources ) {
		if ( model ) {
			idTearManager::Carver()->Free( model );
		}
		FreeModelDef();
		renderEntity.hModel = NULL;
		PostEventMS( &EV_Remove, 0 );
		return;
	}
	soft.size = tetra.size;
	hangCell = Min( hangCell, tetra.numGrains - 1 );
	SetPiece( model, tetra.NumJoints() );
	Pose( vec3_origin );
	if ( modelDefHandle != -1 ) {
		gameRenderWorld->UpdateEntityDef( modelDefHandle, &renderEntity );
	}
	// what it lies on is not known to be there yet
	stillFrames = 0;
	tearManager.AddFlesh( this );
	BecomeActive( TH_THINK );
}

/*
====================
idTetFlesh::CreateTetra
====================
*/
idTetFlesh *idTetFlesh::CreateTetra( idAnimatedEntity *body, idRenderModel *model, const tetraFlesh_t &tetra, const carveHole_t &hole,
		const idList<carveOp_t> &ops, jointHandle_t joint, const idVec3 &dir, bool off, float force, bool burst, int kind ) {
	idTetFlesh *piece = static_cast<idTetFlesh *>( SpawnPiece( idTetFlesh::Type, body, model, hole, ops, joint, dir ) );
	if ( !piece ) {
		return NULL;
	}
	piece->spawnArgs.SetBool( "tear_tetra", true );
	piece->tetra = tetra;
	piece->soft.size = tetra.size;
	piece->SetPiece( model, tetra.NumJoints() );
	if ( !piece->Hinge() ) {
		piece->PostEventMS( &EV_Remove, 0 );
		return NULL;
	}

	idSoftTets &flesh = piece->flesh;
	for ( int i = 0; i < tetra.numNodes; i++ ) {
		flesh.AddNode( tetra.nodes[i].rest );
	}
	for ( int i = 0; i < tetra.numTets; i++ ) {
		const short *n = tetra.tets[i];
		if ( flesh.AddTet( n[0], n[1], n[2], n[3], tetra.grain[i] ) != i ) {
			piece->PostEventMS( &EV_Remove, 0 );
			return NULL;
		}
	}
	softMaterial_t material;
	material.stiffness = FLESH_STIFFNESS / Max( g_tearWobble.GetFloat(), 0.1f );
	material.volume = FLESH_VOLUME;
	material.damping = FLESH_DAMPING;
	material.drag = 1.2f;
	material.fibre = tetra.axis[1];
	// the pellets of a shotgun cut it into strips already
	material.limitAlong = 1.0f + STRETCH_ALONG * ( g_tearStretch.GetFloat() * GoreLevel().stretch );
	material.limitAcross = 1.0f + STRETCH_ACROSS * ( g_tearStretch.GetFloat() * GoreLevel().stretch ) * ( ( kind == WOUND_SHOTGUN ) ? 0.5f : 1.0f );
	flesh.Finish( material, gameLocal.random.RandomInt( 30000 ) );
	for ( int i = 0; i < tetra.numNodes; i++ ) {
		flesh.nodes[i].pos = piece->nodeHomes[i];
		flesh.nodes[i].start = piece->nodeHomes[i];
	}
	flesh.numTies = tetra.numGrains;
	const renderEntity_t *re = body->GetRenderEntity();
	const idVec3 hinge = piece->localHinge * re->joints[piece->joint].ToMat3() * re->axis;
	const idVec3 middle = piece->SkinHome();
	for ( int g = 0; g < tetra.numGrains; g++ ) {
		softTie_t &tie = flesh.ties[g];
		tie.tet = tetra.strandTet[g];
		for ( int k = 0; k < 4; k++ ) {
			tie.weight[k] = tetra.strandWeight[g][k];
		}
		const float side = idMath::ClampFloat( 0.0f, 1.0f, ( piece->StrandEnd( g, true ) - middle ) * hinge / Max( tetra.size, 0.5f ) );
		tie.strength = ( RIP_TIE + RIP_TIE_HINGE * Square( side ) * ( 0.3f + 0.7f * gameLocal.random.RandomFloat() ) ) / tetra.numGrains;
		tie.holds = false;
		piece->strands[g].holds = 1;
		piece->strands[g].snapTime = gameLocal.time + 100000000;
		piece->strands[g].reach = tetra.size * 4.0f;
	}
	piece->Pose( -dir );
	piece->BecomeActive( TH_THINK );
	tearManager.AddFlesh( piece );
	if ( off ) {
		piece->Rip( dir, force, burst );
		// where the wound holds on hard it lets go late, or a blast would take the piece away before it stretches
		for ( int g = 0; g < tetra.numGrains; g++ ) {
			if ( flesh.ties[g].strength * tetra.numGrains > RIP_TIE_HINGE * 0.1f ) {
				piece->strands[g].reach = tetra.size * ( 2.5f + 2.5f * gameLocal.random.RandomFloat() ) * ( g_tearStretch.GetFloat() * GoreLevel().stretch );
				if ( burst ) {
					piece->strands[g].snapTime += 100 + gameLocal.random.RandomInt( 250 );
				}
			}
		}
	}
	return piece;
}

/*
====================
idTetFlesh::Homes
====================
*/
bool idTetFlesh::Homes( idVec3 &out ) {
	const renderEntity_t *re = BodyPose();
	if ( !re ) {
		return false;
	}
	const idVec3 before = nodeHomes[0];
	for ( int i = 0; i < tetra.numNodes; i++ ) {
		if ( !SkinCorner( tetra.nodes[i], re, nodeHomes[i] ) ) {
			return false;
		}
	}
	out = localOut * re->joints[joint].ToMat3() * re->axis;
	// false after the body was teleported
	return before == vec3_origin || ( nodeHomes[0] - before ).LengthSqr() < Square( 80.0f );
}

/*
====================
idTetFlesh::StrandEnd
====================
*/
idVec3 idTetFlesh::StrandEnd( int s, bool home ) const {
	const softTie_t &tie = flesh.ties[s];
	if ( !home ) {
		return flesh.Point( tie.tet, tie.weight );
	}
	idVec3 end( 0.0f, 0.0f, 0.0f );
	for ( int k = 0; k < 4; k++ ) {
		end += nodeHomes[tetra.tets[tie.tet][k]] * tie.weight[k];
	}
	return end;
}

/*
====================
idTetFlesh::SkinHome
====================
*/
idVec3 idTetFlesh::SkinHome( void ) const {
	idVec3 middle( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < tetra.numNodes; i++ ) {
		middle += nodeHomes[i];
	}
	return middle / tetra.numNodes;
}

/*
====================
idTetFlesh::Shift
====================
*/
void idTetFlesh::Shift( const idVec3 &move ) {
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		flesh.nodes[i].pos += move;
	}
}

/*
====================
idTetFlesh::Push
====================
*/
void idTetFlesh::Push( const idVec3 &speed ) {
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		flesh.nodes[i].vel += speed;
	}
}

/*
====================
idTetFlesh::Kick

	Every grain goes in a direction of its own, that is what pulls them apart
====================
*/
void idTetFlesh::Kick( const idVec3 &speed, float stray ) {
	idVec3 kicks[MAX_TETRA_GRAINS];
	bool done[MAX_SOFT_NODES];
	for ( int g = 0; g < tetra.numGrains; g++ ) {
		kicks[g].Set( gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat(), gameLocal.random.CRandomFloat() );
	}
	memset( done, 0, sizeof( done ) );
	for ( int i = 0; i < flesh.numTets; i++ ) {
		for ( int k = 0; k < 4; k++ ) {
			const int n = flesh.tets[i].node[k];
			if ( !done[n] ) {
				flesh.nodes[n].vel += kicks[flesh.tets[i].grain] * stray + speed;
				done[n] = true;
			}
		}
	}
}

/*
====================
idTetFlesh::Throw
====================
*/
void idTetFlesh::Throw( const idVec3 &push, const idVec3 &lead, float stray ) {
	const idVec3 center = Center();
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		const float first = ( flesh.nodes[i].pos - center ) * lead / Max( soft.size, 1.0f );
		flesh.nodes[i].vel += push * ( 1.0f + 0.7f * idMath::ClampFloat( -1.0f, 1.0f, first ) );
	}
	Kick( vec3_origin, stray );
}

/*
====================
idTetFlesh::Shatter
====================
*/
void idTetFlesh::Shatter( float share ) {
	flesh.Shatter( 1.0f - share, gameLocal.random );
}

/*
====================
idTetFlesh::HangInWound

	Loose flesh is held at the hinge, and sags further out of the wound on the other side
	the longer it hangs there
====================
*/
void idTetFlesh::HangInWound( const idVec3 &out, const float deltaTime ) {
	const renderEntity_t *re = body.GetEntity()->GetRenderEntity();
	const idVec3 hinge = localHinge * re->joints[joint].ToMat3() * re->axis;
	const idVec3 middle = SkinHome();
	const float open = idMath::ClampFloat( 0.0f, 1.0f, ( gameLocal.time - startTime ) * 0.0006f );
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		softNode_t &node = flesh.nodes[i];
		const idVec3 &home = nodeHomes[node.source];
		const float away = 0.5f - 0.5f * idMath::ClampFloat( -1.0f, 1.0f, ( home - middle ) * hinge / Max( soft.size, 0.5f ) );
		const float hold = Max( 0.9f * Square( 1.0f - away ) * ( 1.0f - away * 0.5f ), 0.1f * ( 1.0f - open ) );
		idVec3 move = ( home + out * ( soft.size * ( 0.1f + away * ( 0.3f + open ) ) ) - node.pos ) * hold;
		// not back into the body
		const float depth = ( node.pos + move - home ) * out;
		if ( depth < 0.0f ) {
			move -= out * depth;
		}
		node.pos += move;
		node.vel += ( move / deltaTime - node.vel ) * hold;
	}
}

/*
====================
idTetFlesh::SetTies

	The strands: they hold each grain back while the piece is torn off, and snap one after
	the other. The last one of a piece that dangles bends but doesn't stretch
====================
*/
void idTetFlesh::SetTies( void ) {
	for ( int g = 0; g < tetra.numGrains; g++ ) {
		softTie_t &tie = flesh.ties[g];
		tie.holds = false;
		if ( !strands[g].holds ) {
			continue;
		}
		if ( state == FLESH_RIPPING ) {
			tie.target = StrandEnd( g, true );
			tie.slack = 0.0f;
			if ( gameLocal.time >= strands[g].snapTime || ( tie.target - StrandEnd( g, false ) ).LengthSqr() > Square( strands[g].reach ) ) {
				Snap( g );
				continue;
			}
			tie.holds = true;
		} else if ( state == FLESH_DANGLING && g == hangCell ) {
			tie.target = hook;
			tie.strength = 0.6f;
			tie.slack = HangLength();
			tie.holds = true;
		}
	}
	if ( state == FLESH_RIPPING && !Holding() ) {
		state = FLESH_FREE;
		startTime = gameLocal.time;
	}
}

/*
====================
idTetFlesh::StopAtWalls

	Returns true when it hit something hard enough to be heard
====================
*/
bool idTetFlesh::StopAtWalls( const float deltaTime ) {
	idBounds all;
	all.Clear();
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		all.AddPoint( flesh.nodes[i].start );
		all.AddPoint( flesh.nodes[i].pos );
	}
	// most of its way it flies through the air: one test for all of it
	trace_t trace;
	const idVec3 center = all.GetCenter();
	gameLocal.clip.TraceBounds( trace, center, center, all.Expand( SKIN_RADIUS * 2.0f ).Translate( -center ), CONTENTS_SOLID, this );
	if ( trace.fraction >= 1.0f ) {
		return false;
	}
	bool landed = false;
	// a node that got caught behind something goes back to the others
	for ( int i = 0; i < flesh.numTets; i++ ) {
		const softTet_t &tet = flesh.tets[i];
		const idVec3 middle = ( flesh.nodes[tet.node[0]].pos + flesh.nodes[tet.node[1]].pos + flesh.nodes[tet.node[2]].pos + flesh.nodes[tet.node[3]].pos ) * 0.25f;
		for ( int k = 0; k < 4; k++ ) {
			softNode_t &node = flesh.nodes[tet.node[k]];
			if ( ( node.pos - middle ).LengthSqr() > Square( soft.size * 3.0f ) ) {
				node.start = node.pos = middle;
				node.vel.Zero();
			}
		}
	}
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		softNode_t &node = flesh.nodes[i];
		if ( ( node.pos - node.start ).LengthSqr() < Square( RESTING_MOVE ) ) {
			// it lies on something. Staying where it is needs no test, and most of the nodes do
			node.pos = node.start;
			node.vel.Zero();
			continue;
		}
		const idVec3 wanted = node.pos;
		Collide( node.start, node.pos );
		if ( node.pos == wanted ) {
			continue;
		}
		landed |= ( node.pos - wanted ).LengthSqr() > Square( SPLAT_SPEED * deltaTime );
		node.vel = ( node.pos - node.start ) / deltaTime;
	}
	return landed;
}

/*
====================
idTetFlesh::Simulate
====================
*/
void idTetFlesh::Simulate( const idVec3 &out ) {
	const float deltaTime = MS2SEC( idMath::ClampInt( 4, 34, gameLocal.time - gameLocal.previousTime ) );
	const int age = gameLocal.time - startTime;

	if ( state == FLESH_LOOSE ) {
		HangInWound( out, deltaTime );
	}
	SetTies();
	// nothing pulls hard at a piece that hangs, flies or lies there: half the work will do
	flesh.Step( deltaTime, gameLocal.GetGravity(), state != FLESH_RIPPING );
	if ( state == FLESH_DANGLING && hangSkin ) {
		for ( int i = 0; i < flesh.numNodes; i++ ) {
			const float depth = ( flesh.nodes[i].pos - hook ) * out;
			if ( depth < 0.0f ) {
				flesh.nodes[i].pos -= out * depth;
			}
		}
	}
	if ( state == FLESH_RIPPING ) {
		// what hangs on one side swings around it, but not back into the body
		for ( int i = 0; i < flesh.numNodes; i++ ) {
			softNode_t &node = flesh.nodes[i];
			const float depth = ( node.pos - nodeHomes[node.source] ) * out;
			if ( depth < 0.0f ) {
				node.pos -= out * depth;
				node.vel -= out * Min( node.vel * out, 0.0f );
			}
		}
	}
	if ( state != FLESH_LOOSE && StopAtWalls( deltaTime ) ) {
		Splat();
	}
	float fastest = 0.0f;
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		fastest = Max( fastest, ( flesh.nodes[i].pos - flesh.nodes[i].start ).LengthSqr() );
	}
	CountStill( fastest, age );
}

/*
====================
idTetFlesh::FindTurns
====================
*/
void idTetFlesh::FindTurns( void ) {
	for ( int i = 0; i < flesh.numTets; i++ ) {
		idVec3 axes[3];
		flesh.Gradient( i, axes );
		SquareAxes( axes, 1.0f );
		turns[i] = idMat3( axes[0], axes[1], axes[2] );
	}
}

/*
====================
idTetFlesh::Pose

	Every joint is a node as one grain sees it. As long as nothing tore there, all the
	grains around a node share it, and no gap shows between them. A grain that lost a node
	to its neighbour goes on as if the flesh there still moved along with it
====================
*/
void idTetFlesh::Pose( const idVec3 &out ) {
	const idVec3 center = Center();
	idMat3 nodeTurns[MAX_SOFT_NODES];
	idBounds bounds;

	FindTurns();
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		nodeTurns[i].Zero();
	}
	for ( int i = 0; i < flesh.numTets; i++ ) {
		for ( int k = 0; k < 4; k++ ) {
			nodeTurns[flesh.tets[i].node[k]] += turns[i];
		}
	}
	for ( int i = 0; i < flesh.numNodes; i++ ) {
		idMat3 &turn = nodeTurns[i];
		if ( turn[0].Normalize() < 0.1f || turn[1].Normalize() < 0.1f || turn[2].Normalize() < 0.1f ) {
			turn.Identity();
		} else {
			turn.OrthoNormalizeSelf();
		}
	}
	bounds.Clear();
	bounds.AddPoint( vec3_origin );
	for ( int i = 0; i < tetra.numJoints; i++ ) {
		const tetraJoint_t &joint = tetra.joints[i];
		const softTet_t &tet = flesh.tets[joint.tet];
		idVec3 pos;
		idMat3 turn;
		if ( joint.corner >= 0 || flesh.IsWhole( joint.node ) ) {
			const int node = ( joint.corner >= 0 ) ? tet.node[joint.corner] : joint.node;
			pos = flesh.nodes[node].pos;
			turn = nodeTurns[node];
		} else {
			idVec3 rest( 0.0f, 0.0f, 0.0f ), now( 0.0f, 0.0f, 0.0f );
			for ( int k = 0; k < 4; k++ ) {
				rest += tetra.nodes[tetra.tets[joint.tet][k]].rest * 0.25f;
				now += flesh.nodes[tet.node[k]].pos * 0.25f;
			}
			turn = turns[joint.tet];
			pos = now + ( tetra.nodes[joint.node].rest - rest ) * turn;
		}
		joints[i].SetRotation( turn );
		joints[i].SetTranslation( pos - center );
		bounds.AddPoint( pos - center );
	}
	for ( int g = 0; g < tetra.numGrains; g++ ) {
		PoseStrand( g, out, center, joints + tetra.numJoints + g * SOFT_STRAND_JOINTS, bounds );
	}
	renderEntity.bounds = bounds.Expand( Max( soft.size * 0.6f, 1.0f ) );
	GetPhysics()->SetOrigin( center );
	GetPhysics()->SetAxis( mat3_identity );
	UpdateVisuals();
}
