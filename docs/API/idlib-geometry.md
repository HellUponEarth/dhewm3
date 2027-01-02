# idlib-geometry

Made by tools/api/api.py, see [README](README.md).

## neo/idlib/geometry/DrawVert.cpp

- method `void idDrawVert::Normalize( void )`

## neo/idlib/geometry/DrawVert.h

- class `class idDrawVert` Draw Vertex.
- method `dword idDrawVert::GetColor( void ) const`
- method `float &idDrawVert::operator[]( const int index )`
- method `float idDrawVert::operator[]( const int index ) const`
- method `void idDrawVert::Clear( void )`
- method `void idDrawVert::Lerp( const idDrawVert &a, const idDrawVert &b, const float f )`
- method `void idDrawVert::LerpAll( const idDrawVert &a, const idDrawVert &b, const float f )`
- method `void idDrawVert::Set2D( float x, float y, float s, float t )` a vertex of a flat picture in a GUI, facing the viewer; leaves the color alone
- method `void idDrawVert::SetColor( dword color )`
- member `byte[4] idDrawVert::color`
- member `idVec2 idDrawVert::st`
- member `idVec3 idDrawVert::normal`
- member `idVec3 idDrawVert::xyz`
- member `idVec3[2] idDrawVert::tangents`

## neo/idlib/geometry/JointTransform.cpp

- method `static idVec3 idJointDualQuat::BlendOffset( const idJointDualQuat *skin, const idJointMat *joints, const idVec4 *weights, const int *index, const int numWeights )` A vertex between an upper and a lower arm is the average of where each of the two bones would carry it. That average lies on the straight line between two points of a circle around the elbow, so the further the elbow bends or the wrist twists, the closer the skin comes to the bone. Averaging the two motions instead keeps the vertex on the circle.
- method `void idJointDualQuat::Set( const idJointMat &joint )` a scaled or sheared joint gets all zeros
- method `idJointQuat idJointMat::ToJointQuat( void ) const`

## neo/idlib/geometry/JointTransform.h

- class `class idJointDualQuat` Joint Dual Quaternion A rotation and a translation that can be averaged without the result shrinking: the weighted sum of two joint matrices is no rotation any more, which is why a twisted wrist pinches and a bent elbow loses its volume. The sum of two dual quaternions, made unit length again, still is one. Rotates like the matrix it was made from, that is the other way round than idQuat. ...
- method `idVec3 idJointDualQuat::Untransform( const idVec3 &v ) const`
- method `idVec3 idJointDualQuat::operator*( const idVec3 &v ) const` rotate and translate
- member `idVec4 idJointDualQuat::dual` half the translation times the rotation
- member `idVec4 idJointDualQuat::real` the rotation: x, y, z, w. All zero = a joint that only blends linearly
- class `class idJointMat` Joint Matrix idMat3 m; idVec3 t; m[0][0], m[1][0], m[2][0], t[0] m[0][1], m[1][1], m[2][1], t[1] m[0][2], m[1][2], m[2][2], t[2]
- method `bool idJointMat::Compare( const idJointMat &a ) const` exact compare, no epsilon
- method `bool idJointMat::Compare( const idJointMat &a, const float epsilon ) const` compare with epsilon
- method `bool idJointMat::operator!=( const idJointMat &a ) const` exact compare, no epsilon
- method `bool idJointMat::operator==( const idJointMat &a ) const` exact compare, no epsilon
- method `const float *idJointMat::ToFloatPtr( void ) const`
- method `float *idJointMat::ToFloatPtr( void )`
- method `idJointMat &idJointMat::operator*=( const idJointMat &a )` transform
- method `idJointMat &idJointMat::operator/=( const idJointMat &a )` untransform
- method `idMat3 idJointMat::ToMat3( void ) const`
- method `idVec3 idJointMat::ToVec3( void ) const`
- method `idVec3 idJointMat::operator*( const idVec3 &v ) const` only rotate
- method `idVec3 idJointMat::operator*( const idVec4 &v ) const` rotate and translate
- method `void idJointMat::SetRotation( const idMat3 &m )`
- method `void idJointMat::SetTranslation( const idVec3 &t )`
- member `float[12] idJointMat::mat`
- class `class idJointQuat` Joint Quaternion
- member `idQuat idJointQuat::q`
- member `idVec3 idJointQuat::t`

## neo/idlib/geometry/Surface.cpp

- function `int UpdateVertexIndex( int[2] vertexIndexNum, int *vertexRemap, int *vertexCopyIndex, int vertNum )`
- method `bool idSurface::ClipInPlace( const idPlane &plane, const float epsilon, const bool keepOn )` cuts off the part at the back side of the plane, returns true if some part was at the front if there is nothing at the front the number of points is set to zero
- method `bool idSurface::IsClosed( void ) const` returns true if the surface is closed
- method `bool idSurface::IsConnected( void ) const` returns true if each triangle can be reached from any other triangle by a traversal
- method `bool idSurface::IsPolytope( const float epsilon ) const` returns true if the surface is a convex hull
- method `bool idSurface::LineIntersection( const idVec3 &start, const idVec3 &end, bool backFaceCull ) const` returns true if the line intersects one of the surface triangles
- method `bool idSurface::RayIntersection( const idVec3 &start, const idVec3 &dir, float &scale, bool backFaceCull ) const` intersection point is start + dir * scale
- method `float idSurface::PlaneDistance( const idPlane &plane ) const`
- method `int idSurface::FindEdge( int v1, int v2 ) const`
- method `int idSurface::PlaneSide( const idPlane &plane, const float epsilon ) const`
- method `int idSurface::Split( const idPlane &plane, const float epsilon, idSurface **front, idSurface **back, int *frontOnPlaneEdges, int *backOnPlaneEdges ) const` splits the surface into a front and back surface, the surface itself stays unchanged frontOnPlaneEdges and backOnPlaneEdges optionally store the indexes to the edges that lay on the split plane returns a SIDE_?
- method `void idSurface::GenerateEdgeIndexes( void )` Assumes each edge is shared by at most two triangles.

## neo/idlib/geometry/Surface.h

- typedef `typedef struct surfaceEdge_s surfaceEdge_t` Surface base class. A surface is tesselated to a triangle mesh with each edge shared by at most two triangles.
- class `class idSurface`
- method `const idDrawVert &idSurface::operator[]( const int index ) const`
- method `const idDrawVert *idSurface::GetVertices( void ) const`
- method `const int *idSurface::GetEdgeIndexes( void ) const`
- method `const int *idSurface::GetIndexes( void ) const`
- method `const surfaceEdge_t *idSurface::GetEdges( void ) const`
- method `idDrawVert &idSurface::operator[]( const int index )`
- method `idSurface &idSurface::operator+=( const idSurface &surf )`
- method `idSurface::idSurface( const idDrawVert *verts, const int numVerts, const int *indexes, const int numIndexes )`
- method `idSurface::idSurface( const idSurface &surf )`
- method `idSurface::idSurface( void )`
- method `idSurface::~idSurface( void )`
- method `int idSurface::GetNumIndexes( void ) const`
- method `int idSurface::GetNumVertices( void ) const`
- method `void idSurface::Clear( void )`
- method `void idSurface::RotateSelf( const idMat3 &rotation )`
- method `void idSurface::SwapTriangles( idSurface &surf )`
- method `void idSurface::TranslateSelf( const idVec3 &translation )`
- member `idList<idDrawVert> idSurface::verts` vertices
- member `idList<int> idSurface::edgeIndexes` 3 references to edges for each triangle, may be negative for reversed edge
- member `idList<int> idSurface::indexes` 3 references to vertices for each triangle
- member `idList<surfaceEdge_t> idSurface::edges` edges
- struct `struct surfaceEdge_s` Surface base class. A surface is tesselated to a triangle mesh with each edge shared by at most two triangles.
- member `int[2] surfaceEdge_s::tris` edge triangles
- member `int[2] surfaceEdge_s::verts` edge vertices always with ( verts[0] &lt; verts[1] )

## neo/idlib/geometry/Surface_Patch.cpp

- macro `#define COPLANAR_EPSILON` idSurface_Patch::GenerateNormals Handles all the complicated wrapping and degenerate cases Expects a Not expanded patch.
- method `void idSurface_Patch::Collapse( void )` move all points to the start of the verts buffer
- method `void idSurface_Patch::Expand( void )` space points out over maxWidth * maxHeight buffer
- method `void idSurface_Patch::GenerateIndexes( void )` generate triangle indexes
- method `void idSurface_Patch::GenerateNormals( void )` Handles all the complicated wrapping and degenerate cases Expects a Not expanded patch.
- method `void idSurface_Patch::LerpVert( const idDrawVert &a, const idDrawVert &b, idDrawVert &out ) const` lerp point from two patch point
- method `void idSurface_Patch::ProjectPointOntoVector( const idVec3 &point, const idVec3 &vStart, const idVec3 &vEnd, idVec3 &vProj )` project a point onto a vector to calculate maximum curve error
- method `void idSurface_Patch::PutOnCurve( void )` put the approximation points on the curve
- method `void idSurface_Patch::RemoveLinearColumnsRows( void )` remove columns and rows with all points on one line
- method `void idSurface_Patch::ResizeExpanded( int height, int width )` resize verts buffer
- method `void idSurface_Patch::SampleSinglePatch( const idDrawVert[3][3] ctrl, int baseCol, int baseRow, int width, int horzSub, int vertSub, idDrawVert *outVerts ) const`
- method `void idSurface_Patch::SampleSinglePatchPoint( const idDrawVert[3][3] ctrl, float u, float v, idDrawVert *out ) const` sample a single 3x3 patch
- method `void idSurface_Patch::SetSize( int patchWidth, int patchHeight )`
- method `void idSurface_Patch::Subdivide( float maxHorizontalError, float maxVerticalError, float maxLength, bool genNormals )` subdivide the patch mesh based on error
- method `void idSurface_Patch::SubdivideExplicit( int horzSubdivisions, int vertSubdivisions, bool genNormals, bool removeLinear )` subdivide the patch up to an explicit number of horizontal and vertical subdivisions

## neo/idlib/geometry/Surface_Patch.h

- class `class idSurface_Patch : idSurface` Bezier patch surface.
- method `idSurface_Patch::idSurface_Patch( const idSurface_Patch &patch )`
- method `idSurface_Patch::idSurface_Patch( int maxPatchWidth, int maxPatchHeight )`
- method `idSurface_Patch::idSurface_Patch( void )`
- method `idSurface_Patch::~idSurface_Patch( void )`
- method `int idSurface_Patch::GetHeight( void ) const`
- method `int idSurface_Patch::GetWidth( void ) const`
- member `bool idSurface_Patch::expanded` true if vertices are spaced out
- member `int idSurface_Patch::height` height of patch
- member `int idSurface_Patch::maxHeight` maximum height allocated for
- member `int idSurface_Patch::maxWidth` maximum width allocated for
- member `int idSurface_Patch::width` width of patch

## neo/idlib/geometry/Surface_SweptSpline.cpp

- method `void idSurface_SweptSpline::GetFrame( const idMat3 &previousFrame, const idVec3 dir, idMat3 &newFrame )`
- method `void idSurface_SweptSpline::SetSpline( idCurve_Spline<idVec4> *spline )`
- method `void idSurface_SweptSpline::SetSweptCircle( const float radius )` Sets the swept spline to a NURBS circle.
- method `void idSurface_SweptSpline::SetSweptSpline( idCurve_Spline<idVec4> *sweptSpline )`
- method `void idSurface_SweptSpline::Tessellate( const int splineSubdivisions, const int sweptSplineSubdivisions )` tesselate the surface

## neo/idlib/geometry/Surface_SweptSpline.h

- class `class idSurface_SweptSpline : idSurface` Swept Spline surface.
- method `idSurface_SweptSpline::idSurface_SweptSpline( void )`
- method `idSurface_SweptSpline::~idSurface_SweptSpline( void )`
- method `void idSurface_SweptSpline::Clear( void )`
- member `idCurve_Spline<idVec4> *idSurface_SweptSpline::spline`
- member `idCurve_Spline<idVec4> *idSurface_SweptSpline::sweptSpline`

## neo/idlib/geometry/TraceModel.cpp

- typedef `typedef struct polygonIntegrals_s polygonIntegrals_t`
- typedef `typedef struct projectionIntegrals_s projectionIntegrals_t` credits to Brian Mirtich for his paper "Fast and Accurate Computation of Polyhedral Mass Properties"
- typedef `typedef struct volumeIntegrals_s volumeIntegrals_t`
- macro `#define SHARP_EDGE_DOT` idTraceModel::GenerateEdgeNormals
- method `bool idTraceModel::Compare( const idTraceModel &trm ) const` compare
- method `float idTraceModel::GetPolygonArea( int polyNum ) const` get the area of one of the polygons
- method `int idTraceModel::GenerateEdgeNormals( void )` generate edge normals
- method `int idTraceModel::GetOrderedSilhouetteEdges( const int[33] edgeIsSilEdge, int[32] silEdges ) const`
- method `int idTraceModel::GetParallelProjectionSilhouetteEdges( const idVec3 &projectionDir, int[32] silEdges ) const`
- method `int idTraceModel::GetProjectionSilhouetteEdges( const idVec3 &projectionOrigin, int[32] silEdges ) const` get the silhouette edges
- method `void idTraceModel::GetMassProperties( const float density, float &mass, idVec3 &centerOfMass, idMat3 &inertiaTensor ) const` calculate mass properties assuming an uniform density
- method `void idTraceModel::InitBone( void )` Initialize size independent bone.
- method `void idTraceModel::InitBox( void )` Initialize size independent box.
- method `void idTraceModel::InitDodecahedron( void )` Initialize size independent dodecahedron.
- method `void idTraceModel::InitOctahedron( void )` Initialize size independent octahedron.
- method `void idTraceModel::PolygonIntegrals( int polyNum, int a, int b, int c, struct polygonIntegrals_s &integrals ) const`
- method `void idTraceModel::ProjectionIntegrals( int polyNum, int a, int b, struct projectionIntegrals_s &integrals ) const`
- method `void idTraceModel::Rotate( const idMat3 &rotation )` rotate the trm
- method `void idTraceModel::SetupBone( const float length, const float width )` The origin is placed at the center of the bone.
- method `void idTraceModel::SetupBox( const float size )` The origin is placed at the center of the cube.
- method `void idTraceModel::SetupBox( const idBounds &boxBounds )` axial box
- method `void idTraceModel::SetupCone( const float height, const float width, const int numSides )` The origin is placed at the apex of the cone.
- method `void idTraceModel::SetupCone( const idBounds &coneBounds, const int numSides )` cone approximation
- method `void idTraceModel::SetupCylinder( const float height, const float width, const int numSides )` The origin is placed at the center of the cylinder.
- method `void idTraceModel::SetupCylinder( const idBounds &cylBounds, const int numSides )` cylinder approximation
- method `void idTraceModel::SetupDodecahedron( const float size )` The origin is placed at the center of the octahedron.
- method `void idTraceModel::SetupDodecahedron( const idBounds &dodBounds )` dodecahedron
- method `void idTraceModel::SetupOctahedron( const float size )` The origin is placed at the center of the octahedron.
- method `void idTraceModel::SetupOctahedron( const idBounds &octBounds )` octahedron
- method `void idTraceModel::SetupPolygon( const idVec3 *v, const int count )` arbitrary convex polygon
- method `void idTraceModel::SetupPolygon( const idWinding &w )`
- method `void idTraceModel::Shrink( const float m )` shrink the model m units on all sides
- method `void idTraceModel::Translate( const idVec3 &translation )` translate the trm
- method `void idTraceModel::VolumeFromPolygon( idTraceModel &trm, float thickness ) const`
- method `void idTraceModel::VolumeIntegrals( struct volumeIntegrals_s &integrals ) const`
- struct `struct polygonIntegrals_s`
- member `float polygonIntegrals_s::Fa`
- member `float polygonIntegrals_s::Faa`
- member `float polygonIntegrals_s::Faaa`
- member `float polygonIntegrals_s::Faab`
- member `float polygonIntegrals_s::Fb`
- member `float polygonIntegrals_s::Fbb`
- member `float polygonIntegrals_s::Fbbb`
- member `float polygonIntegrals_s::Fbbc`
- member `float polygonIntegrals_s::Fc`
- member `float polygonIntegrals_s::Fcc`
- member `float polygonIntegrals_s::Fcca`
- member `float polygonIntegrals_s::Fccc`
- struct `struct projectionIntegrals_s` credits to Brian Mirtich for his paper "Fast and Accurate Computation of Polyhedral Mass Properties"
- member `float projectionIntegrals_s::P1`
- member `float projectionIntegrals_s::Pa`
- member `float projectionIntegrals_s::Paa`
- member `float projectionIntegrals_s::Paaa`
- member `float projectionIntegrals_s::Paab`
- member `float projectionIntegrals_s::Pab`
- member `float projectionIntegrals_s::Pabb`
- member `float projectionIntegrals_s::Pb`
- member `float projectionIntegrals_s::Pbb`
- member `float projectionIntegrals_s::Pbbb`
- struct `struct volumeIntegrals_s`
- member `float volumeIntegrals_s::T0`
- member `idVec3 volumeIntegrals_s::T1`
- member `idVec3 volumeIntegrals_s::T2`
- member `idVec3 volumeIntegrals_s::TP`

## neo/idlib/geometry/TraceModel.h

- enum `enum traceModel_t` trace model type
- typedef `typedef enum traceModel_t traceModel_t` trace model type
- typedef `typedef idVec3 traceModelVert_t`
- typedef `typedef struct traceModelEdge_t traceModelEdge_t`
- typedef `typedef struct traceModelPoly_t traceModelPoly_t`
- constant `TRM_BONE = 6` two tetrahedrons attached to each other
- constant `TRM_BOX = 1` box
- constant `TRM_CONE = 5` cone approximation
- constant `TRM_CUSTOM = 9` loaded from map model or ASE/LWO
- constant `TRM_CYLINDER = 4` cylinder approximation
- constant `TRM_DODECAHEDRON = 3` dodecahedron
- constant `TRM_INVALID = 0` invalid trm
- constant `TRM_OCTAHEDRON = 2` octahedron
- constant `TRM_POLYGON = 7` arbitrary convex polygon
- constant `TRM_POLYGONVOLUME = 8` volume for arbitrary convex polygon
- macro `#define MAX_TRACEMODEL_EDGES`
- macro `#define MAX_TRACEMODEL_POLYEDGES`
- macro `#define MAX_TRACEMODEL_POLYS`
- macro `#define MAX_TRACEMODEL_VERTS` these are bit cache limits
- class `class idTraceModel`
- method `bool idTraceModel::operator!=( const idTraceModel &trm ) const`
- method `bool idTraceModel::operator==( const idTraceModel &trm ) const`
- method `idTraceModel::idTraceModel( const float length, const float width )` bone
- method `idTraceModel::idTraceModel( const idBounds &boxBounds )` axial bounding box
- method `idTraceModel::idTraceModel( const idBounds &cylBounds, const int numSides )` cylinder approximation
- method `idTraceModel::idTraceModel( void )`
- member `bool idTraceModel::isConvex` true when model is convex
- member `idBounds idTraceModel::bounds` bounds of model
- member `idVec3 idTraceModel::offset` offset to center of model
- member `int idTraceModel::numEdges`
- member `int idTraceModel::numPolys`
- member `int idTraceModel::numVerts`
- member `traceModelEdge_t[33] idTraceModel::edges`
- member `traceModelPoly_t[16] idTraceModel::polys`
- member `traceModelVert_t[32] idTraceModel::verts`
- member `traceModel_t idTraceModel::type`
- struct `struct traceModelEdge_t`
- member `idVec3 traceModelEdge_t::normal`
- member `int[2] traceModelEdge_t::v`
- struct `struct traceModelPoly_t`
- member `float traceModelPoly_t::dist`
- member `idBounds traceModelPoly_t::bounds`
- member `idVec3 traceModelPoly_t::normal`
- member `int traceModelPoly_t::numEdges`
- member `int[16] traceModelPoly_t::edges`

## neo/idlib/geometry/Winding.cpp

- macro `#define CONTINUOUS_EPSILON` idWinding::TryMerge
- macro `#define EDGE_LENGTH` idWinding::IsTiny
- macro `#define WCONVEX_EPSILON` idWinding::PlanesConcave
- method `int idFixedWinding::Split( idFixedWinding *back, const idPlane &plane, const float epsilon )` splits the winding in a back and front part, 'this' becomes the front part returns a SIDE_?
- method `virtual bool idFixedWinding::ReAllocate( int n, bool keep )`
- method `bool idWinding::Check( bool print ) const` check whether the winding is valid or not
- method `bool idWinding::ClipInPlace( const idPlane &plane, const float epsilon, const bool keepOn )` cuts off the part at the back side of the plane, returns true if some part was at the front if there is nothing at the front the number of points is set to zero
- method `bool idWinding::InsertPointIfOnEdge( const idVec3 &point, const idPlane &plane, const float epsilon )`
- method `bool idWinding::IsHuge( void ) const` base winding for a plane is typically huge
- method `bool idWinding::IsTiny( void ) const`
- method `bool idWinding::LineIntersection( const idPlane &windingPlane, const idVec3 &start, const idVec3 &end, bool backFaceCull ) const` returns true if the line or ray intersects the winding
- method `bool idWinding::PlanesConcave( const idWinding &w2, const idVec3 &normal1, const idVec3 &normal2, float dist1, float dist2 ) const`
- method `bool idWinding::PointInside( const idVec3 &normal, const idVec3 &point, const float epsilon ) const`
- method `bool idWinding::RayIntersection( const idPlane &windingPlane, const idVec3 &start, const idVec3 &dir, float &scale, bool backFaceCull ) const` intersection point is start + dir * scale
- method `float idWinding::GetArea( void ) const`
- method `float idWinding::GetRadius( const idVec3 &center ) const`
- method `float idWinding::PlaneDistance( const idPlane &plane ) const`
- method `idVec3 idWinding::GetCenter( void ) const`
- method `idWinding *idWinding::Clip( const idPlane &plane, const float epsilon, const bool keepOn )` returns the winding fragment at the front of the clipping plane, if there is nothing at the front the winding itself is destroyed and NULL is returned
- method `idWinding *idWinding::Copy( void ) const` returns a copy of the winding
- method `idWinding *idWinding::Reverse( void ) const`
- method `idWinding *idWinding::TryMerge( const idWinding &w, const idVec3 &normal, int keep ) const` tries to merge 'this' with the given winding, returns NULL if merge fails, both 'this' and 'w' stay intact 'keep' tells if the contacting points should stay even if they create colinear edges
- method `int idWinding::PlaneSide( const idPlane &plane, const float epsilon ) const`
- method `int idWinding::Split( const idPlane &plane, const float epsilon, idWinding **front, idWinding **back ) const` splits the winding into a front and back winding, the winding itself stays unchanged returns a SIDE_?
- method `static float idWinding::TriangleArea( const idVec3 &a, const idVec3 &b, const idVec3 &c )`
- method `virtual bool idWinding::ReAllocate( int n, bool keep )`
- method `void idWinding::AddToConvexHull( const idVec3 &point, const idVec3 &normal, const float epsilon )` Add a point to the convex hull. The current winding must be convex but may be degenerate and can have less than three points.
- method `void idWinding::AddToConvexHull( const idWinding *winding, const idVec3 &normal, const float epsilon )` Adds the given winding to the convex hull. Assumes the current winding already is a convex hull with three or more points.
- method `void idWinding::BaseForPlane( const idVec3 &normal, const float dist )` huge winding for plane, the points go counter clockwise when facing the front of the plane
- method `void idWinding::GetBounds( idBounds &bounds ) const`
- method `void idWinding::GetPlane( idPlane &plane ) const`
- method `void idWinding::GetPlane( idVec3 &normal, float &dist ) const`
- method `void idWinding::InsertPoint( const idVec3 &point, int spot )`
- method `void idWinding::Print( void ) const`
- method `void idWinding::RemoveColinearPoints( const idVec3 &normal, const float epsilon )`
- method `void idWinding::RemoveEqualPoints( const float epsilon )`
- method `void idWinding::RemovePoint( int point )`
- method `void idWinding::ReverseSelf( void )`

## neo/idlib/geometry/Winding.h

- macro `#define MAX_POINTS_ON_WINDING` idFixedWinding is a fixed buffer size winding not using memory allocations. When an operation would overflow the fixed buffer a warning is printed and the operation is safely cancelled.
- class `class idFixedWinding : idWinding`
- method `idFixedWinding &idFixedWinding::operator=( const idWinding &winding )`
- method `idFixedWinding::idFixedWinding( const idFixedWinding &winding )`
- method `idFixedWinding::idFixedWinding( const idPlane &plane )`
- method `idFixedWinding::idFixedWinding( const idVec3 &normal, const float dist )`
- method `idFixedWinding::idFixedWinding( const idVec3 *verts, const int n )`
- method `idFixedWinding::idFixedWinding( const idWinding &winding )`
- method `idFixedWinding::idFixedWinding( const int n )`
- method `idFixedWinding::idFixedWinding( int n )`
- method `idFixedWinding::idFixedWinding( void )`
- method `idFixedWinding::~idFixedWinding( void )`
- method `virtual void idFixedWinding::Clear( void )`
- member `idVec5[64] idFixedWinding::data` point data
- class `class idWinding` A winding is an arbitrary convex polygon defined by an array of points.
- method `bool idWinding::EnsureAlloced( int n, bool keep )`
- method `const idVec5 &idWinding::operator[]( const int index ) const`
- method `idVec5 &idWinding::operator[]( const int index )`
- method `idWinding &idWinding::operator+=( const idVec3 &v )` add a point to the end of the winding point array
- method `idWinding &idWinding::operator+=( const idVec5 &v )`
- method `idWinding &idWinding::operator=( const idWinding &winding )`
- method `idWinding::idWinding( const idPlane &plane )` base winding for plane
- method `idWinding::idWinding( const idVec3 &normal, const float dist )` base winding for plane
- method `idWinding::idWinding( const idVec3 *verts, const int n )` winding from points
- method `idWinding::idWinding( const idWinding &winding )`
- method `idWinding::idWinding( const int n )` allocate for n points
- method `idWinding::idWinding( int n )`
- method `idWinding::idWinding( void )`
- method `idWinding::~idWinding( void )`
- method `int idWinding::GetNumPoints( void ) const` number of points on winding
- method `virtual void idWinding::Clear( void )`
- method `void idWinding::AddPoint( const idVec3 &v )`
- method `void idWinding::AddPoint( const idVec5 &v )`
- method `void idWinding::BaseForPlane( const idPlane &plane )`
- method `void idWinding::SetNumPoints( int n )`
- member `idVec5 *idWinding::p` pointer to point data
- member `int idWinding::allocedSize`
- member `int idWinding::numPoints` number of points

## neo/idlib/geometry/Winding2D.cpp

- function `bool GetAxialBevel( const idVec3 &plane1, const idVec3 &plane2, const idVec2 &point, idVec3 &bevel )`
- macro `#define EDGE_LENGTH` idWinding2D::IsTiny
- method `bool idWinding2D::ClipInPlace( const idVec3 &plane, const float epsilon, const bool keepOn )` cuts off the part at the back side of the plane, returns true if some part was at the front if there is nothing at the front the number of points is set to zero
- method `bool idWinding2D::IsHuge( void ) const` base winding for a plane is typically huge
- method `bool idWinding2D::IsTiny( void ) const`
- method `bool idWinding2D::LineIntersection( const idVec2 &start, const idVec2 &end ) const`
- method `bool idWinding2D::PointInside( const idVec2 &point, const float epsilon ) const`
- method `bool idWinding2D::RayIntersection( const idVec2 &start, const idVec2 &dir, float &scale1, float &scale2, int *edgeNums ) const`
- method `float idWinding2D::GetArea( void ) const`
- method `float idWinding2D::GetRadius( const idVec2 &center ) const`
- method `float idWinding2D::PlaneDistance( const idVec3 &plane ) const`
- method `idVec2 idWinding2D::GetCenter( void ) const`
- method `idWinding2D *idWinding2D::Copy( void ) const`
- method `idWinding2D *idWinding2D::Reverse( void ) const`
- method `int idWinding2D::PlaneSide( const idVec3 &plane, const float epsilon ) const`
- method `int idWinding2D::Split( const idVec3 &plane, const float epsilon, idWinding2D **front, idWinding2D **back ) const` splits the winding into a front and back winding, the winding itself stays unchanged returns a SIDE_?
- method `void idWinding2D::Expand( const float d )`
- method `void idWinding2D::ExpandForAxialBox( const idVec2[2] bounds )`
- method `void idWinding2D::GetBounds( idVec2[2] bounds ) const`
- method `void idWinding2D::Print( void ) const`

## neo/idlib/geometry/Winding2D.h

- macro `#define MAX_POINTS_ON_WINDING_2D` A 2D winding is an arbitrary convex 2D polygon defined by an array of points.
- class `class idWinding2D`
- method `const idVec2 &idWinding2D::operator[]( const int index ) const`
- method `idVec2 &idWinding2D::operator[]( const int index )`
- method `idWinding2D &idWinding2D::operator=( const idWinding2D &winding )`
- method `idWinding2D::idWinding2D( void )`
- method `int idWinding2D::GetNumPoints( void ) const`
- method `static bool idWinding2D::Plane2DIntersection( const idVec3 &plane1, const idVec3 &plane2, idVec2 &point )`
- method `static idVec3 idWinding2D::Plane2DFromPoints( const idVec2 &start, const idVec2 &end, const bool normalize )`
- method `static idVec3 idWinding2D::Plane2DFromVecs( const idVec2 &start, const idVec2 &dir, const bool normalize )`
- method `void idWinding2D::AddPoint( const idVec2 &point )`
- method `void idWinding2D::Clear( void )`
- member `idVec2[16] idWinding2D::p`
- member `int idWinding2D::numPoints`
