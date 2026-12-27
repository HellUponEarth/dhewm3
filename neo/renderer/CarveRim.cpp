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

#include "idlib/math/Matrix.h"
#include "idlib/bv/Bounds.h"
#include "idlib/containers/List.h"

#include "renderer/CarveMesh.h"

// Weapon wounds: the skin around a hole, burnt, peppered or bruised by the weapon that made it.

carveLook_t idCarveModel::looks[MAX_CARVE_LOOKS];

/*
=====================
idCarveModel::AddRim

Copies the triangles around the hole into a mesh with the decal of its look. The copies have the weights of the
originals, so they lie exactly on them in every pose. The decal is mapped by the distance from the middle of the hole,
not flat along the shot, or it would be smeared down the side of an arm.
=====================
*/
void idCarveModel::AddRim( const carveHole_t &hole ) {
	if ( hole.look <= 0 || hole.look >= MAX_CARVE_LOOKS || !looks[hole.look].rim ) {
		return;
	}
	const float size = Max( looks[hole.look].rimSize, 1.1f );
	const idMat3 inverse = hole.axis.Transpose();
	// one picture for all of them, so at least it is turned
	const float turn = ( hole.seed % 628 ) * 0.01f;
	const float c = idMath::Cos( turn ), s = idMath::Sin( turn );
	idCarveMesh *rim = NULL;
	const int numMeshes = meshes.Num();		// FleshMesh can add one
	for ( int m = 0; m < numMeshes; m++ ) {
		const idCarveMesh &mesh = *meshes[m];
		if ( mesh.kind != CARVE_SKIN || !mesh.capped || mesh.whole != CARVE_WHOLE_NO || mesh.tris.Num() == 0 ) {
			continue;
		}
		const int numVerts = mesh.NumVerts();
		idList<idVec2> st;
		idList<float> dist;
		idList<int> copy;
		st.SetNum( numVerts );
		dist.SetNum( numVerts );
		copy.SetNum( numVerts );
		for ( int v = 0; v < numVerts; v++ ) {
			const idVec3 at = ( VertPos( mesh, v ) - hole.center ) * inverse;
			const idVec3 unit( at.x / hole.extents.x, at.y / hole.extents.y, at.z / hole.extents.z );
			dist[v] = unit.Length() / hole.Lobe( unit.y, unit.z );
			idVec2 around( unit.y, unit.z );
			around.Normalize();
			st[v] = idVec2( around.x * c - around.y * s, around.x * s + around.y * c ) * ( dist[v] * 0.5f / size ) + idVec2( 0.5f, 0.5f );
			copy[v] = -1;
		}
		for ( int t = 0; t < mesh.tris.Num(); t += 3 ) {
			const int *tri = &mesh.tris[t];
			if ( Min( dist[ tri[0] ], Min( dist[ tri[1] ], dist[ tri[2] ] ) ) > size ) {
				continue;
			}
			if ( !rim ) {
				rim = FleshMesh( CARVE_RIM, hole.look );
			}
			for ( int i = 0; i < 3; i++ ) {
				const int v = tri[i];
				if ( copy[v] < 0 ) {
					copy[v] = rim->AddVert( st[v], &mesh.weights[ mesh.firstWeight[v] ], mesh.firstWeight[v + 1] - mesh.firstWeight[v] );
				}
				rim->tris.Append( copy[v] );
			}
		}
	}
}
