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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

/*
===============================================================================

	A joint as rotation and position (idJointQuat, for blending) or as a matrix (idJointMat, for skinning).

===============================================================================
*/

#include "sys/platform.h"

#include "idlib/geometry/JointTransform.h"

/*
=============
idJointMat::ToJointQuat
=============
*/
idJointQuat idJointMat::ToJointQuat( void ) const {
	idJointQuat	jq;
	float		trace;
	float		s;
	float		t;
	int	i;
	int			j;
	int			k;

	static int	next[3] = { 1, 2, 0 };

	trace = mat[0 * 4 + 0] + mat[1 * 4 + 1] + mat[2 * 4 + 2];

	if ( trace > 0.0f ) {

		t = trace + 1.0f;
		s = idMath::InvSqrt( t ) * 0.5f;

		jq.q[3] = s * t;
		jq.q[0] = ( mat[1 * 4 + 2] - mat[2 * 4 + 1] ) * s;
		jq.q[1] = ( mat[2 * 4 + 0] - mat[0 * 4 + 2] ) * s;
		jq.q[2] = ( mat[0 * 4 + 1] - mat[1 * 4 + 0] ) * s;

	} else {

		i = 0;
		if ( mat[1 * 4 + 1] > mat[0 * 4 + 0] ) {
			i = 1;
		}
		if ( mat[2 * 4 + 2] > mat[i * 4 + i] ) {
			i = 2;
		}
		j = next[i];
		k = next[j];

		t = ( mat[i * 4 + i] - ( mat[j * 4 + j] + mat[k * 4 + k] ) ) + 1.0f;
		s = idMath::InvSqrt( t ) * 0.5f;

		jq.q[i] = s * t;
		jq.q[3] = ( mat[j * 4 + k] - mat[k * 4 + j] ) * s;
		jq.q[j] = ( mat[i * 4 + j] + mat[j * 4 + i] ) * s;
		jq.q[k] = ( mat[i * 4 + k] + mat[k * 4 + i] ) * s;
	}

	jq.t[0] = mat[0 * 4 + 3];
	jq.t[1] = mat[1 * 4 + 3];
	jq.t[2] = mat[2 * 4 + 3];

	return jq;
}

// Code Modification - Joint Blending
/*
=============
idJointDualQuat::Set
=============
*/
void idJointDualQuat::Set( const idJointMat &joint ) {
	const float *m = joint.ToFloatPtr();
	const float trace = m[0 * 4 + 0] + m[1 * 4 + 1] + m[2 * 4 + 2];
	float s;

	if ( trace > 0.0f ) {
		s = idMath::InvSqrt( trace + 1.0f ) * 0.5f;
		real.w = s * ( trace + 1.0f );
		real.x = ( m[2 * 4 + 1] - m[1 * 4 + 2] ) * s;
		real.y = ( m[0 * 4 + 2] - m[2 * 4 + 0] ) * s;
		real.z = ( m[1 * 4 + 0] - m[0 * 4 + 1] ) * s;
	} else {
		static const int next[3] = { 1, 2, 0 };
		int i = 0;
		if ( m[1 * 4 + 1] > m[0 * 4 + 0] ) {
			i = 1;
		}
		if ( m[2 * 4 + 2] > m[i * 4 + i] ) {
			i = 2;
		}
		const int j = next[i];
		const int k = next[j];
		const float t = ( m[i * 4 + i] - ( m[j * 4 + j] + m[k * 4 + k] ) ) + 1.0f;
		if ( t < 1e-6f ) {
			real.Zero();
			dual.Zero();
			return;
		}
		s = idMath::InvSqrt( t ) * 0.5f;
		real[i] = s * t;
		real.w = ( m[k * 4 + j] - m[j * 4 + k] ) * s;
		real[j] = ( m[j * 4 + i] + m[i * 4 + j] ) * s;
		real[k] = ( m[k * 4 + i] + m[i * 4 + k] ) * s;
	}

	// The matrix of a joint is a rotation, and then this is a unit quaternion. The game shrinks some joints to
	// hide a part of a body: those have no rotation to average.
	if ( idMath::Fabs( real * real - 1.0f ) > 0.01f ) {
		real.Zero();
		dual.Zero();
		return;
	}

	const idVec3 t( m[0 * 4 + 3] * 0.5f, m[1 * 4 + 3] * 0.5f, m[2 * 4 + 3] * 0.5f );
	const idVec3 &r = real.ToVec3();
	dual.ToVec3() = real.w * t + t.Cross( r );
	dual.w = -( t * r );
}

/*
=============
idJointDualQuat::BlendOffset

A vertex between an upper and a lower arm is the average of where each of the two bones would carry it. That
average lies on the straight line between two points of a circle around the elbow, so the further the elbow
bends or the wrist twists, the closer the skin comes to the bone. Averaging the two motions instead keeps the
vertex on the circle.
=============
*/
idVec3 idJointDualQuat::BlendOffset( const idJointDualQuat *skin, const idJointMat *joints, const idVec4 *weights, const int *index, const int numWeights ) {
	// A rotation has two quaternions, q and -q, and their average with another one differs. All use the half
	// that the weighted joint nearest to the root is in; the vertexes around a joint agree on that one.
	int base = -1;
	for ( int i = 0; i < numWeights; i++ ) {
		if ( weights[i].w > 1e-6f && ( base < 0 || index[i * 2] < index[base * 2] ) ) {
			base = i;
		}
	}
	if ( base < 0 ) {
		return vec3_origin;
	}
	const int baseJoint = index[base * 2] / (int)sizeof( idJointMat );
	const idJointDualQuat &first = skin[baseJoint];

	// where the vertex was when the weights were made
	idVec4 offset = weights[base] * ( 1.0f / weights[base].w );
	const idVec3 rest = first.Untransform( joints[baseJoint] * offset );

	idJointDualQuat sum;
	sum.real.Zero();
	sum.dual.Zero();
	idVec3 linear = vec3_origin;
	float total = 0.0f;
	for ( int i = 0; i < numWeights; i++ ) {
		const float w = weights[i].w;
		if ( w <= 1e-6f ) {
			continue;		// too small to tell where it has the vertex
		}
		const idJointDualQuat &joint = skin[ index[i * 2] / (int)sizeof( idJointMat ) ];
		const float side = joint.real * first.real;
		if ( joint.real * joint.real == 0.0f ) {
			return vec3_origin;
		}
		linear += w * ( joint * rest );
		total += w;
		const float s = side < 0.0f ? -w : w;
		sum.real += s * joint.real;
		sum.dual += s * joint.dual;
	}
	const float length = sum.real * sum.real;
	if ( length < 1e-12f ) {
		return vec3_origin;
	}
	const float scale = idMath::InvSqrt( length );
	sum.real *= scale;
	sum.dual *= scale;
	return total * ( sum * rest ) - linear;
}
// End of Code Modification - Joint Blending
