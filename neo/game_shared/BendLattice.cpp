/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/geometry/JointTransform.h"
#include "gamesys/SaveGame.h"
#include "BendLattice.h"

static const float	BEND_POISSON		= 0.3f;
static const float	BEND_DAMPING		= 6.0f;		// per second
static const float	BEND_MAX_LASTING	= 0.6f;		// beyond that the tetrahedra would fold over
static const float	PUSH_STIFFNESS		= 4.0e5f;
static const float	ATTACH_STIFFNESS	= 5.0e4f;
static const int	MAX_SOLVER_STEPS	= 48;
static const float	SOLVER_PRECISION	= 1e-3f;

/*
====================
AddOuter

	m += scale * a b^T. idMat3 is stored by rows, m[row][column]
====================
*/
static ID_INLINE void AddOuter( idMat3 &m, const idVec3 &a, const idVec3 &b, const float scale ) {
	m[0] += b * ( a.x * scale );
	m[1] += b * ( a.y * scale );
	m[2] += b * ( a.z * scale );
}

/*
====================
MulRows

	m v with the usual meaning. idMat3 * idVec3 multiplies by the transpose
====================
*/
static ID_INLINE idVec3 MulRows( const idMat3 &m, const idVec3 &v ) {
	return idVec3( m[0] * v, m[1] * v, m[2] * v );
}

/*
====================
TurnMatrix

	Columns are the turned axes
====================
*/
static idMat3 TurnMatrix( const idQuat &q ) {
	const float x2 = q.x + q.x, y2 = q.y + q.y, z2 = q.z + q.z;
	const float xx = q.x * x2, yy = q.y * y2, zz = q.z * z2;
	const float xy = q.x * y2, xz = q.x * z2, yz = q.y * z2;
	const float wx = q.w * x2, wy = q.w * y2, wz = q.w * z2;
	return idMat3( 1.0f - ( yy + zz ), xy - wz, xz + wy,
				   xy + wz, 1.0f - ( xx + zz ), yz - wx,
				   xz - wy, yz + wx, 1.0f - ( xx + yy ) );
}

/*
====================
idBendLattice::idBendLattice
====================
*/
idBendLattice::idBendLattice( void ) {
	Clear();
}

/*
====================
idBendLattice::Clear
====================
*/
void idBendLattice::Clear( void ) {
	pushers.Clear();
	nodes.Clear();
	tets.Clear();
	grids.Clear();
	moves.Clear();
	attachments.Clear();
	rowStart.Clear();
	blockColumn.Clear();
	blocks.Clear();
	tetBlock.Clear();
	attachBlock.Clear();
	maxSpeed = 0.0f;
	matrixValid = false;
}

/*
====================
idBendLattice::AddTet
====================
*/
void idBendLattice::AddTet( const int a, const int b, const int c, const int d, const bendMaterial_t &material ) {
	bendTet_t t;
	memset( &t, 0, sizeof( t ) );
	t.n[0] = a;
	t.n[1] = b;
	t.n[2] = c;
	t.n[3] = d;
	const idVec3 e1 = nodes[b].rest - nodes[a].rest;
	const idVec3 e2 = nodes[c].rest - nodes[a].rest;
	const idVec3 e3 = nodes[d].rest - nodes[a].rest;
	const float det = e1 * e2.Cross( e3 );
	t.volume = idMath::Fabs( det ) / 6.0f;
	t.shape[1] = e2.Cross( e3 ) / det;
	t.shape[2] = e3.Cross( e1 ) / det;
	t.shape[3] = e1.Cross( e2 ) / det;
	t.shape[0] = -( t.shape[1] + t.shape[2] + t.shape[3] );
	const float stiffness = material.stiffness * material.weight;
	t.lambda = stiffness * BEND_POISSON / ( ( 1.0f + BEND_POISSON ) * ( 1.0f - 2.0f * BEND_POISSON ) );
	t.mu = stiffness / ( 2.0f * ( 1.0f + BEND_POISSON ) );
	t.yield = material.yield;
	t.turn.Set( 0.0f, 0.0f, 0.0f, 1.0f );
	for ( int i = 0; i < 4; i++ ) {
		nodes[t.n[i]].mass += 0.25f * t.volume * material.weight;
		nodes[t.n[i]].used = true;
	}
	tets.Append( t );
}

/*
====================
idBendLattice::AddGrid
====================
*/
int idBendLattice::AddGrid( const idBounds &bounds, const int cells[3], const byte *filled, const bendMaterial_t &material ) {
	bendGrid_t g;
	g.bounds = bounds;
	g.firstNode = nodes.Num();
	for ( int i = 0; i < 3; i++ ) {
		g.cells[i] = cells[i];
		g.cellSize[i] = ( bounds[1][i] - bounds[0][i] ) / cells[i];
	}
	const int nx = cells[0] + 1;
	const int ny = cells[1] + 1;

	for ( int z = 0; z <= cells[2]; z++ ) {
		for ( int y = 0; y <= cells[1]; y++ ) {
			for ( int x = 0; x <= cells[0]; x++ ) {
				bendNode_t n;
				memset( &n, 0, sizeof( n ) );
				n.rest.Set( bounds[0].x + x * g.cellSize.x, bounds[0].y + y * g.cellSize.y, bounds[0].z + z * g.cellSize.z );
				n.pos = n.rest;
				n.backY = bounds[0].y;
				nodes.Append( n );
			}
		}
	}

	// six tetrahedra around the long diagonal of each cell. Every other cell is mirrored, or the metal would
	// bend more easily along one diagonal than along the other
	static const int path[6][2] = { { 1, 3 }, { 3, 2 }, { 2, 6 }, { 6, 4 }, { 4, 5 }, { 5, 1 } };
	for ( int z = 0; z < cells[2]; z++ ) {
		for ( int y = 0; y < cells[1]; y++ ) {
			for ( int x = 0; x < cells[0]; x++ ) {
				if ( !filled[x + cells[0] * ( y + cells[1] * z )] ) {
					continue;
				}
				int corner[8];
				const int mirror = ( ( x & 1 ) ? 1 : 0 ) | ( ( y & 1 ) ? 2 : 0 ) | ( ( z & 1 ) ? 4 : 0 );
				for ( int i = 0; i < 8; i++ ) {
					const int m = i ^ mirror;
					corner[i] = g.firstNode + x + ( m & 1 ) + nx * ( y + ( ( m >> 1 ) & 1 ) + ny * ( z + ( m >> 2 ) ) );
				}
				for ( int i = 0; i < 6; i++ ) {
					AddTet( corner[0], corner[path[i][0]], corner[path[i][1]], corner[7], material );
				}
			}
		}
	}
	matrixValid = false;
	const int index = grids.Append( g );
	UpdateMoves();
	return index;
}

/*
====================
idBendLattice::Pin
====================
*/
void idBendLattice::Pin( const int grid, const idBounds &bounds ) {
	const int end = ( grid + 1 < grids.Num() ) ? grids[grid + 1].firstNode : nodes.Num();
	for ( int i = grids[grid].firstNode; i < end; i++ ) {
		if ( bounds.ContainsPoint( nodes[i].rest ) ) {
			nodes[i].pinned = true;
		}
	}
}

/*
====================
idBendLattice::Attach
====================
*/
void idBendLattice::Attach( const int grid, const idBounds &inside, const int toGrid, const float breakDist ) {
	const int end = ( grid + 1 < grids.Num() ) ? grids[grid + 1].firstNode : nodes.Num();
	const bendGrid_t &g = grids[toGrid];
	for ( int i = grids[grid].firstNode; i < end; i++ ) {
		if ( !nodes[i].used || inside.ContainsPoint( nodes[i].rest ) ) {
			continue;
		}
		int cell[3];
		float frac[3];
		for ( int j = 0; j < 3; j++ ) {
			const float f = ( nodes[i].rest[j] - g.bounds[0][j] ) / g.cellSize[j];
			cell[j] = idMath::ClampInt( 0, g.cells[j] - 1, idMath::FtoiFast( idMath::Floor( f ) ) );
			frac[j] = idMath::ClampFloat( 0.0f, 1.0f, f - cell[j] );
		}
		bendAttachment_t a;
		a.node = i;
		a.breakDist = breakDist;
		float sum = 0.0f;
		for ( int j = 0; j < 8; j++ ) {
			a.to[j] = g.firstNode + cell[0] + ( j & 1 ) + ( g.cells[0] + 1 ) * ( cell[1] + ( ( j >> 1 ) & 1 ) + ( g.cells[1] + 1 ) * ( cell[2] + ( j >> 2 ) ) );
			a.weight[j] = ( ( j & 1 ) ? frac[0] : 1.0f - frac[0] ) * ( ( j & 2 ) ? frac[1] : 1.0f - frac[1] ) * ( ( j & 4 ) ? frac[2] : 1.0f - frac[2] );
			if ( !nodes[a.to[j]].used ) {
				a.weight[j] = 0.0f;
			}
			sum += a.weight[j];
		}
		if ( sum < 0.2f ) {
			continue;		// nothing there to hold it
		}
		for ( int j = 0; j < 8; j++ ) {
			a.weight[j] /= sum;
		}
		attachments.Append( a );
	}
	matrixValid = false;
}

/*
====================
idBendLattice::FindBlock
====================
*/
int idBendLattice::FindBlock( const int row, const int column ) const {
	for ( int i = rowStart[row]; i < rowStart[row + 1]; i++ ) {
		if ( blockColumn[i] == column ) {
			return i;
		}
	}
	return -1;
}

/*
====================
idBendLattice::BuildMatrixPattern

	Which nodes pull at which. This only changes when something tears off
====================
*/
void idBendLattice::BuildMatrixPattern( void ) {
	idList< idList<int> > links;
	links.SetNum( nodes.Num() );
	for ( int i = 0; i < nodes.Num(); i++ ) {
		links[i].SetGranularity( 32 );
		links[i].Append( i );
	}
	for ( int i = 0; i < tets.Num(); i++ ) {
		for ( int j = 0; j < 16; j++ ) {
			links[tets[i].n[j >> 2]].AddUnique( tets[i].n[j & 3] );
		}
	}
	for ( int i = 0; i < attachments.Num(); i++ ) {
		const bendAttachment_t &a = attachments[i];
		for ( int j = 0; j < 81; j++ ) {
			const int r = j / 9, c = j % 9;
			links[( r < 8 ) ? a.to[r] : a.node].AddUnique( ( c < 8 ) ? a.to[c] : a.node );
		}
	}

	rowStart.SetNum( nodes.Num() + 1, false );
	blockColumn.SetNum( 0, false );
	for ( int i = 0; i < nodes.Num(); i++ ) {
		rowStart[i] = blockColumn.Num();
		blockColumn.Append( links[i] );
	}
	rowStart[nodes.Num()] = blockColumn.Num();
	blocks.SetNum( blockColumn.Num(), false );

	tetBlock.SetNum( tets.Num() * 16, false );
	for ( int i = 0; i < tets.Num(); i++ ) {
		for ( int j = 0; j < 16; j++ ) {
			tetBlock[i * 16 + j] = FindBlock( tets[i].n[j >> 2], tets[i].n[j & 3] );
		}
	}
	attachBlock.SetNum( attachments.Num() * 81, false );
	for ( int i = 0; i < attachments.Num(); i++ ) {
		const bendAttachment_t &a = attachments[i];
		for ( int j = 0; j < 81; j++ ) {
			const int r = j / 9, c = j % 9;
			attachBlock[i * 81 + j] = FindBlock( ( r < 8 ) ? a.to[r] : a.node, ( c < 8 ) ? a.to[c] : a.node );
		}
	}
	matrixValid = true;
}

/*
====================
idBendLattice::Multiply
====================
*/
void idBendLattice::Multiply( const idList<idVec3> &x, idList<idVec3> &result ) const {
	for ( int i = 0; i < nodes.Num(); i++ ) {
		if ( nodes[i].pinned || !nodes[i].used ) {
			result[i].Zero();
			continue;
		}
		float rx = 0.0f, ry = 0.0f, rz = 0.0f;
		for ( int j = rowStart[i]; j < rowStart[i + 1]; j++ ) {
			const idMat3 &m = blocks[j];
			const idVec3 &v = x[blockColumn[j]];
			rx += m[0].x * v.x + m[0].y * v.y + m[0].z * v.z;
			ry += m[1].x * v.x + m[1].y * v.y + m[1].z * v.z;
			rz += m[2].x * v.x + m[2].y * v.y + m[2].z * v.z;
		}
		result[i].Set( rx, ry, rz );
	}
}

/*
====================
idBendLattice::Step

	Solves ( mass + dt^2 stiffness ) velocity = mass * old velocity + dt * forces
====================
*/
void idBendLattice::Step( const float dt ) {
	const int numNodes = nodes.Num();
	if ( numNodes == 0 || dt <= 0.0f ) {
		return;
	}
	if ( !matrixValid ) {
		BuildMatrixPattern();
	}

	idList<idVec3> rhs, vel, res, dir, tmp;
	idList<idMat3> inverse;
	rhs.SetNum( numNodes );
	vel.SetNum( numNodes );
	res.SetNum( numNodes );
	dir.SetNum( numNodes );
	tmp.SetNum( numNodes );
	inverse.SetNum( numNodes );
	for ( int i = 0; i < blocks.Num(); i++ ) {
		blocks[i].Zero();
	}

	const float keep = 1.0f / ( 1.0f + BEND_DAMPING * dt );
	for ( int i = 0; i < numNodes; i++ ) {
		vel[i] = nodes[i].vel * keep;
		rhs[i] = vel[i] * nodes[i].mass;
		blocks[rowStart[i]] += mat3_identity * nodes[i].mass;		// a node's own block comes first
	}

	for ( int i = 0; i < tets.Num(); i++ ) {
		bendTet_t &t = tets[i];

		// how the tetrahedron is deformed now, by rows
		idMat3 f;
		f.Zero();
		for ( int j = 0; j < 4; j++ ) {
			AddOuter( f, nodes[t.n[j]].pos, t.shape[j], 1.0f );
		}
		// the part of that which is only a turn
		idMat3 r = TurnMatrix( t.turn );
		for ( int iter = 0; iter < 6; iter++ ) {
			const idMat3 rc = r.Transpose();
			const idMat3 fc = f.Transpose();
			idVec3 omega = rc[0].Cross( fc[0] ) + rc[1].Cross( fc[1] ) + rc[2].Cross( fc[2] );
			omega *= 1.0f / ( idMath::Fabs( rc[0] * fc[0] + rc[1] * fc[1] + rc[2] * fc[2] ) + 1e-6f );
			const float angle = omega.Length();
			if ( angle < 1e-5f ) {
				break;
			}
			const float s = idMath::Sin( 0.5f * angle ) / angle;
			const float w = idMath::Cos( 0.5f * angle );
			const idVec3 a = omega * s;
			const idQuat q = t.turn;
			t.turn.x = w * q.x + a.x * q.w + a.y * q.z - a.z * q.y;
			t.turn.y = w * q.y + a.y * q.w + a.z * q.x - a.x * q.z;
			t.turn.z = w * q.z + a.z * q.w + a.x * q.y - a.y * q.x;
			t.turn.w = w * q.w - a.x * q.x - a.y * q.y - a.z * q.z;
			t.turn.Normalize();
			r = TurnMatrix( t.turn );
		}

		// strain without the turn, minus what has become permanent
		const idMat3 rt = r.Transpose();
		const idMat3 fc = f.Transpose();
		idVec3 s[3];
		for ( int c = 0; c < 3; c++ ) {
			s[c] = MulRows( rt, fc[c] );		// columns of r^T f
		}
		float e[6] = { s[0].x - 1.0f, s[1].y - 1.0f, s[2].z - 1.0f, 0.5f * ( s[0].y + s[1].x ), 0.5f * ( s[1].z + s[2].y ), 0.5f * ( s[0].z + s[2].x ) };
		for ( int j = 0; j < 6; j++ ) {
			e[j] -= t.lasting[j];
		}
		const float mean = ( e[0] + e[1] + e[2] ) / 3.0f;
		const float dev[6] = { e[0] - mean, e[1] - mean, e[2] - mean, e[3], e[4], e[5] };
		const float size = idMath::Sqrt( dev[0] * dev[0] + dev[1] * dev[1] + dev[2] * dev[2] + 2.0f * ( dev[3] * dev[3] + dev[4] * dev[4] + dev[5] * dev[5] ) );
		if ( size > t.yield ) {
			// everything above the limit stays
			const float give = 1.0f - t.yield / size;
			float total = 0.0f;
			for ( int j = 0; j < 6; j++ ) {
				t.lasting[j] += give * dev[j];
				total += t.lasting[j] * t.lasting[j] * ( ( j < 3 ) ? 1.0f : 2.0f );
			}
			total = idMath::Sqrt( total );
			const float limit = ( total > BEND_MAX_LASTING ) ? BEND_MAX_LASTING / total : 1.0f;
			for ( int j = 0; j < 6; j++ ) {
				e[j] -= give * dev[j];
				t.lasting[j] *= limit;
			}
		}

		// pull of the corners, now and in a moment
		const float trace = t.lambda * ( e[0] + e[1] + e[2] );
		const float mu2 = 2.0f * t.mu;
		const idMat3 stress( trace + mu2 * e[0], mu2 * e[3], mu2 * e[5],
							 mu2 * e[3], trace + mu2 * e[1], mu2 * e[4],
							 mu2 * e[5], mu2 * e[4], trace + mu2 * e[2] );
		idVec3 g[4];
		for ( int j = 0; j < 4; j++ ) {
			rhs[t.n[j]] -= MulRows( r, MulRows( stress, t.shape[j] ) ) * ( t.volume * dt );
			g[j] = MulRows( r, t.shape[j] );		// an even material doesn't mind being turned: turning the gradients is enough
		}
		const float k = t.volume * dt * dt;
		for ( int a = 0; a < 4; a++ ) {
			for ( int b = 0; b < 4; b++ ) {
				idMat3 &m = blocks[tetBlock[i * 16 + a * 4 + b]];
				AddOuter( m, g[a], g[b], k * t.lambda );
				AddOuter( m, g[b], g[a], k * t.mu );
				const float d = k * t.mu * ( g[a] * g[b] );
				m[0].x += d;
				m[1].y += d;
				m[2].z += d;
			}
		}
	}

	for ( int i = 0; i < attachments.Num(); i++ ) {
		const bendAttachment_t &a = attachments[i];
		idVec3 to = vec3_origin;
		idVec3 toRest = vec3_origin;
		for ( int j = 0; j < 8; j++ ) {
			to += nodes[a.to[j]].pos * a.weight[j];
			toRest += nodes[a.to[j]].rest * a.weight[j];
		}
		const float k = ATTACH_STIFFNESS * nodes[a.node].mass;
		const idVec3 pull = ( nodes[a.node].pos - nodes[a.node].rest - to + toRest ) * ( k * dt );
		for ( int j = 0; j < 81; j++ ) {
			const int r = j / 9, c = j % 9;
			const float d = k * dt * dt * ( ( r < 8 ) ? -a.weight[r] : 1.0f ) * ( ( c < 8 ) ? -a.weight[c] : 1.0f );
			idMat3 &m = blocks[attachBlock[i * 81 + j]];
			m[0].x += d;
			m[1].y += d;
			m[2].z += d;
		}
		rhs[a.node] -= pull;
		for ( int j = 0; j < 8; j++ ) {
			rhs[a.to[j]] += pull * a.weight[j];
		}
	}

	for ( int i = 0; i < pushers.Num(); i++ ) {
		const bendPusher_t &p = pushers[i];
		for ( int j = 0; j < numNodes; j++ ) {
			const bendNode_t &n = nodes[j];
			const float dx = ( n.pos.x - p.center.x ) / p.radius.x;
			const float dz = ( n.pos.z - p.center.z ) / p.radius.z;
			const float inside = 1.0f - dx * dx - dz * dz;
			if ( !n.used || inside <= 0.0f ) {
				continue;
			}
			const float depth = p.center.y + p.radius.y * idMath::Sqrt( inside ) + ( n.rest.y - n.backY ) - n.pos.y;
			if ( depth <= 0.0f ) {
				continue;
			}
			rhs[j].y += PUSH_STIFFNESS * n.mass * depth * dt;
			blocks[rowStart[j]][1].y += PUSH_STIFFNESS * n.mass * dt * dt;
		}
	}

	// conjugate gradients, each node's own block as the first guess of the inverse
	double error = 0.0, limit = 0.0;
	Multiply( vel, tmp );
	for ( int i = 0; i < numNodes; i++ ) {
		if ( nodes[i].pinned || !nodes[i].used ) {
			vel[i].Zero();
			res[i].Zero();
			dir[i].Zero();
			inverse[i].Zero();
			continue;
		}
		inverse[i] = blocks[rowStart[i]];
		if ( !inverse[i].InverseSelf() ) {
			inverse[i].Zero();
		}
		res[i] = rhs[i] - tmp[i];
		dir[i] = MulRows( inverse[i], res[i] );
		error += res[i] * dir[i];
		limit += rhs[i] * MulRows( inverse[i], rhs[i] );
	}
	limit *= Square( SOLVER_PRECISION );
	for ( int iter = 0; iter < MAX_SOLVER_STEPS && error > limit && error > 1e-12; iter++ ) {
		Multiply( dir, tmp );
		double curve = 0.0;
		for ( int i = 0; i < numNodes; i++ ) {
			curve += dir[i] * tmp[i];
		}
		if ( curve <= 0.0 ) {
			break;
		}
		const float alpha = error / curve;
		double next = 0.0;
		for ( int i = 0; i < numNodes; i++ ) {
			vel[i] += dir[i] * alpha;
			res[i] -= tmp[i] * alpha;
			tmp[i] = MulRows( inverse[i], res[i] );
			next += res[i] * tmp[i];
		}
		const float beta = next / error;
		error = next;
		for ( int i = 0; i < numNodes; i++ ) {
			dir[i] = tmp[i] + dir[i] * beta;
		}
	}

	maxSpeed = 0.0f;
	for ( int i = 0; i < numNodes; i++ ) {
		if ( nodes[i].used ) {
			nodes[i].vel = vel[i];
			nodes[i].pos += vel[i] * dt;
			maxSpeed = Max( maxSpeed, vel[i].LengthFast() );
		}
	}

	// what is pulled too far tears out of the frame
	for ( int i = attachments.Num() - 1; i >= 0; i-- ) {
		const bendAttachment_t &a = attachments[i];
		idVec3 gap = nodes[a.node].pos - nodes[a.node].rest;
		for ( int j = 0; j < 8; j++ ) {
			gap -= ( nodes[a.to[j]].pos - nodes[a.to[j]].rest ) * a.weight[j];
		}
		if ( gap.LengthSqr() > Square( a.breakDist ) ) {
			attachments.RemoveIndex( i );
			matrixValid = false;
		}
	}
	FillUnused();
	UpdateMoves();
}

/*
====================
idBendLattice::UpdateMoves

	What Deform reads: how far each node has moved, with one more node around each grid along x and z.
	Past the edge the metal goes on the way it was going, so that the edge itself is met exactly.
====================
*/
void idBendLattice::UpdateMoves( void ) {
	moves.SetNum( 0, false );
	for ( int i = 0; i < grids.Num(); i++ ) {
		bendGrid_t &g = grids[i];
		const int layerStep = ( g.cells[0] + 1 ) * ( g.cells[1] + 1 );
		g.firstMove = moves.Num();
		for ( int z = -1; z <= g.cells[2] + 1; z++ ) {
			const int cz = idMath::ClampInt( 0, g.cells[2], z );
			for ( int y = 0; y <= g.cells[1]; y++ ) {
				for ( int x = -1; x <= g.cells[0] + 1; x++ ) {
					const int cx = idMath::ClampInt( 0, g.cells[0], x );
					const bendNode_t *node = &nodes[g.firstNode + layerStep * cz + ( g.cells[0] + 1 ) * y + cx];
					const idVec3 edge = node->pos - node->rest;
					idVec3 move = edge;
					if ( cx != x ) {
						const bendNode_t &in = node[( cx > x ) ? 1 : -1];
						move += edge - ( in.pos - in.rest );
					}
					if ( cz != z ) {
						const bendNode_t &in = node[( cz > z ) ? layerStep : -layerStep];
						move += edge - ( in.pos - in.rest );
					}
					moves.Append( move );
				}
			}
		}
	}
}

/*
====================
idBendLattice::FillUnused

	Corners that no metal reaches still take part in Deform. They follow what is next to them
====================
*/
void idBendLattice::FillUnused( void ) {
	for ( int i = 0; i < grids.Num(); i++ ) {
		const bendGrid_t &g = grids[i];
		const int step[3] = { 1, g.cells[0] + 1, ( g.cells[0] + 1 ) * ( g.cells[1] + 1 ) };
		int index = g.firstNode;
		for ( int z = 0; z <= g.cells[2]; z++ ) {
			for ( int y = 0; y <= g.cells[1]; y++ ) {
				for ( int x = 0; x <= g.cells[0]; x++, index++ ) {
					if ( nodes[index].used ) {
						continue;
					}
					const int at[3] = { x, y, z };
					idVec3 sum = vec3_origin;
					int count = 0;
					for ( int j = 0; j < 3; j++ ) {
						for ( int k = -1; k <= 1; k += 2 ) {
							if ( at[j] + k < 0 || at[j] + k > g.cells[j] || !nodes[index + k * step[j]].used ) {
								continue;
							}
							sum += nodes[index + k * step[j]].pos - nodes[index + k * step[j]].rest;
							count++;
						}
					}
					nodes[index].pos = nodes[index].rest + ( ( count > 0 ) ? sum / count : vec3_origin );
				}
			}
		}
	}
}

/*
====================
idBendLattice::Deform

	Quadratic splines over the nodes along x and z: straight interpolation would show the lattice in the reflections.
	Across the thickness straight lines are right.
====================
*/
void idBendLattice::Deform( const int grid, const idVec3 &rest, idVec3 &pos, idMat3 &gradient ) const {
	const bendGrid_t &g = grids[grid];
	float w[3][3], d[3][3];
	int first[3], count[3];
	for ( int i = 0; i < 3; i++ ) {
		const float f = idMath::ClampFloat( 0.0f, g.cells[i], ( rest[i] - g.bounds[0][i] ) / g.cellSize[i] );
		const float inv = 1.0f / g.cellSize[i];
		if ( i == 1 || g.cells[i] < 2 ) {
			first[i] = Min( (int)f, g.cells[i] - 1 );
			count[i] = 2;
			w[i][1] = f - first[i];
			w[i][0] = 1.0f - w[i][1];
			d[i][0] = -inv;
			d[i][1] = inv;
			w[i][2] = d[i][2] = 0.0f;
		} else {
			const int nearest = (int)( f + 0.5f );
			const float t = f - nearest;
			first[i] = nearest - 1;
			count[i] = 3;
			w[i][0] = 0.5f * Square( 0.5f - t );
			w[i][1] = 0.75f - t * t;
			w[i][2] = 0.5f * Square( 0.5f + t );
			d[i][0] = ( t - 0.5f ) * inv;
			d[i][1] = -2.0f * t * inv;
			d[i][2] = ( t + 0.5f ) * inv;
		}
	}

	// one direction after the other: 100000 vertexes of a remade door come through here each time it bends
	idVec3 move = vec3_origin, moveX = vec3_origin, moveY = vec3_origin, moveZ = vec3_origin;
	const int rowStep = g.cells[0] + 3;
	const int layerStep = rowStep * ( g.cells[1] + 1 );
	const idVec3 *corner = moves.Ptr() + g.firstMove + layerStep * ( first[2] + 1 ) + rowStep * first[1] + first[0] + 1;
	for ( int z = 0; z < count[2]; z++, corner += layerStep ) {
		idVec3 layer = vec3_origin, layerX = vec3_origin, layerY = vec3_origin;
		for ( int y = 0; y < 2; y++ ) {
			const idVec3 *u = corner + y * rowStep;
			// w and d are 0 for a third node that isn't needed
			const idVec3 row = u[0] * w[0][0] + u[1] * w[0][1] + u[2] * w[0][2];
			const idVec3 rowX = u[0] * d[0][0] + u[1] * d[0][1] + u[2] * d[0][2];
			layer += row * w[1][y];
			layerX += rowX * w[1][y];
			layerY += row * d[1][y];
		}
		move += layer * w[2][z];
		moveX += layerX * w[2][z];
		moveY += layerY * w[2][z];
		moveZ += layer * d[2][z];
	}
	for ( int i = 0; i < 3; i++ ) {
		gradient[i].Set( moveX[i], moveY[i], moveZ[i] );
		gradient[i][i] += 1.0f;
	}
	pos = rest + move;
}

/*
====================
idBendLattice::SaveState
====================
*/
void idBendLattice::SaveState( idSaveGame *savefile ) const {
	savefile->WriteInt( nodes.Num() );
	for ( int i = 0; i < nodes.Num(); i++ ) {
		savefile->WriteVec3( nodes[i].pos );
		savefile->WriteVec3( nodes[i].vel );
	}
	savefile->WriteInt( tets.Num() );
	for ( int i = 0; i < tets.Num(); i++ ) {
		savefile->WriteFloat( tets[i].turn.x );
		savefile->WriteFloat( tets[i].turn.y );
		savefile->WriteFloat( tets[i].turn.z );
		savefile->WriteFloat( tets[i].turn.w );
		for ( int j = 0; j < 6; j++ ) {
			savefile->WriteFloat( tets[i].lasting[j] );
		}
	}
	savefile->WriteInt( attachments.Num() );
	for ( int i = 0; i < attachments.Num(); i++ ) {
		savefile->WriteInt( attachments[i].node );
	}
}

/*
====================
idBendLattice::RestoreState

	Reads everything even if the lattice has changed since then: what follows in the file has to be found
====================
*/
void idBendLattice::RestoreState( idRestoreGame *savefile ) {
	int num;

	savefile->ReadInt( num );
	const bool sameNodes = ( num == nodes.Num() );
	for ( int i = 0; i < num; i++ ) {
		idVec3 pos, vel;
		savefile->ReadVec3( pos );
		savefile->ReadVec3( vel );
		if ( sameNodes ) {
			nodes[i].pos = pos;
			nodes[i].vel = vel;
		}
	}
	savefile->ReadInt( num );
	const bool sameTets = ( num == tets.Num() );
	for ( int i = 0; i < num; i++ ) {
		bendTet_t t;
		savefile->ReadFloat( t.turn.x );
		savefile->ReadFloat( t.turn.y );
		savefile->ReadFloat( t.turn.z );
		savefile->ReadFloat( t.turn.w );
		for ( int j = 0; j < 6; j++ ) {
			savefile->ReadFloat( t.lasting[j] );
		}
		if ( sameTets ) {
			tets[i].turn = t.turn;
			memcpy( tets[i].lasting, t.lasting, sizeof( t.lasting ) );
		}
	}
	savefile->ReadInt( num );
	idList<int> attached;
	for ( int i = 0; i < num; i++ ) {
		int node;
		savefile->ReadInt( node );
		attached.Append( node );
	}
	for ( int i = attachments.Num() - 1; i >= 0 && sameNodes; i-- ) {
		if ( attached.FindIndex( attachments[i].node ) < 0 ) {
			attachments.RemoveIndex( i );
		}
	}
	matrixValid = false;
	UpdateMoves();
}
