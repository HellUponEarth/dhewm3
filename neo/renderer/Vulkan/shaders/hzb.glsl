// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Vulkan Renderer: hierarchical depth occlusion test. The HZB holds the farthest
// depth of each texel's footprint (mip 0 = 2x2 pixels of the rendered area). A world space box is
// occluded when its nearest point is behind the farthest depth of every texel it covers.
bool OccludedByHZB( vec3 center, vec3 extents ) {
	vec2 ndcMin = vec2( 1e30 ), ndcMax = vec2( -1e30 );
	float nearest = 1.0;
	for ( int i = 0; i < 8; i++ ) {
		vec3 corner = center + extents * vec3( ( i & 1 ) != 0 ? 1.0 : -1.0, ( i & 2 ) != 0 ? 1.0 : -1.0, ( i & 4 ) != 0 ? 1.0 : -1.0 );
		vec4 clip = view.viewProj * vec4( corner, 1.0 );
		if ( clip.w <= 1e-4 ) {
			return false;	// reaches behind the near plane
		}
		vec3 ndc = clip.xyz / clip.w;
		ndcMin = min( ndcMin, ndc.xy );
		ndcMax = max( ndcMax, ndc.xy );
		nearest = min( nearest, ndc.z );
	}
	// clip y points up, row 0 is the top row of the render targets
	vec2 uvMin = vec2( ndcMin.x * 0.5 + 0.5, 0.5 - ndcMax.y * 0.5 );
	vec2 uvMax = vec2( ndcMax.x * 0.5 + 0.5, 0.5 - ndcMin.y * 0.5 );
	uvMin = clamp( uvMin, 0.0, 1.0 );
	uvMax = clamp( uvMax, 0.0, 1.0 );
	if ( uvMin.x >= uvMax.x || uvMin.y >= uvMax.y ) {
		return false;	// degenerate on screen: let the frustum test decide
	}
	// mip 0 texel coordinates: a texel covers 2x2 pixels of the rendered area
	vec2 texMin = uvMin * view.renderSize.xy * 0.5;
	vec2 texMax = uvMax * view.renderSize.xy * 0.5;
	float extent = max( texMax.x - texMin.x, texMax.y - texMin.y );
	int level = int( ceil( log2( max( extent, 1.0 ) ) ) );
	level = clamp( level, 0, int( view.hzbSize.z ) - 1 );
	// mips above 0 round down like the texture's; their last row / column also covers the remainder
	// (see hzb_build.comp), so clamping to it stays conservative
	ivec2 levelSize = max( ivec2( view.hzbSize.xy ) >> level, ivec2( 1 ) );
	ivec2 a = clamp( ivec2( texMin ) >> level, ivec2( 0 ), levelSize - 1 );
	ivec2 b = clamp( ivec2( texMax ) >> level, ivec2( 0 ), levelSize - 1 );
	float farthest = 0.0;
	for ( int y = a.y; y <= b.y && y <= a.y + 1; y++ ) {
		for ( int x = a.x; x <= b.x && x <= a.x + 1; x++ ) {
			farthest = max( farthest, texelFetch( hzb, ivec2( x, y ), level ).r );
		}
	}
	// footprints wider than 2 texels at this level can't happen: level was picked so they fit
	return nearest > farthest;
}
// End of Code Modification - Vulkan Renderer
