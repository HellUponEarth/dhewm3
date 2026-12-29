/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/math/Vector.h"
#include "idlib/math/Random.h"
#include "SoftTets.h"

static const float	SMALL_STEP			= 0.0042f;	// four of them in a frame of 60
static const float	COARSE_STEP			= 0.0084f;
static const int	MAX_SMALL_STEPS		= 8;
static const float	MAX_NODE_SPEED		= 700.0f;
static const float	TEAR_RUNS_ON		= 0.8f;		// what a tear leaves of the strength next to it

// the nodes of the face opposite of each node
static const int	faceNodes[4][3] = { { 1, 2, 3 }, { 0, 2, 3 }, { 0, 1, 3 }, { 0, 1, 2 } };

/*
====================
idSoftTets::idSoftTets
====================
*/
idSoftTets::idSoftTets( void ) {
	Clear();
}

/*
====================
idSoftTets::Clear
====================
*/
void idSoftTets::Clear( void ) {
	memset( (void *)this, 0, sizeof( *this ) );
}

/*
====================
idSoftTets::AddNode
====================
*/
int idSoftTets::AddNode( const idVec3 &rest ) {
	if ( numNodes >= MAX_SOFT_NODES ) {
		return -1;
	}
	softNode_t &node = nodes[numNodes];
	memset( (void *)&node, 0, sizeof( node ) );
	node.pos = rest;
	node.start = rest;
	node.source = numNodes;
	return numNodes++;
}

/*
====================
idSoftTets::AddTet
====================
*/
int idSoftTets::AddTet( const int a, const int b, const int c, const int d, const int grain ) {
	if ( numTets >= MAX_SOFT_TETS ) {
		return -1;
	}
	softTet_t &tet = tets[numTets];
	memset( (void *)&tet, 0, sizeof( tet ) );
	tet.node[0] = a;
	tet.node[1] = b;
	tet.node[2] = c;
	tet.node[3] = d;
	tet.grain = grain;
	const idVec3 e1 = nodes[b].pos - nodes[a].pos;
	const idVec3 e2 = nodes[c].pos - nodes[a].pos;
	const idVec3 e3 = nodes[d].pos - nodes[a].pos;
	const float det = e1 * e2.Cross( e3 );
	if ( idMath::Fabs( det ) < 1e-5f ) {
		return -1;
	}
	// works for both windings: the gradients come out right and the determinant of the shape is 1 at rest
	tet.volume = idMath::Fabs( det ) / 6.0f;
	tet.shape[1] = e2.Cross( e3 ) / det;
	tet.shape[2] = e3.Cross( e1 ) / det;
	tet.shape[3] = e1.Cross( e2 ) / det;
	tet.shape[0] = -( tet.shape[1] + tet.shape[2] + tet.shape[3] );
	return numTets++;
}

/*
====================
idSoftTets::Finish
====================
*/
void idSoftTets::Finish( const softMaterial_t &fromMaterial, const int seed ) {
	idRandom random( seed );
	material = fromMaterial;
	numSources = numNodes;
	for ( int i = 0; i < MAX_SOFT_NODES; i++ ) {
		copies[i] = ( i < numNodes ) ? 1 : 0;
	}
	for ( int i = 0; i < numTets; i++ ) {
		for ( int f = 0; f < 4; f++ ) {
			tets[i].next[f] = -1;
			tets[i].limit[f] = 0.0f;
		}
	}
	for ( int i = 0; i < numTets; i++ ) {
		for ( int j = i + 1; j < numTets; j++ ) {
			// two tetrahedra with three nodes in common share a face
			int lonely[2] = { 0, 0 };
			int shared = 0;
			for ( int k = 0; k < 4; k++ ) {
				bool here = false, there = false;
				for ( int l = 0; l < 4; l++ ) {
					here |= ( tets[i].node[k] == tets[j].node[l] );
					there |= ( tets[j].node[k] == tets[i].node[l] );
				}
				shared += here ? 1 : 0;
				lonely[0] = here ? lonely[0] : k;
				lonely[1] = there ? lonely[1] : k;
			}
			if ( shared != 3 ) {
				continue;
			}
			tets[i].next[lonely[0]] = j;
			tets[j].next[lonely[1]] = i;
			if ( tets[i].grain != tets[j].grain ) {
				idVec3 normal = tets[i].shape[lonely[0]];
				normal.Normalize();
				const float along = Square( normal * material.fibre );
				const float limit = 1.0f + ( ( material.limitAlong - 1.0f ) * along + ( material.limitAcross - 1.0f ) * ( 1.0f - along ) ) * ( 0.7f + 0.6f * random.RandomFloat() );
				tets[i].limit[lonely[0]] = limit;
				tets[j].limit[lonely[1]] = limit;
			}
		}
	}
	Weigh();
}

/*
====================
idSoftTets::Weigh
====================
*/
void idSoftTets::Weigh( void ) {
	for ( int i = 0; i < numNodes; i++ ) {
		nodes[i].mass = 0.0f;
	}
	for ( int i = 0; i < numTets; i++ ) {
		for ( int j = 0; j < 4; j++ ) {
			nodes[tets[i].node[j]].mass += 0.25f * tets[i].volume;
		}
	}
}

/*
====================
idSoftTets::Gradient
====================
*/
void idSoftTets::Gradient( const int tet, idVec3 columns[3] ) const {
	const softTet_t &t = tets[tet];
	for ( int k = 0; k < 3; k++ ) {
		columns[k].Zero();
		for ( int j = 0; j < 4; j++ ) {
			columns[k] += nodes[t.node[j]].pos * t.shape[j][k];
		}
	}
}

/*
====================
idSoftTets::Point
====================
*/
idVec3 idSoftTets::Point( const int tet, const float weight[4] ) const {
	const softTet_t &t = tets[tet];
	return nodes[t.node[0]].pos * weight[0] + nodes[t.node[1]].pos * weight[1] + nodes[t.node[2]].pos * weight[2] + nodes[t.node[3]].pos * weight[3];
}

/*
====================
idSoftTets::Center
====================
*/
idVec3 idSoftTets::Center( void ) const {
	idVec3 center( 0.0f, 0.0f, 0.0f );
	float mass = 0.0f;
	for ( int i = 0; i < numNodes; i++ ) {
		center += nodes[i].pos * nodes[i].mass;
		mass += nodes[i].mass;
	}
	return ( mass > 0.0f ) ? center / mass : center;
}

/*
====================
idSoftTets::Solve

	Two rules for each tetrahedron: it doesn't want to be longer, and it wants to keep
	its volume. The second one asks for a little more than the volume, which balances
	the first at rest. Both are solved together: one after the other, the two big pushes
	never cancel completely, and a body that lies still would start to turn by itself.
	give = how much a rule gives way, 0 = not at all
====================
*/
void idSoftTets::Solve( const softTet_t &tet, const float stretchGive, const float squashGive ) {
	softNode_t *n[4];
	idVec3 f[3], longer[4], bigger[4];
	float invMass[4];

	for ( int j = 0; j < 4; j++ ) {
		n[j] = &nodes[tet.node[j]];
		invMass[j] = 1.0f / n[j]->mass;
	}
	for ( int k = 0; k < 3; k++ ) {
		f[k] = n[0]->pos * tet.shape[0][k] + n[1]->pos * tet.shape[1][k] + n[2]->pos * tet.shape[2][k] + n[3]->pos * tet.shape[3][k];
	}
	const float length = idMath::Sqrt( f[0].LengthSqr() + f[1].LengthSqr() + f[2].LengthSqr() );
	const float invLength = 1.0f / Max( length, 1e-4f );
	const idVec3 side[3] = { f[1].Cross( f[2] ), f[2].Cross( f[0] ), f[0].Cross( f[1] ) };
	const float tooBig = f[0] * side[0] - 1.0f - 1.0f / material.volume;

	float a = stretchGive / tet.volume, b = 0.0f, c = squashGive / tet.volume;
	for ( int j = 0; j < 4; j++ ) {
		const idVec3 &shape = tet.shape[j];
		longer[j] = ( f[0] * shape.x + f[1] * shape.y + f[2] * shape.z ) * invLength;
		bigger[j] = side[0] * shape.x + side[1] * shape.y + side[2] * shape.z;
		a += invMass[j] * longer[j].LengthSqr();
		b += invMass[j] * ( longer[j] * bigger[j] );
		c += invMass[j] * bigger[j].LengthSqr();
	}
	const float det = a * c - b * b;
	if ( det <= 1e-12f * a * c ) {
		return;
	}
	const float pushLonger = ( b * tooBig - c * length ) / det;
	const float pushBigger = ( b * length - a * tooBig ) / det;
	for ( int j = 0; j < 4; j++ ) {
		n[j]->pos += ( longer[j] * pushLonger + bigger[j] * pushBigger ) * invMass[j];
	}
}

/*
====================
idSoftTets::Damp

	Takes the speed out of the edges that get longer or shorter. Falling and turning
	stay as they are
====================
*/
void idSoftTets::Damp( const float amount ) {
	static const int edges[6][2] = { { 0, 1 }, { 0, 2 }, { 0, 3 }, { 1, 2 }, { 1, 3 }, { 2, 3 } };
	for ( int i = 0; i < numTets; i++ ) {
		for ( int e = 0; e < 6; e++ ) {
			softNode_t &a = nodes[tets[i].node[edges[e][0]]];
			softNode_t &b = nodes[tets[i].node[edges[e][1]]];
			const idVec3 dir = b.pos - a.pos;
			const float lengthSqr = dir.LengthSqr();
			if ( lengthSqr < 1e-6f ) {
				continue;
			}
			const idVec3 change = dir * ( ( ( b.vel - a.vel ) * dir ) * amount / ( lengthSqr * ( a.mass + b.mass ) ) );
			a.vel += change * b.mass;
			b.vel -= change * a.mass;
		}
	}
}

/*
====================
idSoftTets::Step
====================
*/
bool idSoftTets::Step( const float deltaTime, const idVec3 &gravity, const bool coarse ) {
	if ( numTets == 0 || deltaTime <= 0.0f ) {
		return false;
	}
	const int steps = idMath::ClampInt( 1, MAX_SMALL_STEPS, (int)( deltaTime / ( coarse ? COARSE_STEP : SMALL_STEP ) + 0.99f ) );
	const float dt = deltaTime / steps;
	const float stretchGive = 1.0f / ( material.stiffness * dt * dt );
	const float squashGive = stretchGive / material.volume;
	const float keep = 1.0f / ( 1.0f + material.drag * dt );
	idVec3 before[MAX_SOFT_NODES];

	for ( int i = 0; i < numNodes; i++ ) {
		nodes[i].start = nodes[i].pos;
	}
	for ( int s = 0; s < steps; s++ ) {
		for ( int i = 0; i < numNodes; i++ ) {
			softNode_t &node = nodes[i];
			before[i] = node.pos;
			node.vel = ( node.vel + gravity * dt ) * keep;
			node.pos += node.vel * dt;
		}
		// there and back, or the body would drift towards the first ones
		for ( int i = 0; i < numTets; i++ ) {
			Solve( tets[( s & 1 ) ? numTets - 1 - i : i], stretchGive, squashGive );
		}
		for ( int i = 0; i < numTies; i++ ) {
			const softTie_t &tie = ties[i];
			if ( !tie.holds ) {
				continue;
			}
			const idVec3 gap = tie.target - Point( tie.tet, tie.weight );
			const float length = gap.Length();
			if ( length <= tie.slack || length < 1e-4f ) {
				continue;
			}
			const float squares = Square( tie.weight[0] ) + Square( tie.weight[1] ) + Square( tie.weight[2] ) + Square( tie.weight[3] );
			const idVec3 move = gap * ( tie.strength * ( length - tie.slack ) / ( length * squares ) );
			for ( int j = 0; j < 4; j++ ) {
				nodes[tets[tie.tet].node[j]].pos += move * tie.weight[j];
			}
		}
		for ( int i = 0; i < numNodes; i++ ) {
			nodes[i].vel = ( nodes[i].pos - before[i] ) / dt;
			nodes[i].vel.Truncate( MAX_NODE_SPEED );
		}
	}
	Damp( Min( material.damping * deltaTime, 0.5f ) );
	return Tear();
}

/*
====================
idSoftTets::Tear

	A face between two grains gives way when the flesh is stretched too far across it.
	What it was attached to is weaker then, so a tear runs on
====================
*/
bool idSoftTets::Tear( void ) {
	bool torn = false;
	idVec3 columns[MAX_SOFT_TETS][3];
	for ( int i = 0; i < numTets; i++ ) {
		Gradient( i, columns[i] );
	}
	for ( int i = 0; i < numTets; i++ ) {
		for ( int f = 0; f < 4; f++ ) {
			const int next = tets[i].next[f];
			if ( next <= i || tets[i].limit[f] <= 0.0f ) {
				continue;		// each face once
			}
			idVec3 normal = tets[i].shape[f];
			normal.Normalize();
			const idVec3 stretch = ( ( columns[i][0] + columns[next][0] ) * normal.x + ( columns[i][1] + columns[next][1] ) * normal.y + ( columns[i][2] + columns[next][2] ) * normal.z ) * 0.5f;
			if ( stretch.LengthSqr() > Square( tets[i].limit[f] ) ) {
				TearFace( i, f );
				torn = true;
			}
		}
	}
	if ( torn ) {
		SplitNodes();
	}
	return torn;
}

/*
====================
idSoftTets::TearFace
====================
*/
void idSoftTets::TearFace( const int tet, const int face ) {
	const int next = tets[tet].next[face];
	const int grains[2] = { tets[tet].grain, tets[next].grain };
	tets[tet].next[face] = -1;
	for ( int f = 0; f < 4; f++ ) {
		if ( tets[next].next[f] == tet ) {
			tets[next].next[f] = -1;
		}
	}
	for ( int i = 0; i < numTets; i++ ) {
		for ( int f = 0; f < 4; f++ ) {
			const int other = tets[i].next[f];
			if ( other >= 0 && ( ( tets[i].grain == grains[0] && tets[other].grain == grains[1] ) || ( tets[i].grain == grains[1] && tets[other].grain == grains[0] ) ) ) {
				tets[i].limit[f] = 1.0f + ( tets[i].limit[f] - 1.0f ) * TEAR_RUNS_ON;
			}
		}
	}
}

/*
====================
idSoftTets::Shatter
====================
*/
void idSoftTets::Shatter( const float chance, idRandom &random ) {
	for ( int i = 0; i < numTets; i++ ) {
		for ( int f = 0; f < 4; f++ ) {
			if ( tets[i].next[f] > i && tets[i].limit[f] > 0.0f && random.RandomFloat() < chance ) {
				TearFace( i, f );
			}
		}
	}
	SplitNodes();
}

/*
====================
idSoftTets::SplitNodes

	The tetrahedra around a node that no longer hang together through faces get a node
	of their own each
====================
*/
void idSoftTets::SplitNodes( void ) {
	const int last = numNodes;			// the new ones are fine already
	for ( int i = 0; i < last; i++ ) {
		int around[MAX_SOFT_TETS];
		int num = 0;
		for ( int t = 0; t < numTets; t++ ) {
			for ( int j = 0; j < 4; j++ ) {
				if ( tets[t].node[j] == i ) {
					around[num++] = t;
				}
			}
		}
		int group[MAX_SOFT_TETS];
		memset( group, -1, sizeof( group[0] ) * num );
		int numGroups = 0;
		for ( int start = 0; start < num; start++ ) {
			if ( group[start] >= 0 ) {
				continue;
			}
			int stack[MAX_SOFT_TETS];
			int depth = 0;
			stack[depth++] = start;
			group[start] = numGroups;
			while ( depth > 0 ) {
				const softTet_t &tet = tets[around[stack[--depth]]];
				for ( int f = 0; f < 4; f++ ) {
					if ( tet.next[f] < 0 || tet.node[f] == i ) {
						continue;		// that face doesn't have the node
					}
					for ( int k = 0; k < num; k++ ) {
						if ( around[k] == tet.next[f] && group[k] < 0 ) {
							group[k] = numGroups;
							stack[depth++] = k;
						}
					}
				}
			}
			numGroups++;
		}
		for ( int g = 1; g < numGroups && numNodes < MAX_SOFT_NODES; g++ ) {
			nodes[numNodes] = nodes[i];
			copies[nodes[i].source]++;
			for ( int k = 0; k < num; k++ ) {
				for ( int j = 0; j < 4 && group[k] == g; j++ ) {
					if ( tets[around[k]].node[j] == i ) {
						tets[around[k]].node[j] = numNodes;
					}
				}
			}
			numNodes++;
		}
	}
	Weigh();
}
