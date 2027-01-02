// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef __EYES_H__
#define __EYES_H__

/*
===============================================================================

	Realistic eyes: a clear, wet front with the iris behind it.

	The eyes of the game's heads are a small patch in the opening between the lids with "deform eyeBall": a picture of the
	iris on white, turned towards the joint the eye looks at and multiplied over the white that is painted on the skin.
	It has no light of its own, so an eye never glints.

	With r_eyes the patch is a lit, solid surface instead and stands for a whole eyeball. R_EyeballDeform() already knows
	where the middle of the eye is and where it looks; R_Eye_SetVertexes() hands that on in the vertexes, which a patch
	without light has no other use for:

		normal			where the eye looks
		tangents		across and up, at right angles to it. The texture coordinates run along them, 0.5 on the line of sight
		color[0]		radius of the eyeball / EYE_RADIUS_RANGE
		color[1]		from the lower lid (0) to the upper lid (255)
		color[2]		radius of the iris in its picture / EYE_IRIS_RANGE
		color[3]		from one corner of the eye (0) to the other (255)

	Vulkan/shaders/eye_surface.glsl makes the ball, the dome of the cornea and the iris below it from these for every pixel
	(SHADING_EYE). No file of the game changes, and a head somebody remakes only has to keep its eye patches.

	A material becomes such an eye by its first "blend filter" stage under "deform eyeBall". "eyeIris <radius>" gives the
	radius of the iris in that picture if it is not the game's.

	Cost: the patches are a few hundred pixels; one of them costs about as much as one of skin. Nothing is loaded.

===============================================================================
*/

const float EYE_IRIS_RADIUS		= 0.145f;	// of the game's own iris pictures, in widths of the picture
const float EYE_RADIUS_RANGE	= 4.0f;		// color[0] 255 = an eyeball of this radius
const float EYE_IRIS_RANGE		= 0.5f;		// color[2] 255 = an iris of this radius

// true if the material is drawn as a lit eye now
bool	R_Eye_IsLit( const idMaterial *material );

// one eye of R_EyeballDeform(): verts are the vertexes of its patch in ac, origin the middle of the eyeball, dir where it looks,
// across and up the directions of its texture coordinates
void	R_Eye_SetVertexes( const idMaterial *material, idDrawVert *ac, const int *verts, int numVerts, const idVec3 &origin,
						   const idVec3 &dir, const idVec3 &across, const idVec3 &up );

#endif /* !__EYES_H__ */
