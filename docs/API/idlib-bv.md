# idlib-bv

Made by tools/api/api.py, see [README](README.md).

## neo/idlib/bv/Bounds.cpp

- function `idBounds BoundsForPointRotation( const idVec3 &start, const idRotation &rotation )` only for rotations &lt; 180 degrees
- method `bool idBounds::LineIntersection( const idVec3 &start, const idVec3 &end ) const` Returns true if the line intersects the bounds between the start and end point.
- method `bool idBounds::RayIntersection( const idVec3 &start, const idVec3 &dir, float &scale ) const` Returns true if the ray intersects the bounds. The ray can intersect the bounds in both directions from the start point. If start is inside the bounds it is considered an intersection with scale = 0
- method `float idBounds::GetRadius( const idVec3 &center ) const` returns the radius relative to the given center
- method `float idBounds::GetRadius( void ) const` returns the radius relative to the bounds origin
- method `float idBounds::PlaneDistance( const idPlane &plane ) const`
- method `int idBounds::PlaneSide( const idPlane &plane, const float epsilon ) const`
- method `void idBounds::FromBoundsRotation( const idBounds &bounds, const idVec3 &origin, const idMat3 &axis, const idRotation &rotation )` Most tight bounds for the rotational movement of the given bounds.
- method `void idBounds::FromBoundsTranslation( const idBounds &bounds, const idVec3 &origin, const idMat3 &axis, const idVec3 &translation )` Most tight bounds for the translational movement of the given bounds.
- method `void idBounds::FromPointRotation( const idVec3 &point, const idRotation &rotation )` Most tight bounds for the rotational movement of the given point.
- method `void idBounds::FromPointTranslation( const idVec3 &point, const idVec3 &translation )` Most tight bounds for the translational movement of the given point.
- method `void idBounds::FromPoints( const idVec3 *points, const int numPoints )` Most tight bounds for a point set.
- method `void idBounds::FromTransformedBounds( const idBounds &bounds, const idVec3 &origin, const idMat3 &axis )` most tight bounds for the given transformed bounds
- method `void idBounds::ToPoints( idVec3[8] points ) const`

## neo/idlib/bv/Bounds.h

- variable `idBounds bounds_zero`
- class `class idBounds` Axis Aligned Bounding Box
- method `bool idBounds::AddBounds( const idBounds &a )` add the bounds, returns true if the bounds expanded
- method `bool idBounds::AddPoint( const idVec3 &v )` add the point, returns true if the bounds expanded
- method `bool idBounds::Compare( const idBounds &a ) const` exact compare, no epsilon
- method `bool idBounds::Compare( const idBounds &a, const float epsilon ) const` compare with epsilon
- method `bool idBounds::ContainsPoint( const idVec3 &p ) const` includes touching
- method `bool idBounds::IntersectsBounds( const idBounds &a ) const` includes touching
- method `bool idBounds::IsCleared( void ) const` returns true if bounds are inside out
- method `bool idBounds::operator!=( const idBounds &a ) const` exact compare, no epsilon
- method `bool idBounds::operator==( const idBounds &a ) const` exact compare, no epsilon
- method `const idVec3 &idBounds::operator[]( const int index ) const`
- method `float idBounds::GetVolume( void ) const` returns the volume of the bounds
- method `idBounds &idBounds::ExpandSelf( const float d )` expand bounds in all directions with the given value
- method `idBounds &idBounds::IntersectSelf( const idBounds &a )` intersect this bounds with the given bounds
- method `idBounds &idBounds::RotateSelf( const idMat3 &rotation )` rotate this bounds
- method `idBounds &idBounds::TranslateSelf( const idVec3 &translation )` translate this bounds
- method `idBounds &idBounds::operator*=( const idMat3 &r )` rotate the bounds
- method `idBounds &idBounds::operator+=( const idBounds &a )`
- method `idBounds &idBounds::operator+=( const idVec3 &t )` translate the bounds
- method `idBounds &idBounds::operator-=( const idBounds &a )`
- method `idBounds idBounds::Expand( const float d ) const` return bounds expanded in all directions with the given value
- method `idBounds idBounds::Intersect( const idBounds &a ) const` return intersection of this bounds with the given bounds
- method `idBounds idBounds::Rotate( const idMat3 &rotation ) const` return rotated bounds
- method `idBounds idBounds::Translate( const idVec3 &translation ) const` return translated bounds
- method `idBounds idBounds::operator*( const idMat3 &r ) const` returns rotated bounds
- method `idBounds idBounds::operator+( const idBounds &a ) const`
- method `idBounds idBounds::operator+( const idVec3 &t ) const` returns translated bounds
- method `idBounds idBounds::operator-( const idBounds &a ) const`
- method `idBounds::idBounds( const idVec3 &mins, const idVec3 &maxs )`
- method `idBounds::idBounds( const idVec3 &point )`
- method `idBounds::idBounds( void )`
- method `idSphere idBounds::ToSphere( void ) const`
- method `idVec3 &idBounds::operator[]( const int index )`
- method `idVec3 idBounds::GetCenter( void ) const` returns center of bounds
- method `void idBounds::AxisProjection( const idVec3 &dir, float &min, float &max ) const`
- method `void idBounds::AxisProjection( const idVec3 &origin, const idMat3 &axis, const idVec3 &dir, float &min, float &max ) const`
- method `void idBounds::Clear( void )` inside out bounds
- method `void idBounds::Zero( void )` single point at origin
- member `idVec3[2] idBounds::b`

## neo/idlib/bv/Box.cpp

- function `static bool BoxPlaneClip( const float denom, const float numer, float &scale0, float &scale1 )`
- variable `static int[64][7] boxPlaneBitsSilVerts` static int boxVertPlanes[8] = { ( (1&lt;&lt;0) | (1&lt;&lt;2) | (1&lt;&lt;4) ), ( (1&lt;&lt;1) | (1&lt;&lt;2) | (1&lt;&lt;4) ), ( (1&lt;&lt;1) | (1&lt;&lt;3) | (1&lt;&lt;4) ), ( (1&lt;&lt;0) | (1&lt;&lt;3) | (1&lt;&lt;4) ), ( (1&lt;&lt;0) | (1&lt;&lt;2) | (1&lt;&lt;5) ), ( (1&lt;&lt;1) | (1&lt;&lt;2) | (1&lt;&lt;5) ), ( (1&lt;&lt;1) | (1&lt;&lt;3) | (1&lt;&lt;5) ), ( (1&lt;&lt;0) | (1&lt;&lt;3) | (1&lt;&lt;5) ) }; static int boxVertEdges[8][3] = { bottom { 3, 0, 8 }, { 0, 1, 9 }, { 1, 2, 10 }, { 2, 3, 11 }, top { 7, 4, 8 }, { 4, 5, 9 ...
- method `bool idBox::AddBox( const idBox &a )` add the box, returns true if the box expanded
- method `bool idBox::AddPoint( const idVec3 &v )` add the point, returns true if the box expanded
- method `bool idBox::IntersectsBox( const idBox &a ) const` includes touching
- method `bool idBox::LineIntersection( const idVec3 &start, const idVec3 &end ) const` Returns true if the line intersects the box between the start and end point.
- method `bool idBox::RayIntersection( const idVec3 &start, const idVec3 &dir, float &scale1, float &scale2 ) const` Returns true if the ray intersects the box. The ray can intersect the box in both directions from the start point. If start is inside the box then scale1 &lt; 0 and scale2 > 0.
- method `float idBox::PlaneDistance( const idPlane &plane ) const`
- method `int idBox::GetParallelProjectionSilhouetteVerts( const idVec3 &projectionDir, idVec3[6] silVerts ) const`
- method `int idBox::GetProjectionSilhouetteVerts( const idVec3 &projectionOrigin, idVec3[6] silVerts ) const` calculates the silhouette of the box
- method `int idBox::PlaneSide( const idPlane &plane, const float epsilon ) const`
- method `void idBox::FromBoxRotation( const idBox &box, const idRotation &rotation )` Most tight box for the rotational movement of the given box.
- method `void idBox::FromBoxTranslation( const idBox &box, const idVec3 &translation )` Most tight box for the translational movement of the given box.
- method `void idBox::FromPointRotation( const idVec3 &point, const idRotation &rotation )` Most tight bounds for the rotational movement of the given point.
- method `void idBox::FromPointTranslation( const idVec3 &point, const idVec3 &translation )` Most tight box for the translational movement of the given point.
- method `void idBox::FromPoints( const idVec3 *points, const int numPoints )` Tight box for a collection of points.
- method `void idBox::ToPoints( idVec3[8] points ) const`

## neo/idlib/bv/Box.h

- variable `idBox box_zero`
- class `class idBox` Oriented Bounding Box
- method `bool idBox::Compare( const idBox &a ) const` exact compare, no epsilon
- method `bool idBox::Compare( const idBox &a, const float epsilon ) const` compare with epsilon
- method `bool idBox::ContainsPoint( const idVec3 &p ) const` includes touching
- method `bool idBox::IsCleared( void ) const` returns true if box are inside out
- method `bool idBox::operator!=( const idBox &a ) const` exact compare, no epsilon
- method `bool idBox::operator==( const idBox &a ) const` exact compare, no epsilon
- method `const idMat3 &idBox::GetAxis( void ) const` returns the axis of the box
- method `const idVec3 &idBox::GetCenter( void ) const` returns center of the box
- method `const idVec3 &idBox::GetExtents( void ) const` returns extents of the box
- method `float idBox::GetVolume( void ) const` returns the volume of the box
- method `idBox &idBox::ExpandSelf( const float d )` expand box in all directions with the given value
- method `idBox &idBox::RotateSelf( const idMat3 &rotation )` rotate this box
- method `idBox &idBox::TranslateSelf( const idVec3 &translation )` translate this box
- method `idBox &idBox::operator*=( const idMat3 &r )` rotate the box
- method `idBox &idBox::operator+=( const idBox &a )`
- method `idBox &idBox::operator+=( const idVec3 &t )` translate the box
- method `idBox &idBox::operator-=( const idBox &a )`
- method `idBox idBox::Expand( const float d ) const` return box expanded in all directions with the given value
- method `idBox idBox::Rotate( const idMat3 &rotation ) const` return rotated box
- method `idBox idBox::Translate( const idVec3 &translation ) const` return translated box
- method `idBox idBox::operator*( const idMat3 &r ) const` returns rotated box
- method `idBox idBox::operator+( const idBox &a ) const`
- method `idBox idBox::operator+( const idVec3 &t ) const` returns translated box
- method `idBox idBox::operator-( const idBox &a ) const`
- method `idBox::idBox( const idBounds &bounds )`
- method `idBox::idBox( const idBounds &bounds, const idVec3 &origin, const idMat3 &axis )`
- method `idBox::idBox( const idVec3 &center, const idVec3 &extents, const idMat3 &axis )`
- method `idBox::idBox( const idVec3 &point )`
- method `idBox::idBox( void )`
- method `idSphere idBox::ToSphere( void ) const`
- method `void idBox::AxisProjection( const idMat3 &ax, idBounds &bounds ) const`
- method `void idBox::AxisProjection( const idVec3 &dir, float &min, float &max ) const` calculates the projection of this box onto the given axis
- method `void idBox::Clear( void )` inside out box
- method `void idBox::Zero( void )` single point at origin
- member `idMat3 idBox::axis`
- member `idVec3 idBox::center`
- member `idVec3 idBox::extents`

## neo/idlib/bv/Frustum.cpp

- function `void BoxToPoints( const idVec3 &center, const idVec3 &extents, const idMat3 &axis, idVec3[8] points )`
- variable `static int[4][2] capPointIndex` idFrustum::AddLocalCapsToProjectionBounds
- variable `static int[8] boxVertPlanes` bit 0 = min x bit 1 = max x bit 2 = min y bit 3 = max y bit 4 = min z bit 5 = max z
- macro `#define VORONOI_INDEX( x, y, z )` idFrustum::IntersectsSphere FIXME: test this
- method `bool idFrustum::AddLocalCapsToProjectionBounds( const idVec3[4] endPoints, const int[4] endPointCull, const idVec3 &point, int pointCull, int pointClip, idBounds &projectionBounds ) const`
- method `bool idFrustum::BoundsCullLocalFrustum( const idBounds &bounds, const idFrustum &localFrustum, const idVec3[8] indexPoints, const idVec3[4] cornerVecs ) const` Tests if any of the bounding box planes can be used as a separating plane.
- method `bool idFrustum::BoundsRayIntersection( const idBounds &bounds, const idVec3 &start, const idVec3 &dir, float &scale1, float &scale2 ) const` Returns true if the ray starts inside the bounds. If there was an intersection scale1 &lt;= scale2
- method `bool idFrustum::ClipLine( const idVec3[8] localPoints, const idVec3[8] points, int startIndex, int endIndex, idVec3 &start, idVec3 &end, int &startClip, int &endClip ) const` Returns true if part of the line is inside the frustum. Does not clip to the near and far plane.
- method `bool idFrustum::ClippedProjectionBounds( const idFrustum &frustum, const idBox &clipBox, idBounds &projectionBounds ) const` calculates the bounds for the projection in this frustum of the given frustum clipped to the given box
- method `bool idFrustum::ConstrainToBounds( const idBounds &bounds )` Returns false if no part of the bounds extends beyond the near plane.
- method `bool idFrustum::ConstrainToBox( const idBox &box )` Returns false if no part of the box extends beyond the near plane.
- method `bool idFrustum::ConstrainToFrustum( const idFrustum &frustum )` Returns false if no part of the frustum extends beyond the near plane.
- method `bool idFrustum::ConstrainToSphere( const idSphere &sphere )` Returns false if no part of the sphere extends beyond the near plane.
- method `bool idFrustum::ContainsPoint( const idVec3 &point ) const` exact intersection tests
- method `bool idFrustum::CullBounds( const idBounds &bounds ) const` Tests if any of the planes of the frustum can be used as a separating plane. 24 muls best case 37 muls worst case
- method `bool idFrustum::CullBox( const idBox &box ) const` idFrustum::CullBounds Tests if any of the planes of the frustum can be used as a separating plane. 39 muls best case 61 muls worst case
- method `bool idFrustum::CullFrustum( const idFrustum &frustum ) const` Tests if any of the planes of this frustum can be used as a separating plane. 58 muls best case 88 muls worst case
- method `bool idFrustum::CullLocalBox( const idVec3 &localOrigin, const idVec3 &extents, const idMat3 &localAxis ) const` Tests if any of the planes of the frustum can be used as a separating plane. 3 muls best case 25 muls worst case
- method `bool idFrustum::CullLocalFrustum( const idFrustum &localFrustum, const idVec3[8] indexPoints, const idVec3[4] cornerVecs ) const` Tests if any of the planes of this frustum can be used as a separating plane. 0 muls best case 30 muls worst case
- method `bool idFrustum::CullLocalWinding( const idVec3 *points, const int numPoints, int *pointCull ) const`
- method `bool idFrustum::CullPoint( const idVec3 &point ) const` fast culling but might not cull everything outside the frustum
- method `bool idFrustum::CullSphere( const idSphere &sphere ) const` Tests if any of the planes of the frustum can be used as a separating plane. 9 muls best case 21 muls worst case
- method `bool idFrustum::CullWinding( const class idWinding &winding ) const`
- method `bool idFrustum::FromProjection( const idBounds &bounds, const idVec3 &projectionOrigin, const float dFar )` returns true if the projection origin is far enough away from the bounding volume to create a valid frustum
- method `bool idFrustum::FromProjection( const idBox &box, const idVec3 &projectionOrigin, const float dFar )` Creates a frustum which contains the projection of the box.
- method `bool idFrustum::FromProjection( const idSphere &sphere, const idVec3 &projectionOrigin, const float dFar )` Creates a frustum which contains the projection of the sphere.
- method `bool idFrustum::IntersectsBounds( const idBounds &bounds ) const`
- method `bool idFrustum::IntersectsBox( const idBox &box ) const`
- method `bool idFrustum::IntersectsFrustum( const idFrustum &frustum ) const`
- method `bool idFrustum::IntersectsSphere( const idSphere &sphere ) const` FIXME: test this
- method `bool idFrustum::IntersectsWinding( const idWinding &winding ) const`
- method `bool idFrustum::LineIntersection( const idVec3 &start, const idVec3 &end ) const` Returns true if the line intersects the box between the start and end point.
- method `bool idFrustum::LocalFrustumIntersectsBounds( const idVec3[8] points, const idBounds &bounds ) const`
- method `bool idFrustum::LocalFrustumIntersectsFrustum( const idVec3[8] points, const bool testFirstSide ) const`
- method `bool idFrustum::LocalLineIntersection( const idVec3 &start, const idVec3 &end ) const` 7 divs 30 muls
- method `bool idFrustum::LocalRayIntersection( const idVec3 &start, const idVec3 &dir, float &scale1, float &scale2 ) const` Returns true if the ray starts inside the frustum. If there was an intersection scale1 &lt;= scale2
- method `bool idFrustum::ProjectionBounds( const idBounds &bounds, idBounds &projectionBounds ) const` calculates the bounds for the projection in this frustum
- method `bool idFrustum::ProjectionBounds( const idBox &box, idBounds &projectionBounds ) const`
- method `bool idFrustum::ProjectionBounds( const idFrustum &frustum, idBounds &projectionBounds ) const`
- method `bool idFrustum::ProjectionBounds( const idSphere &sphere, idBounds &projectionBounds ) const`
- method `bool idFrustum::ProjectionBounds( const idWinding &winding, idBounds &projectionBounds ) const`
- method `bool idFrustum::RayIntersection( const idVec3 &start, const idVec3 &dir, float &scale1, float &scale2 ) const` Returns true if the ray intersects the bounds. The ray can intersect the bounds in both directions from the start point. If start is inside the frustum then scale1 &lt; 0 and scale2 > 0.
- method `float idFrustum::PlaneDistance( const idPlane &plane ) const`
- method `int idFrustum::PlaneSide( const idPlane &plane, const float epsilon ) const`
- method `void idFrustum::AddLocalLineToProjectionBoundsSetCull( const idVec3 &start, const idVec3 &end, int &startCull, int &endCull, idBounds &bounds ) const`
- method `void idFrustum::AddLocalLineToProjectionBoundsUseCull( const idVec3 &start, const idVec3 &end, int startCull, int endCull, idBounds &bounds ) const`
- method `void idFrustum::AxisProjection( const idMat3 &ax, idBounds &bounds ) const` 76 muls
- method `void idFrustum::AxisProjection( const idVec3 &dir, float &min, float &max ) const` calculates the projection of this frustum onto the given axis
- method `void idFrustum::AxisProjection( const idVec3[8] indexPoints, const idVec3[4] cornerVecs, const idVec3 &dir, float &min, float &max ) const` 18 muls
- method `void idFrustum::ClipFrustumToBox( const idBox &box, float[4] clipFractions, int[4] clipPlanes ) const` Clips the frustum far extents to the box.
- method `void idFrustum::ToClippedPoints( const float[4] fractions, idVec3[8] points ) const`
- method `void idFrustum::ToIndexPoints( idVec3[8] indexPoints ) const`
- method `void idFrustum::ToIndexPointsAndCornerVecs( idVec3[8] indexPoints, idVec3[4] cornerVecs ) const` 22 muls
- method `void idFrustum::ToPlanes( idPlane[6] planes ) const` planes point outwards
- method `void idFrustum::ToPoints( idVec3[8] points ) const` 8 corners of the frustum

## neo/idlib/bv/Frustum.h

- class `class idFrustum` Orthogonal Frustum
- method `bool idFrustum::IsValid( void ) const` returns true if the frustum is valid
- method `const idMat3 &idFrustum::GetAxis( void ) const` returns frustum orientation
- method `const idVec3 &idFrustum::GetOrigin( void ) const` returns frustum origin
- method `float idFrustum::GetFarDistance( void ) const` returns distance to far plane
- method `float idFrustum::GetLeft( void ) const` returns left vector length
- method `float idFrustum::GetNearDistance( void ) const` returns distance to near plane
- method `float idFrustum::GetUp( void ) const` returns up vector length
- method `idFrustum &idFrustum::ExpandSelf( const float d )` expands frustum in all directions with the given value
- method `idFrustum &idFrustum::RotateSelf( const idMat3 &rotation )` rotates frustum
- method `idFrustum &idFrustum::TranslateSelf( const idVec3 &translation )` translates frustum
- method `idFrustum idFrustum::Expand( const float d ) const` returns frustum expanded in all directions with the given value
- method `idFrustum idFrustum::Rotate( const idMat3 &rotation ) const` returns rotated frustum
- method `idFrustum idFrustum::Translate( const idVec3 &translation ) const` returns translated frustum
- method `idFrustum::idFrustum( void )`
- method `idVec3 idFrustum::GetCenter( void ) const` returns center of frustum
- method `void idFrustum::MoveFarDistance( float dFar )`
- method `void idFrustum::MoveNearDistance( float dNear )`
- method `void idFrustum::SetAxis( const idMat3 &axis )`
- method `void idFrustum::SetOrigin( const idVec3 &origin )`
- method `void idFrustum::SetPyramid( float dNear, float dFar )`
- method `void idFrustum::SetSize( float dNear, float dFar, float dLeft, float dUp )`
- member `float idFrustum::dFar` distance of far plane, dFar > dNear
- member `float idFrustum::dLeft` half the width at the far plane
- member `float idFrustum::dNear` distance of near plane, dNear >= 0.0f
- member `float idFrustum::dUp` half the height at the far plane
- member `float idFrustum::invFar` 1.0f / dFar
- member `idMat3 idFrustum::axis` frustum orientation
- member `idVec3 idFrustum::origin` frustum origin

## neo/idlib/bv/Sphere.cpp

- method `bool idSphere::LineIntersection( const idVec3 &start, const idVec3 &end ) const` Returns true if the line intersects the sphere between the start and end point.
- method `bool idSphere::RayIntersection( const idVec3 &start, const idVec3 &dir, float &scale1, float &scale2 ) const` Returns true if the ray intersects the sphere. The ray can intersect the sphere in both directions from the start point. If start is inside the sphere then scale1 &lt; 0 and scale2 > 0.
- method `float idSphere::PlaneDistance( const idPlane &plane ) const`
- method `int idSphere::PlaneSide( const idPlane &plane, const float epsilon ) const`
- method `void idSphere::FromPoints( const idVec3 *points, const int numPoints )` Tight sphere for a point set.

## neo/idlib/bv/Sphere.h

- variable `idSphere sphere_zero`
- class `class idSphere` Sphere
- method `bool idSphere::AddPoint( const idVec3 &p )` add the point, returns true if the sphere expanded
- method `bool idSphere::AddSphere( const idSphere &s )` add the sphere, returns true if the sphere expanded
- method `bool idSphere::Compare( const idSphere &a ) const` exact compare, no epsilon
- method `bool idSphere::Compare( const idSphere &a, const float epsilon ) const` compare with epsilon
- method `bool idSphere::ContainsPoint( const idVec3 &p ) const` includes touching
- method `bool idSphere::IntersectsSphere( const idSphere &s ) const` includes touching
- method `bool idSphere::IsCleared( void ) const` returns true if sphere is inside out
- method `bool idSphere::operator!=( const idSphere &a ) const` exact compare, no epsilon
- method `bool idSphere::operator==( const idSphere &a ) const` exact compare, no epsilon
- method `const idVec3 &idSphere::GetOrigin( void ) const` returns origin of sphere
- method `float &idSphere::operator[]( const int index )`
- method `float idSphere::GetRadius( void ) const` returns sphere radius
- method `float idSphere::operator[]( const int index ) const`
- method `idSphere &idSphere::ExpandSelf( const float d )` expand bounds in all directions with the given value
- method `idSphere &idSphere::TranslateSelf( const idVec3 &translation )`
- method `idSphere &idSphere::operator+=( const idSphere &s )`
- method `idSphere &idSphere::operator+=( const idVec3 &t )` translate the sphere
- method `idSphere idSphere::Expand( const float d ) const` return bounds expanded in all directions with the given value
- method `idSphere idSphere::Translate( const idVec3 &translation ) const`
- method `idSphere idSphere::operator+( const idSphere &s ) const`
- method `idSphere idSphere::operator+( const idVec3 &t ) const` returns tranlated sphere
- method `idSphere::idSphere( const idVec3 &point )`
- method `idSphere::idSphere( const idVec3 &point, const float r )`
- method `idSphere::idSphere( void )`
- method `void idSphere::AxisProjection( const idVec3 &dir, float &min, float &max ) const`
- method `void idSphere::Clear( void )` inside out sphere
- method `void idSphere::FromPointRotation( const idVec3 &point, const idRotation &rotation )` Most tight sphere for a rotation.
- method `void idSphere::FromPointTranslation( const idVec3 &point, const idVec3 &translation )` Most tight sphere for a translation.
- method `void idSphere::FromSphereRotation( const idSphere &sphere, const idVec3 &start, const idRotation &rotation )`
- method `void idSphere::FromSphereTranslation( const idSphere &sphere, const idVec3 &start, const idVec3 &translation )`
- method `void idSphere::SetOrigin( const idVec3 &o )` set origin of sphere
- method `void idSphere::SetRadius( const float r )` set square radius
- method `void idSphere::Zero( void )` single point at origin
- member `float idSphere::radius`
- member `idVec3 idSphere::origin`
