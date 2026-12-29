// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the body of a window (r_vkGlassDetail): what is behind the pane, bent by the
// glass and blurred where it is frosted, and the dirt on it, lit by the light that reaches the pane from both sides.
// Everything is laid out in object space units (about 2.5 cm), so it sticks to a moving door.
// For glass_reflect.frag, after ArrivingLight().

const uint RT_MASK_SOLID = 4u;		// vk_raytrace.cpp: opaque and alpha tested, not the weapon

/*
====================
Hash2
====================
*/
float Hash2( ivec2 p, uint seed ) {
	return float( PcgHash( uint( p.x ) ^ PcgHash( uint( p.y ) ^ seed ) ) ) * ( 1.0 / 4294967296.0 );
}

/*
====================
ValueNoise
====================
*/
float ValueNoise( vec2 p, uint seed ) {
	ivec2 i = ivec2( floor( p ) );
	vec2 f = p - vec2( i );
	f = f * f * ( 3.0 - 2.0 * f );
	return mix( mix( Hash2( i, seed ), Hash2( i + ivec2( 1, 0 ), seed ), f.x ),
		mix( Hash2( i + ivec2( 0, 1 ), seed ), Hash2( i + ivec2( 1, 1 ), seed ), f.x ), f.y );
}

/*
====================
Fbm

	octaves smaller than a pixel turn into their average, or dirt far away would flicker
====================
*/
float Fbm( vec2 p, vec2 frequency, int octaves, float pixel, uint seed ) {
	float sum = 0.0, amplitude = 0.5, total = 0.0;
	for ( int i = 0; i < octaves; i++ ) {
		float visible = 1.0 - smoothstep( 0.3, 0.8, max( frequency.x, frequency.y ) * pixel );
		sum += amplitude * ( visible > 0.0 ? mix( 0.5, ValueNoise( p * frequency, seed + uint( i ) ), visible ) : 0.5 );
		total += amplitude;
		amplitude *= 0.5;
		frequency *= 2.03;
	}
	return sum / total;
}

/*
====================
FrameDistance

	distance from a point of the pane to the frame in one direction, maxDistance when there is none
====================
*/
float FrameDistance( vec3 origin, vec3 dir, float maxDistance ) {
	rayQueryEXT q;
	rayQueryInitializeEXT( q, tlas, gl_RayFlagsNoneEXT, RT_MASK_SOLID, origin, 0.0, dir, maxDistance );
	while ( rayQueryProceedEXT( q ) ) {
		if ( rayQueryGetIntersectionTypeEXT( q, false ) == gl_RayQueryCandidateIntersectionTriangleEXT && CandidateBlocks( q ) ) {
			rayQueryConfirmIntersectionEXT( q );
		}
	}
	if ( rayQueryGetIntersectionTypeEXT( q, true ) == gl_RayQueryCommittedIntersectionNoneEXT ) {
		return maxDistance;
	}
	// somebody leaning against the window is no frame
	uint geometry = instances[rayQueryGetIntersectionInstanceCustomIndexEXT( q, true )].geometry;
	return ( geometries[geometry].flags & GEOMETRY_DYNAMIC ) != 0u ? maxDistance : rayQueryGetIntersectionTEXT( q, true );
}

/*
====================
SceneNdc
====================
*/
vec2 SceneNdc( vec3 p ) {
	vec4 clip = lc.viewProj * vec4( p, 1.0 );
	return clip.xy / max( clip.w, 0.01 );
}

/*
====================
BehindAt

	the copied picture at a framebuffer position; w is 0 where something stands in front of the pane
====================
*/
vec4 BehindAt( vec2 pixel, float paneDepth ) {
	pixel = clamp( pixel, glass.copyRect.xy, glass.copyRect.zw );
	ivec2 px = clamp( ivec2( pixel - glass.sceneOffset.xy ), ivec2( 0 ), ivec2( lc.renderSize.xy ) - 1 );
	float depth = texelFetch( viewDepth, px, 0 ).r;
	if ( depth > 0.0 && depth < paneDepth - 1.0 ) {
		return vec4( 0.0 );
	}
	return vec4( textureLod( sampler2D( behindGlass, samplers[TRILINEAR_CLAMP] ), pixel * glass.sceneOffset.zw, 0.0 ).rgb, 1.0 );
}

/*
====================
WindowBody

	gloss: how much of the mirror image the dirt and the frost leave
====================
*/
vec3 WindowBody( vec3 pane, vec3 n, vec3 toEye, float viewDistance, float nv, bool share, out float gloss ) {
	// axes in the pane, t up where the pane stands
	vec3 localNormal = normalize( inLocalNormal );
	vec3 localS = abs( localNormal.z ) < 0.9 ? normalize( cross( vec3( 0.0, 0.0, 1.0 ), localNormal ) ) : normalize( cross( vec3( 0.0, 1.0, 0.0 ), localNormal ) );
	vec3 localT = cross( localNormal, localS );
	vec3 axisS = normalize( vec3( dot( glass.modelRows[0].xyz, localS ), dot( glass.modelRows[1].xyz, localS ), dot( glass.modelRows[2].xyz, localS ) ) );
	vec3 axisT = normalize( vec3( dot( glass.modelRows[0].xyz, localT ), dot( glass.modelRows[1].xyz, localT ), dot( glass.modelRows[2].xyz, localT ) ) );
	vec2 p = vec2( dot( inLocal, localS ), dot( inLocal, localT ) );
	uint seed = PcgHash( uint( int( round( dot( inLocal, localNormal ) * 0.25 ) ) ) ^ 0x51ab3u );	// other panes, other dirt
	float pixel = glass.params.w * viewDistance / max( nv, 0.1 );

	// the frame: rays inside the pane, just behind its front where the opening's walls are
	float width = glass.window.w;
	float reach = width * 3.0;
	vec3 inside = inPosition - normalize( inNormal ) * 0.5;
	// one direction per pixel of a 2x2 block; a pixel to the side the frame is as
	// far away, give or take the pixel
	vec4 frameAt = vec4( 0.0 );
	bool all4 = !share;
	if ( share ) {
		uint lane = ( QuadLane() + glass.options.w ) & 3u;
		vec3 way = lane == 0u ? -axisS : ( lane == 1u ? axisS : ( lane == 2u ? -axisT : axisT ) );
		frameAt[lane] = FrameDistance( inside, way, reach );
		frameAt = QuadSum( frameAt );
		all4 = min( min( frameAt.x, frameAt.y ), min( frameAt.z, frameAt.w ) ) <= 0.0;	// a pixel was missing
	}
	if ( all4 ) {
		frameAt = vec4( FrameDistance( inside, -axisS, reach ), FrameDistance( inside, axisS, reach ),
			FrameDistance( inside, -axisT, reach ), FrameDistance( inside, axisT, reach ) );
	}
	float left = frameAt.x, right = frameAt.y, down = frameAt.z, up = frameAt.w;
	// small panes keep a clear middle
	float widthS = min( width, 0.3 * ( left + right ) ), widthT = min( width, 0.3 * ( down + up ) );
	float ragged = 0.45 + 1.1 * Fbm( p, vec2( 0.16 ), 4, pixel, seed );
	float edgeS = clamp( 1.0 - min( left, right ) / ( widthS * ragged ), 0.0, 1.0 );
	float edgeT = clamp( 1.0 - min( down, up ) / ( widthT * ragged ), 0.0, 1.0 );
	float edge = 1.0 - ( 1.0 - edgeS ) * ( 1.0 - edgeT );	// round corners
	float crystals = Fbm( p, vec2( 1.3 ), 4, pixel, seed + 11u );
	float frost = clamp( smoothstep( 0.0, 0.75, edge ) * ( 0.65 + 0.7 * crystals ), 0.0, 1.0 ) * glass.window.z;

	float dirt, haze = 0.0;
	if ( ( glass.options.y & GLASS_DIRTMAP ) != 0u ) {
		// The user's dirt picture (red: dirt, green: roughness). A second, turned and larger tile takes over in patches, or
		// the same specks would line up every half meter. The level comes from the distance: helper pixels stop early.
		vec2 st = p * glass.dirtScale.x + vec2( Hash2( ivec2( 3, 5 ), seed ), Hash2( ivec2( 7, 1 ), seed ) );
		vec2 st2 = mat2( 0.788, 0.616, -0.616, 0.788 ) * st * 0.61 + 0.37;
		float lod = log2( max( pixel * glass.dirtScale.x * float( textureSize( textures2D[nonuniformEXT( glass.options.z & 0xffffffu )], 0 ).x ), 1.0 ) );
		vec2 a = SampleLod( glass.options.z, st, lod ).rg, b = SampleLod( glass.options.z, st2, max( lod - 0.7, 0.0 ) ).rg;
		vec2 map = mix( a, b, smoothstep( 0.4, 0.6, Fbm( p, vec2( 0.05 ), 3, pixel, seed + 83u ) ) );
		// more of it in some places and at the frame, where nobody wipes
		float amount = 0.7 + 0.8 * Fbm( p, vec2( 0.03 ), 3, pixel, seed + 23u ) + 1.2 * edge;
		dirt = clamp( map.r * 2.4 * amount * glass.window.y, 0.0, 0.92 );
		haze = clamp( ( map.g - 0.42 ) * 2.5 * amount * glass.window.y, 0.0, 0.8 );	// the clean glass of the scan is about 0.43
	} else {
		// dirt: a thin film with wiped patches, runs down the pane, specks, and what collects at the frame
		float film = smoothstep( 0.35, 0.8, Fbm( p, vec2( 0.03, 0.024 ), 5, pixel, seed + 23u ) );
		float runs = smoothstep( 0.52, 0.85, Fbm( p + vec2( ( ValueNoise( p * 0.05, seed + 31u ) - 0.5 ) * 6.0, 0.0 ), vec2( 0.55, 0.02 ), 4, pixel, seed + 37u ) );
		runs *= 0.35 + 0.65 * ValueNoise( p * vec2( 0.07, 0.03 ), seed + 41u );
		float specks = smoothstep( 0.70, 0.82, Fbm( p, vec2( 0.8 ), 3, pixel, seed + 53u ) );
		float collected = max( 1.0 - down / ( width * 2.0 ), 0.6 * edge ) * ( 0.4 + 0.8 * Fbm( p, vec2( 0.2 ), 4, pixel, seed + 61u ) );
		dirt = 1.0 - ( 1.0 - 0.30 * film ) * ( 1.0 - 0.45 * runs ) * ( 1.0 - 0.55 * specks ) * ( 1.0 - 0.6 * clamp( collected, 0.0, 1.0 ) );
		dirt = clamp( ( 0.04 + dirt ) * glass.window.y, 0.0, 0.92 );
	}

	// refraction: a flat pane moves the view sideways, its waves and the normal map bend it
	float paneDepth = 1.0 / gl_FragCoord.w;
	ivec2 here = clamp( ivec2( gl_FragCoord.xy - glass.sceneOffset.xy ), ivec2( 0 ), ivec2( lc.renderSize.xy ) - 1 );
	float behind = clamp( viewDistance * ( texelFetch( viewDepth, here, 0 ).r / paneDepth - 1.0 ), 0.0, 512.0 );
	vec3 along = -toEye - pane * dot( -toEye, pane );
	float sine = length( along );
	const float THICKNESS = 1.0, INDEX = 1.52;
	float sineIn = sine / INDEX;
	vec3 shift = sine > 1e-4 ? along / sine * THICKNESS * ( sineIn / sqrt( 1.0 - sineIn * sineIn ) - sine / max( nv, 0.15 ) ) : vec3( 0.0 );
	const float WAVE = 0.045, STEP = 1.0;
	float h0 = ValueNoise( p * WAVE, seed + 71u );
	vec2 wave = ( vec2( ValueNoise( ( p + vec2( STEP, 0.0 ) ) * WAVE, seed + 71u ), ValueNoise( ( p + vec2( 0.0, STEP ) ) * WAVE, seed + 71u ) ) - h0 ) / STEP;
	vec3 bend = ( axisS * wave.x + axisT * wave.y ) * 0.14 + ( n - pane ) * 0.25;
	vec3 straight = inPosition - toEye * behind;
	vec2 offset = ( SceneNdc( straight + ( shift + bend * behind ) * glass.window.x ) - SceneNdc( straight ) ) * vec2( 0.5, -0.5 ) * lc.renderSize.xy;
	float most = 0.04 * lc.renderSize.y;
	offset *= min( 1.0, most / max( length( offset ), 1e-4 ) );

	// frost scatters the light that passes: things right behind the pane stay clear, those far behind it blur
	float radius = min( ( 0.16 * frost + 0.006 * dirt ) * behind / ( viewDistance + behind ) / glass.params.w, 0.035 * lc.renderSize.y );
	vec4 seen = BehindAt( gl_FragCoord.xy + offset, paneDepth );
	if ( seen.w == 0.0 ) {
		seen = vec4( textureLod( sampler2D( behindGlass, samplers[TRILINEAR_CLAMP] ), gl_FragCoord.xy * glass.sceneOffset.zw, 0.0 ).rgb, 1.0 );
		offset = vec2( 0.0 );
	}
	if ( radius > 0.75 ) {
		// the grain belongs to the glass, so it doesn't crawl when the camera stands still
		float turn = Hash2( ivec2( floor( p / max( pixel, 0.03 ) ) ), seed ) * 6.2831853;
		for ( int i = 0; i < 12; i++ ) {
			float angle = turn + float( i ) * 2.3999632;
			seen += BehindAt( gl_FragCoord.xy + offset + vec2( cos( angle ), sin( angle ) ) * radius * sqrt( ( float( i ) + 0.5 ) / 12.0 ), paneDepth );
		}
	}
	vec3 color = seen.rgb / seen.w;
	color *= mix( vec3( 1.0 ), vec3( 0.93, 0.97, 0.95 ), glass.window.x > 0.0 ? 1.0 : 0.0 ) * ( 1.0 - dirt ) * ( 1.0 - 0.35 * frost );

	// dirt and frost are what the light on the pane shows, from the eye's side and through it
	if ( dirt + frost > 0.01 ) {
		vec3 light = ToDisplay( ArrivingLight( inPosition + pane * 0.5, pane, toEye ) + ToLinear( 0.5 ) * ArrivingLight( inPosition - pane * 0.5, -pane, -toEye ) );
		color += light * ( vec3( 0.105, 0.092, 0.075 ) * dirt + vec3( 0.27, 0.285, 0.29 ) * frost );
	}
	gloss = ( 1.0 - 0.85 * dirt ) * ( 1.0 - 0.7 * haze ) * ( 1.0 - 0.8 * frost );
	if ( ( glass.options.y & GLASS_MASKED ) != 0u ) {
		gloss *= max( textureLod( sampler2D( behindGlass, samplers[TRILINEAR_CLAMP] ), gl_FragCoord.xy * glass.sceneOffset.zw, 0.0 ).a, glass.shine.w );
	}
	return color;
}
