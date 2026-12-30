// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Display values (sRGB like, 1 = paper white) to what an HDR monitor takes.
const float HDR_PQ		= 1.0;	// HDR10: Rec. 2020, SMPTE ST 2084
const float HDR_SCRGB	= 2.0;	// linear, 1 = 80 nits

/*
====================
HdrEncode
====================
*/
vec3 HdrEncode( vec3 nits, float mode ) {
	if ( mode > 1.5 ) {
		return nits / 80.0;
	}
	vec3 c = vec3(
		dot( nits, vec3( 0.6274, 0.3293, 0.0433 ) ),
		dot( nits, vec3( 0.0691, 0.9195, 0.0114 ) ),
		dot( nits, vec3( 0.0164, 0.0880, 0.8956 ) ) ) / 10000.0;
	vec3 y = pow( clamp( c, 0.0, 1.0 ), vec3( 0.1593017578125 ) );
	return pow( ( 0.8359375 + 18.8515625 * y ) / ( 1.0 + 18.6875 * y ), vec3( 78.84375 ) );
}
