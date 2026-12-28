// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Whether a decal's mesh lies on the surface that is visible at the pixel. Shared by decal.frag and decal_id.frag, which have to
// agree: include material_common.glsl and decal.glsl first.
layout( set = 0, binding = 13 ) uniform utexture2D visibilityIds;	// Code Modification - Decals On Characters
layout( set = 0, binding = 14 ) uniform texture2D sceneDepth;

// view distance (clip w) of a depth buffer value
float DepthToW( float depth ) {
	float d = depth - parms.depthAlpha;
	return abs( d ) > 1e-9 ? parms.depthBeta / d : 1e9;
}

bool DecalOnSurface( vec4 fragCoord, vec3 world, vec3 normal ) {
	// coplanar test against the surface the decal was put on
	float wStored = DepthToW( texelFetch( sceneDepth, ivec2( fragCoord.xy ), 0 ).r );
	float wDecal = DepthToW( fragCoord.z );
	// Code Modification - Decal Distance: the gap is measured along the surface normal, not along the view
	// depth (was abs( wDecal - wStored ) > tolerance). A surface whose visible depth lies a little behind its
	// triangles (SilPOM hits, displacement) seen at a grazing angle, like a floor a few metres ahead, has a view
	// depth gap that grows with the distance although it is the same small gap along the normal, so blood
	// decals vanished a short way from the camera (user, 2026-12-21). The cosine is kept above 0.05 so a
	// surface seen exactly edge on doesn't accept any gap.
	vec3 toFrag = world - view.viewOrigin.xyz;
	float fragDist = max( length( toFrag ), 1e-3 );
	float cosNormal = max( abs( dot( toFrag / fragDist, SafeNormalize( normal ) ) ), 0.05 );
	float rayGap = abs( wDecal - wStored ) * fragDist / max( wDecal, 1e-3 );
	if ( rayGap * cosNormal > parms.depthTolerance + wStored * parms.depthScale ) {
		return false;
	}
	// End of Code Modification - Decal Distance

	// Code Modification - Decals On Characters: the depth test alone also accepts a character that passes within the
	// tolerance of a decal (it grows with displaced walls), and painted it. Animated meshes only take decals of
	// their own entity, which are the blood overlays projected onto them.
	uint id = texelFetch( visibilityIds, ivec2( fragCoord.xy ), 0 ).r;
	if ( id != VIS_EMPTY ) {
		Instance receiver = instances[clusters[id >> VIS_TRI_BITS].instance];
		if ( ( receiver.flags & INSTANCE_ANIMATED ) != 0u && receiver.entity != instances[parms.instance].entity ) {
			return false;
		}
	}
	// End of Code Modification - Decals On Characters
	return true;
}
