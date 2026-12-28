// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer Stage 4: shared by decal.vert and decal.frag. Lit decals (blood,
// scorch marks, bullet holes) are drawn as their geometry into three accumulation targets (premultiplied
// albedo, normal and specular with their coverage), which the G-buffer update pass blends into the
// G-buffer: the "deferred G-buffer update" of the frame. Same materials and the same coplanar depth test
// as the OpenGL renderer's mesh decal pass (tr_meshdecals.cpp).
layout( push_constant ) uniform DecalParms {
	uint	instance;
	float	depthAlpha;			// Vulkan depth = depthAlpha + depthBeta / w (the projection's depth row)
	float	depthBeta;
	float	depthTolerance;		// world units between the decal and the surface below it
	float	depthScale;			// plus this fraction of the distance
	uint	join;				// Code Modification - Joined Decals: 1 = weighted sums (see decal.frag), 2 = and optical depths
} parms;
// End of Code Modification - Vulkan Renderer Stage 4
