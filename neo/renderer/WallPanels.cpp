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

// The standard headers go first: MSVC cannot compile them after the string macros of idlib.
#include <map>
#include <unordered_map>
#include <string>
#include <utility>
#include <vector>

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "framework/DeclSkin.h"
#include "renderer/ModelManager.h"
#include "renderer/RenderWorld_local.h"
#include "renderer/tr_local.h"
#include "renderer/WallPanels.h"

// Code Modification - Wall Panels: see WallPanels.h

idCVar r_wallPanels( "r_wallPanels", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "put modelled panels in place of flat wall pictures that a mod has panels for (wallpanels/*.txt), used when a level loads" );

namespace {

struct panelDef_t {
	std::string					model;
	std::string					skin;
	float						width, height;
};

// one flat piece of wall with one placement of the picture
struct panelFace_t {
	idVec3						normal;
	idVec3						s, t;		// world vectors along one whole picture
	idVec3						origin;		// where the picture's corner (0,0) is
	std::vector<int>			tris;		// first index of each triangle
	std::vector<idVec2>			st;			// three for each triangle, in this face's picture coordinates
	std::map<std::pair<int, int>, float> covered;	// copy of the picture -> covered part of it
};

std::unordered_map<std::string, panelDef_t>	panelDefs;
std::unordered_map<std::string, idRenderModel *> panelModels;	// this level's scaled copies

const float PANEL_COVERED = 0.995f;		// the level compiler snaps corners a little
const int PANEL_MAX_COPIES = 64;		// pictures along one triangle, against absurd texture coordinates

typedef std::vector<idDrawVert> panelPoly_t;

// keeps the part of the polygon with side * st[axis] >= side * value
void ClipPoly( panelPoly_t &poly, int axis, float value, float side ) {
	panelPoly_t out;
	const int num = (int)poly.size();
	for ( int i = 0; i < num; i++ ) {
		const idDrawVert &a = poly[i], &b = poly[( i + 1 ) % num];
		const float da = ( a.st[axis] - value ) * side, db = ( b.st[axis] - value ) * side;
		if ( da >= 0.0f ) {
			out.push_back( a );
		}
		if ( ( da > 0.0f && db < 0.0f ) || ( da < 0.0f && db > 0.0f ) ) {
			idDrawVert v = a;
			const float f = da / ( da - db );
			v.xyz = a.xyz + ( b.xyz - a.xyz ) * f;
			v.st = a.st + ( b.st - a.st ) * f;
			v.st[axis] = value;
			out.push_back( v );
		}
	}
	poly.swap( out );
}

float PolyArea( const panelPoly_t &poly ) {
	float area = 0.0f;
	for ( size_t i = 0; i < poly.size(); i++ ) {
		const idVec2 &a = poly[i].st, &b = poly[( i + 1 ) % poly.size()].st;
		area += a.x * b.y - b.x * a.y;
	}
	return idMath::Fabs( area ) * 0.5f;
}

void CellRange( const idVec2 *st, int cell[4] ) {
	for ( int k = 0; k < 2; k++ ) {
		cell[k] = (int)floorf( Min( st[0][k], Min( st[1][k], st[2][k] ) ) + 0.002f );
		cell[2 + k] = (int)ceilf( Max( st[0][k], Max( st[1][k], st[2][k] ) ) - 0.002f );
	}
}

panelPoly_t CellPoly( const srfTriangles_t *tri, int index, const idVec2 *st, int x, int y ) {
	panelPoly_t poly( 3 );
	for ( int k = 0; k < 3; k++ ) {
		poly[k] = tri->verts[tri->indexes[index + k]];
		poly[k].st = st[k];
	}
	ClipPoly( poly, 0, (float)x, 1.0f );
	ClipPoly( poly, 0, (float)( x + 1 ), -1.0f );
	ClipPoly( poly, 1, (float)y, 1.0f );
	ClipPoly( poly, 1, (float)( y + 1 ), -1.0f );
	return poly;
}

// the picture's placement on a triangle, false if it is bent, skewed or has no area
bool TrianglePlacement( const srfTriangles_t *tri, int index, panelFace_t &face ) {
	const idDrawVert &a = tri->verts[tri->indexes[index]], &b = tri->verts[tri->indexes[index + 1]], &c = tri->verts[tri->indexes[index + 2]];
	const idVec3 e1 = b.xyz - a.xyz, e2 = c.xyz - a.xyz;
	const idVec2 d1 = b.st - a.st, d2 = c.st - a.st;
	const float det = d1.x * d2.y - d2.x * d1.y;
	idVec3 normal = e2.Cross( e1 );
	if ( idMath::Fabs( det ) < 1e-7f || normal.Normalize() < 1e-4f ) {
		return false;
	}
	// curved surfaces have normals of their own
	if ( a.normal * normal < 0.999f || b.normal * normal < 0.999f || c.normal * normal < 0.999f ) {
		return false;
	}
	face.normal = normal;
	face.s = ( e1 * d2.y - e2 * d1.y ) / det;
	face.t = ( e2 * d1.x - e1 * d2.x ) / det;
	face.origin = a.xyz - face.s * a.st.x - face.t * a.st.y;
	const float s = face.s.Length(), t = face.t.Length();
	return s > 1.0f && t > 1.0f && idMath::Fabs( face.s * face.t ) < 0.02f * s * t;
}

// The scaled copy of a panel's model. The scale is in the vertexes, because an entity's axis has to stay a rotation.
idRenderModel *ScaledModel( const panelDef_t &def, float width, float height, bool mirrored, idList<idRenderModel *> &models ) {
	const idStr name = va( "_panel_%s_%d_%d%s", def.model.c_str(), idMath::FtoiFast( width * 16.0f + 0.5f ), idMath::FtoiFast( height * 16.0f + 0.5f ), mirrored ? "_m" : "" );
	std::unordered_map<std::string, idRenderModel *>::iterator found = panelModels.find( name.c_str() );
	if ( found != panelModels.end() ) {
		return found->second;
	}
	idRenderModel *copy = NULL;
	const idRenderModel *source = renderModelManager->CheckModel( def.model.c_str() );
	if ( source && source->NumSurfaces() > 0 && source->IsDynamicModel() == DM_STATIC ) {
		const float sy = width / def.width, sz = height / def.height, sx = Min( sy, sz );
		copy = renderModelManager->AllocModel();
		copy->InitEmpty( name );
		for ( int i = 0; i < source->NumSurfaces(); i++ ) {
			const modelSurface_t *from = source->Surface( i );
			if ( !from->geometry || !from->geometry->verts || !from->shader || !from->shader->IsDrawn() ) {
				continue;	// a collision hull, the level has its own
			}
			modelSurface_t surf;
			surf.id = copy->NumSurfaces();
			surf.shader = from->shader;
			surf.geometry = R_AllocStaticTriSurf();
			srfTriangles_t *tri = surf.geometry;
			tri->numVerts = from->geometry->numVerts;
			tri->numIndexes = from->geometry->numIndexes;
			R_AllocStaticTriSurfVerts( tri, tri->numVerts );
			R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
			for ( int j = 0; j < tri->numVerts; j++ ) {
				idDrawVert &v = tri->verts[j];
				v = from->geometry->verts[j];
				v.xyz.Set( v.xyz.x * sx, ( mirrored ? def.width - v.xyz.y : v.xyz.y ) * sy, v.xyz.z * sz );
				v.normal.Set( v.normal.x / sx, ( mirrored ? -v.normal.y : v.normal.y ) / sy, v.normal.z / sz );
				v.normal.Normalize();
			}
			for ( int j = 0; j < tri->numIndexes; j += 3 ) {
				tri->indexes[j] = from->geometry->indexes[j];
				tri->indexes[j + 1] = from->geometry->indexes[j + ( mirrored ? 2 : 1 )];
				tri->indexes[j + 2] = from->geometry->indexes[j + ( mirrored ? 1 : 2 )];
			}
			copy->AddSurface( surf );
		}
		copy->FinishSurfaces();
		renderModelManager->AddModel( copy );
		models.Append( copy );
	} else {
		common->Warning( "wall panel model '%s' not found", def.model.c_str() );
	}
	panelModels[name.c_str()] = copy;
	return copy;
}

void ParseFile( const char *fileName ) {
	idLexer src( fileName, LEXFL_NOSTRINGCONCAT | LEXFL_ALLOWPATHNAMES | LEXFL_NOFATALERRORS );
	idToken token;
	while ( src.IsLoaded() && src.ReadToken( &token ) ) {
		idStr material = token;
		material.ToLower();
		panelDef_t def;
		def.width = def.height = 0.0f;
		if ( !src.ExpectTokenString( "{" ) ) {
			return;
		}
		while ( src.ReadToken( &token ) && token != "}" ) {
			idToken value;
			if ( !token.Icmp( "model" ) && src.ReadToken( &value ) ) {
				def.model = value.c_str();
			} else if ( !token.Icmp( "skin" ) && src.ReadToken( &value ) ) {
				def.skin = value.c_str();
			} else if ( !token.Icmp( "size" ) ) {
				def.width = src.ParseFloat();
				def.height = src.ParseFloat();
			} else {
				src.Warning( "unknown wall panel keyword '%s'", token.c_str() );
			}
		}
		if ( def.model.empty() ) {
			src.Warning( "wall panel '%s' has no model", material.c_str() );
			continue;
		}
		panelDefs.insert( std::make_pair( std::string( material.c_str() ), def ) );	// the first one wins, as with materials
	}
}

}	// namespace

bool R_WallPanels_BeginMap( void ) {
	panelDefs.clear();
	panelModels.clear();
	if ( !r_wallPanels.GetBool() ) {
		return false;
	}
	idFileList *files = fileSystem->ListFiles( "wallpanels", ".txt", true, true );
	for ( int i = 0; i < files->GetNumFiles(); i++ ) {
		ParseFile( files->GetFile( i ) );
	}
	fileSystem->FreeFileList( files );
	return !panelDefs.empty();
}

void R_WallPanels_Replace( const idMaterial *material, srfTriangles_t *&tri, int area, idList<wallPanel_t> &panels, idList<idRenderModel *> &models ) {
	if ( panelDefs.empty() || !material || !tri || tri->numIndexes < 3 ) {
		return;
	}
	idStr name = material->GetName();
	name.ToLower();
	std::unordered_map<std::string, panelDef_t>::iterator found = panelDefs.find( name.c_str() );
	if ( found == panelDefs.end() ) {
		return;
	}
	panelDef_t &def = found->second;
	if ( def.width <= 0.0f || def.height <= 0.0f ) {
		const idRenderModel *source = renderModelManager->CheckModel( def.model.c_str() );
		if ( !source ) {
			return;
		}
		const idBounds bounds = source->Bounds();
		def.width = Max( bounds[1].y, 1.0f );
		def.height = Max( bounds[1].z, 1.0f );
	}

	// gather the triangles that lie in one plane and continue the same picture
	std::vector<panelFace_t> faces;
	std::vector<int> triFace( tri->numIndexes / 3, -1 );
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		panelFace_t face;
		if ( !TrianglePlacement( tri, i, face ) ) {
			continue;
		}
		int k;
		idVec2 shift( 0.0f, 0.0f );
		for ( k = 0; k < (int)faces.size(); k++ ) {
			const panelFace_t &f = faces[k];
			const idVec3 apart = face.origin - f.origin;
			if ( f.normal * face.normal < 0.9999f || idMath::Fabs( apart * f.normal ) > 0.05f + 1e-4f * apart.Length()
				|| ( f.s - face.s ).LengthSqr() > Square( 0.004f * f.s.Length() ) || ( f.t - face.t ).LengthSqr() > Square( 0.004f * f.t.Length() ) ) {
				continue;
			}
			// the level compiler moves texture coordinates by whole pictures from one triangle to the next. Measured at the
			// triangle, because the pictures' origins can be far away and would multiply the rounding.
			const idDrawVert &v = tri->verts[tri->indexes[i]];
			const idVec3 p = v.xyz - f.origin;
			const idVec2 here( p * f.s / f.s.LengthSqr(), p * f.t / f.t.LengthSqr() );
			shift.Set( idMath::Rint( here.x - v.st.x ), idMath::Rint( here.y - v.st.y ) );
			if ( idMath::Fabs( here.x - v.st.x - shift.x ) < 0.01f && idMath::Fabs( here.y - v.st.y - shift.y ) < 0.01f ) {
				break;
			}
		}
		if ( k == (int)faces.size() ) {
			shift.Zero();
			// count from this triangle's own copy of the picture, so that the numbers stay small
			const idVec2 &st = tri->verts[tri->indexes[i]].st;
			shift.Set( -floorf( st.x ), -floorf( st.y ) );
			face.origin -= face.s * shift.x + face.t * shift.y;
			faces.push_back( face );
		}
		panelFace_t &f = faces[k];
		triFace[i / 3] = k;
		f.tris.push_back( i );
		idVec2 st[3];
		for ( int j = 0; j < 3; j++ ) {
			st[j] = tri->verts[tri->indexes[i + j]].st + shift;
			f.st.push_back( st[j] );
		}
		int cell[4];
		CellRange( st, cell );
		if ( cell[2] - cell[0] > PANEL_MAX_COPIES || cell[3] - cell[1] > PANEL_MAX_COPIES ) {
			continue;
		}
		for ( int x = cell[0]; x < cell[2]; x++ ) {
			for ( int y = cell[1]; y < cell[3]; y++ ) {
				f.covered[std::make_pair( x, y )] += PolyArea( CellPoly( tri, i, st, x, y ) );
			}
		}
	}

	// place a panel on every whole copy
	bool any = false;
	for ( size_t k = 0; k < faces.size(); k++ ) {
		panelFace_t &f = faces[k];
		const float width = f.s.Length(), height = f.t.Length();
		const float stretch = ( width / def.width ) / ( height / def.height );
		for ( std::map<std::pair<int, int>, float>::iterator it = f.covered.begin(); it != f.covered.end(); ) {
			idRenderModel *model = NULL;
			const idVec3 s = f.s / width, up = f.t / -height;
			const bool mirrored = f.normal.Cross( s ) * up < 0.0f;
			// a second wall in the same place would count twice
			if ( it->second > PANEL_COVERED && it->second < 2.0f - PANEL_COVERED && stretch > 0.5f && stretch < 2.0f ) {
				model = ScaledModel( def, width, height, mirrored, models );
			}
			if ( !model ) {
				it = f.covered.erase( it );
				continue;
			}
			wallPanel_t p;
			p.model = model;
			p.skin = def.skin.empty() ? NULL : declManager->FindSkin( def.skin.c_str() );
			p.area = area;
			p.axis = idMat3( f.normal, mirrored ? -s : s, up );
			p.origin = f.origin + f.s * (float)( it->first.first + ( mirrored ? 1 : 0 ) ) + f.t * (float)( it->first.second + 1 );
			panels.Append( p );
			any = true;
			++it;
		}
	}
	if ( !any ) {
		return;
	}

	// take the replaced copies out of the flat wall, cutting triangles that reach over their edges
	std::vector<idDrawVert> verts;
	std::vector<glIndex_t> indexes;
	std::vector<int> moved( tri->numVerts, -1 );
	std::vector<int> number( faces.size(), 0 );
	for ( int i = 0; i + 2 < tri->numIndexes; i += 3 ) {
		const int k = triFace[i / 3];
		const idVec2 *st = NULL;
		bool cut = false;
		int cell[4] = { 0, 0, 0, 0 };
		if ( k >= 0 ) {
			st = &faces[k].st[3 * number[k]++];
			CellRange( st, cell );
			for ( std::map<std::pair<int, int>, float>::iterator it = faces[k].covered.begin(); it != faces[k].covered.end() && !cut; ++it ) {
				cut = it->first.first >= cell[0] && it->first.first < cell[2] && it->first.second >= cell[1] && it->first.second < cell[3];
			}
		}
		if ( !cut ) {
			for ( int j = 0; j < 3; j++ ) {
				const int v = tri->indexes[i + j];
				if ( moved[v] < 0 ) {
					moved[v] = (int)verts.size();
					verts.push_back( tri->verts[v] );
				}
				indexes.push_back( moved[v] );
			}
			continue;
		}
		const idVec2 back = tri->verts[tri->indexes[i]].st - st[0];
		for ( int x = cell[0]; x < cell[2]; x++ ) {
			for ( int y = cell[1]; y < cell[3]; y++ ) {
				if ( faces[k].covered.find( std::make_pair( x, y ) ) != faces[k].covered.end() ) {
					continue;
				}
				const panelPoly_t poly = CellPoly( tri, i, st, x, y );
				if ( poly.size() < 3 || PolyArea( poly ) < 1e-5f ) {
					continue;
				}
				const int first = (int)verts.size();
				for ( size_t j = 0; j < poly.size(); j++ ) {
					verts.push_back( poly[j] );
					verts.back().st += back;
					if ( j >= 2 ) {
						indexes.push_back( first );
						indexes.push_back( first + (int)j - 1 );
						indexes.push_back( first + (int)j );
					}
				}
			}
		}
	}
	const bool mapGeometry = tri->mapGeometry;
	R_FreeStaticTriSurf( tri );
	tri = NULL;
	if ( !indexes.empty() ) {
		tri = R_AllocStaticTriSurf();
		tri->mapGeometry = mapGeometry;
		tri->numVerts = (int)verts.size();
		tri->numIndexes = (int)indexes.size();
		R_AllocStaticTriSurfVerts( tri, tri->numVerts );
		R_AllocStaticTriSurfIndexes( tri, tri->numIndexes );
		memcpy( (void *)tri->verts, (const void *)verts.data(), tri->numVerts * sizeof( tri->verts[0] ) );
		memcpy( tri->indexes, indexes.data(), tri->numIndexes * sizeof( tri->indexes[0] ) );
	}
}

void R_WallPanels_EndMap( const idList<wallPanel_t> &panels ) {
	if ( panels.Num() ) {
		common->Printf( "Wall panels: %d walls replaced, %d sizes of panels\n", panels.Num(), (int)panelModels.size() );
	}
	panelDefs.clear();
	panelModels.clear();
}
// End of Code Modification - Wall Panels
