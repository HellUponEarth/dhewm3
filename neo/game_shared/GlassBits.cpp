/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
SPDX-License-Identifier: GPL-3.0-or-later

===========================================================================
*/

#include "sys/platform.h"

#include "gamesys/SysCvar.h"
#include "Game_local.h"
#include "GlassBits.h"

static const int	MAX_BITS			= 12000;	// per entity, the ones that lie longest make room
static const int	LOOK_AHEAD			= 120;		// msec of flight a single trace covers
static const int	MAX_BOUNCES			= 6;
static const float	BOUNCE				= 0.4f;		// speed left after a bounce, away from the surface
static const float	SLIDE				= 0.6f;		// and along it
static const float	REST_SPEED			= 45.0f;	// bits that hit the floor slower than this stay there
static const float	MAX_SPEED			= 1500.0f;
static const float	GLINT_HALF_WIDTH	= 0.09f;

/*
====================
idGlassBits::glassPoly_t::SignedArea
====================
*/
float idGlassBits::glassPoly_t::SignedArea( void ) const {
	float area = 0.0f;
	for ( int i = 2; i < numPoints; i++ ) {
		const idVec2 a = points[i - 1].ToVec2() - points[0].ToVec2();
		const idVec2 b = points[i].ToVec2() - points[0].ToVec2();
		area += a.x * b.y - a.y * b.x;
	}
	return 0.5f * area;
}

/*
====================
idGlassBits::glassPoly_t::Center
====================
*/
idVec2 idGlassBits::glassPoly_t::Center( void ) const {
	idVec2 center( 0.0f, 0.0f );
	for ( int i = 0; i < numPoints; i++ ) {
		center += points[i].ToVec2();
	}
	return center * ( 1.0f / numPoints );
}

/*
====================
idGlassBits::idGlassBits
====================
*/
idGlassBits::idGlassBits( void ) {
	bits.SetGranularity( 1024 );
	bounds.Clear();
	numMoving = 0;
}

/*
====================
idGlassBits::Cut

	Always across the longest way through the piece, but never quite straight. The areas
	differ a lot on purpose: broken glass is a few large pieces and very many small ones.
====================
*/
void idGlassBits::Cut( const glassPoly_t &poly, const float area, idRandom2 &random, idList<glassPoly_t> &pieces ) {
	idList<glassPoly_t> stack;
	stack.SetGranularity( 64 );
	stack.Append( poly );

	while ( stack.Num() > 0 ) {
		const glassPoly_t piece = stack[stack.Num() - 1];
		stack.SetNum( stack.Num() - 1, false );

		const float r = random.RandomFloat();
		if ( piece.numPoints >= (int)( sizeof( piece.points ) / sizeof( piece.points[0] ) ) || piece.Area() < area * ( 0.35f + 2.2f * r * r ) ) {
			pieces.Append( piece );
			continue;
		}

		idVec2 along( 1.0f, 0.0f );
		float longest = 0.0f;
		for ( int i = 0; i < piece.numPoints; i++ ) {
			for ( int j = i + 1; j < piece.numPoints; j++ ) {
				const idVec2 d = piece.points[j].ToVec2() - piece.points[i].ToVec2();
				if ( d.LengthSqr() > longest ) {
					longest = d.LengthSqr();
					along = d;
				}
			}
		}
		longest = along.Normalize();
		const float turn = random.CRandomFloat() * 0.7f;
		const float s = idMath::Sin( turn ), c = idMath::Cos( turn );
		const idVec2 normal( along.x * c - along.y * s, along.x * s + along.y * c );
		const float dist = piece.Center() * normal + longest * 0.16f * random.CRandomFloat();

		glassPoly_t halves[2];
		halves[0].numPoints = halves[1].numPoints = 0;
		for ( int i = 0; i < piece.numPoints; i++ ) {
			const idVec4 &a = piece.points[i];
			const idVec4 &b = piece.points[( i + 1 ) % piece.numPoints];
			const float da = a.ToVec2() * normal - dist;
			const float db = b.ToVec2() * normal - dist;
			glassPoly_t &half = halves[da < 0.0f];
			half.points[half.numPoints++] = a;
			if ( ( da < 0.0f ) != ( db < 0.0f ) ) {
				const idVec4 cut = a + ( b - a ) * ( da / ( da - db ) );
				halves[0].points[halves[0].numPoints++] = cut;
				halves[1].points[halves[1].numPoints++] = cut;
			}
		}
		if ( halves[0].numPoints < 3 || halves[1].numPoints < 3 ) {
			pieces.Append( piece );
			continue;
		}
		stack.Append( halves[0] );
		stack.Append( halves[1] );
	}
}

/*
====================
idGlassBits::Add
====================
*/
void idGlassBits::Add( const glassPoly_t &poly, const idVec3 &origin, const idMat3 &axis, const idVec3 &velocity, const idVec3 &spin ) {
	glassBit_t bit;
	const idVec2 center = poly.Center();

	bit.origin = origin + axis[0] * center.x + axis[1] * center.y;
	bit.axis = axis;
	bit.velocity = velocity;
	bit.spin = spin;
	bit.hitNormal.Zero();
	bit.checked = bit.origin;
	// not all of them look ahead in the same tic
	bit.checkTime = gameLocal.time + 1 + ( bits.Num() * 7 ) % 48;
	bit.bounces = 0;
	bit.willHit = false;
	bit.numPoints = Min( poly.numPoints, MAX_GLASS_BIT_POINTS );
	for ( int i = 0; i < bit.numPoints; i++ ) {
		bit.points[i] = poly.points[i * poly.numPoints / bit.numPoints];
		bit.points[i].x -= center.x;
		bit.points[i].y -= center.y;
	}
	bits.Append( bit );
	bounds.AddPoint( bit.origin );
	numMoving++;
}

/*
====================
idGlassBits::Crumble
====================
*/
void idGlassBits::Crumble( const glassPoly_t &poly, const idVec3 &origin, const idMat3 &axis, const float bitArea, const idVec3 &velocity, const float scatter, idRandom2 &random ) {
	idList<glassPoly_t> pieces;
	pieces.SetGranularity( 64 );
	Cut( poly, bitArea, random, pieces );

	if ( bits.Num() + pieces.Num() > MAX_BITS ) {
		const int numGone = Min( bits.Num(), bits.Num() + pieces.Num() - MAX_BITS );
		for ( int i = 0; i < numGone; i++ ) {
			numMoving -= ( bits[i].checkTime != 0 );
		}
		for ( int i = numGone; i < bits.Num(); i++ ) {
			bits[i - numGone] = bits[i];
		}
		bits.SetNum( bits.Num() - numGone, false );
	}

	for ( int i = 0; i < pieces.Num(); i++ ) {
		// the smaller, the faster. A few fly back at whoever broke the glass
		const float lively = idMath::ClampFloat( 0.4f, 1.6f, idMath::Sqrt( bitArea / Max( 0.05f, pieces[i].Area() ) ) );
		idVec3 away( random.CRandomFloat(), random.CRandomFloat(), random.CRandomFloat() );
		idVec3 speed = velocity * ( 0.35f + 0.65f * random.RandomFloat() ) + away * ( scatter * lively );
		if ( random.RandomFloat() < 0.12f ) {
			speed -= axis[2] * ( 1.25f * ( speed * axis[2] ) );
		}
		const idVec3 spin( random.CRandomFloat() * 14.0f, random.CRandomFloat() * 14.0f, random.CRandomFloat() * 14.0f );
		Add( pieces[i], origin, axis, speed, spin );
	}
}

/*
====================
idGlassBits::AddResting
====================
*/
void idGlassBits::AddResting( const glassPoly_t &poly, const idVec3 &origin, const idMat3 &axis ) {
	Add( poly, origin, axis, vec3_origin, vec3_origin );
	bits[bits.Num() - 1].checkTime = 0;
	numMoving--;
}

/*
====================
idGlassBits::Think

	A trace per bit and tic would cost several ms. The way of a bit is known in advance, so a
	trace along a part of it is good for many tics.
====================
*/
bool idGlassBits::Think( const idEntity *owner, idRandom2 &random ) {
	if ( numMoving == 0 ) {
		return false;
	}
	const idVec3 gravity = gameLocal.GetGravity();
	const float dt = MS2SEC( gameLocal.time - gameLocal.previousTime );
	idVec3 up = -gravity;
	up.Normalize();

	for ( int i = 0; i < bits.Num(); i++ ) {
		glassBit_t &bit = bits[i];
		if ( bit.checkTime == 0 ) {
			continue;
		}

		bit.origin += bit.velocity * dt + gravity * ( 0.5f * dt * dt );
		bit.velocity += gravity * dt;
		bit.axis[0] += bit.spin.Cross( bit.axis[0] ) * dt;
		bit.axis[2] += bit.spin.Cross( bit.axis[2] ) * dt;
		bit.axis[2].Normalize();
		bit.axis[1] = bit.axis[2].Cross( bit.axis[0] );
		bit.axis[1].Normalize();
		bit.axis[0] = bit.axis[1].Cross( bit.axis[2] );

		if ( gameLocal.time < bit.checkTime ) {
			continue;
		}

		if ( bit.willHit ) {
			bit.willHit = false;
			bit.origin = bit.checked;
			const idVec3 normal = bit.hitNormal;
			const float into = -( bit.velocity * normal );
			const bool floor = ( normal * up > 0.7f );
			if ( floor && ( into < REST_SPEED || bit.bounces >= MAX_BOUNCES ) ) {
				// flat on the floor, at slightly different heights so that they don't flicker through each other
				bit.origin = bit.origin + normal * ( 0.06f + 0.25f * random.RandomFloat() );
				idVec3 forward( random.CRandomFloat(), random.CRandomFloat(), random.CRandomFloat() );
				bit.axis[2] = normal + forward * 0.12f;
				bit.axis[2].Normalize();
				bit.axis[1] = bit.axis[2].Cross( forward );
				if ( bit.axis[1].Normalize() < 0.01f ) {
					bit.axis[2].NormalVectors( bit.axis[0], bit.axis[1] );
				}
				bit.axis[0] = bit.axis[1].Cross( bit.axis[2] );
				bit.checkTime = 0;
				numMoving--;
				bounds.AddPoint( bit.origin );
				continue;
			}
			bit.velocity += normal * into;
			bit.velocity *= SLIDE;
			bit.velocity += normal * Max( 4.0f, into * BOUNCE * ( 0.6f + 0.8f * random.RandomFloat() ) );
			bit.spin *= 0.7f;
			bit.bounces++;
		}

		if ( bit.velocity.LengthSqr() > Square( MAX_SPEED ) ) {
			// it found a gap and falls out of the level
			bits.RemoveIndex( i-- );
			numMoving--;
			continue;
		}

		// where it is going next. From the end of the last trace, because the bit is a part of a tic past it by now
		const float ahead = MS2SEC( LOOK_AHEAD );
		const idVec3 end = bit.origin + bit.velocity * ahead + gravity * ( 0.5f * ahead * ahead );
		trace_t trace;
		gameLocal.clip.TracePoint( trace, bit.checked, end, CONTENTS_SOLID, owner );
		if ( trace.fraction >= 1.0f ) {
			bit.checkTime = gameLocal.time + LOOK_AHEAD;
			bit.checked = end;
			bounds.AddPoint( end );
		} else if ( trace.fraction > 0.0f ) {
			// straight to that place, the arc would end a little above or below it
			const idVec3 place = trace.endpos + trace.c.normal * 0.1f;
			const idVec3 way = place - bit.origin;
			const float time = idMath::ClampFloat( dt, ahead, way.Length() / Max( bit.velocity.Length(), 1.0f ) );
			bit.velocity = way / time - gravity * ( 0.5f * time );
			bit.willHit = true;
			bit.hitNormal = trace.c.normal;
			bit.checked = place;
			bit.checkTime = gameLocal.time + SEC2MS( time ) - 1;
			bounds.AddPoint( place );
		} else if ( ++bit.bounces > MAX_BOUNCES ) {
			// cut out of the part that sits in the frame, nobody sees it in there
			bits.RemoveIndex( i-- );
			numMoving--;
		} else {
			bit.checked = bit.origin;
			bit.checkTime = gameLocal.time + 1;
		}
	}
	return ( numMoving > 0 );
}

/*
====================
idGlassBits::CountTriangles
====================
*/
void idGlassBits::CountTriangles( int &numVerts, int &numIndexes, const bool backSides ) const {
	for ( int i = 0; i < bits.Num(); i++ ) {
		numVerts += bits[i].numPoints;
		numIndexes += ( bits[i].numPoints - 2 ) * ( backSides ? 6 : 3 );
	}
}

/*
====================
idGlassBits::AddTriangles
====================
*/
void idGlassBits::AddTriangles( srfTriangles_t *tris, const dword color, const bool backSides ) const {
	for ( int i = 0; i < bits.Num(); i++ ) {
		const glassBit_t &bit = bits[i];
		const int first = tris->numVerts;
		for ( int j = 0; j < bit.numPoints; j++ ) {
			idDrawVert &v = tris->verts[tris->numVerts++];
			v.Clear();
			v.xyz = bit.origin + bit.axis[0] * bit.points[j].x + bit.axis[1] * bit.points[j].y;
			v.st.Set( bit.points[j].z, bit.points[j].w );
			v.normal = bit.axis[2];
			v.tangents[0] = bit.axis[0];
			v.tangents[1] = bit.axis[1];
			v.SetColor( color );
		}
		for ( int j = 2; j < bit.numPoints; j++ ) {
			tris->indexes[tris->numIndexes++] = first;
			tris->indexes[tris->numIndexes++] = first + j;
			tris->indexes[tris->numIndexes++] = first + j - 1;
			if ( backSides ) {
				tris->indexes[tris->numIndexes++] = first;
				tris->indexes[tris->numIndexes++] = first + j - 1;
				tris->indexes[tris->numIndexes++] = first + j;
			}
		}
	}
}

/*
====================
idGlassBits::HasGlint

	They add up, and where hundreds lie on a window sill it would be a white bar. In a heap only a few
	catch the light.
====================
*/
bool idGlassBits::HasGlint( const glassBit_t &bit ) {
	return ( bit.checkTime != 0 || ( idMath::Ftoi( bit.points[0].z * 4096.0f ) & 3 ) == 0 );
}

/*
====================
idGlassBits::NumGlints
====================
*/
int idGlassBits::NumGlints( void ) const {
	int num = 0;
	for ( int i = 0; i < bits.Num(); i++ ) {
		num += HasGlint( bits[i] );
	}
	return num;
}

/*
====================
idGlassBits::AddGlints

	The longest edge of a bit, 4 vertexes and 12 indexes each.
====================
*/
void idGlassBits::AddGlints( srfTriangles_t *tris, const idVec2 &st, const bool backSides ) const {
	static const int quadIndexes[12] = { 0, 2, 1, 0, 3, 2, 0, 1, 2, 0, 2, 3 };
	const dword color = PackColor( colorWhite );
	for ( int i = 0; i < bits.Num(); i++ ) {
		const glassBit_t &bit = bits[i];
		if ( !HasGlint( bit ) ) {
			continue;
		}
		int edge = 0;
		float longest = 0.0f;
		for ( int j = 0; j < bit.numPoints; j++ ) {
			const float length = ( bit.points[( j + 1 ) % bit.numPoints].ToVec2() - bit.points[j].ToVec2() ).LengthSqr();
			if ( length > longest ) {
				longest = length;
				edge = j;
			}
		}
		const idVec2 a = bit.points[edge].ToVec2();
		const idVec2 b = bit.points[( edge + 1 ) % bit.numPoints].ToVec2();
		idVec2 out( b.y - a.y, a.x - b.x );
		out.Normalize();
		out *= GLINT_HALF_WIDTH;
		const idVec2 corners[4] = { a - out, b - out, b + out, a + out };
		const int first = tris->numVerts;
		for ( int j = 0; j < 4; j++ ) {
			idDrawVert &v = tris->verts[tris->numVerts++];
			v.Clear();
			v.xyz = bit.origin + bit.axis[0] * corners[j].x + bit.axis[1] * corners[j].y;
			v.st = st;
			v.normal = bit.axis[2];
			v.tangents[0] = bit.axis[0];
			v.tangents[1] = bit.axis[1];
			v.SetColor( color );
		}
		for ( int j = 0; j < ( backSides ? 12 : 6 ); j++ ) {
			tris->indexes[tris->numIndexes++] = first + quadIndexes[j];
		}
	}
}

/*
====================
idGlassBits::Save
====================
*/
void idGlassBits::Save( idSaveGame *savefile ) const {
	idSaveBlock block( savefile );
	savefile->WriteBounds( bounds );
	savefile->WriteInt( bits.Num() );
	for ( int i = 0; i < bits.Num(); i++ ) {
		const glassBit_t &bit = bits[i];
		savefile->WriteVec3( bit.origin );
		savefile->WriteMat3( bit.axis );
		savefile->WriteInt( bit.checkTime );
		if ( bit.checkTime != 0 ) {
			savefile->WriteVec3( bit.velocity );
			savefile->WriteVec3( bit.spin );
			savefile->WriteVec3( bit.hitNormal );
			savefile->WriteVec3( bit.checked );
			savefile->WriteShort( bit.bounces );
			savefile->WriteBool( bit.willHit );
		}
		savefile->WriteByte( bit.numPoints );
		for ( int j = 0; j < bit.numPoints; j++ ) {
			savefile->WriteVec4( bit.points[j] );
		}
	}
}

/*
====================
idGlassBits::Restore
====================
*/
void idGlassBits::Restore( idRestoreGame *savefile ) {
	idRestoreBlock block( savefile );
	int num;

	savefile->ReadBounds( bounds );
	savefile->ReadInt( num );
	bits.SetNum( num );
	numMoving = 0;
	for ( int i = 0; i < num; i++ ) {
		glassBit_t &bit = bits[i];
		savefile->ReadVec3( bit.origin );
		savefile->ReadMat3( bit.axis );
		savefile->ReadInt( bit.checkTime );
		bit.velocity.Zero();
		bit.spin.Zero();
		bit.hitNormal.Zero();
		bit.checked = bit.origin;
		bit.bounces = 0;
		bit.willHit = false;
		if ( bit.checkTime != 0 ) {
			savefile->ReadVec3( bit.velocity );
			savefile->ReadVec3( bit.spin );
			savefile->ReadVec3( bit.hitNormal );
			savefile->ReadVec3( bit.checked );
			savefile->ReadShort( bit.bounces );
			savefile->ReadBool( bit.willHit );
			numMoving++;
		}
		savefile->ReadByte( bit.numPoints );
		if ( bit.numPoints > MAX_GLASS_BIT_POINTS ) {
			gameLocal.Error( "idGlassBits::Restore: %d corners", bit.numPoints );
		}
		for ( int j = 0; j < bit.numPoints; j++ ) {
			savefile->ReadVec4( bit.points[j] );
		}
	}
}
