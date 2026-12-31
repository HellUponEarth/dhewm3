// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// the temperature of the air at a world position (renderer/RoomTemperature.h). The volume covers the whole level
// in cells of a few steps, so one linear sample is all it takes. The includer defines ROOM_TEMP_SAMPLER, a linear
// sampler that clamps.

// std140, mirrors vkRoomTempConstants_t in vk_temperature.cpp
struct RoomTempConstants {
	vec4	scale;		// world -> volume texture coordinates
	vec4	bias;
	vec4	frost;		// x: r_vkFrost, y: degrees below freezing at which everything is covered, z: brightness of the ice
	vec4	shimmer;	// x: r_vkHeatShimmer, y: degrees above ROOM_TEMP_SHIMMER of the strongest shimmer, z: ROOM_TEMP_SHIMMER
};
layout( set = 0, binding = 257, std140 ) uniform RoomTempBlock { RoomTempConstants roomTemp; };
layout( set = 0, binding = 20 ) uniform texture3D roomTempVolume;	// r: ( celsius - ROOM_TEMP_LOWEST ) / ROOM_TEMP_RANGE

/*
====================
RoomCelsius
====================
*/
float RoomCelsius( vec3 world ) {
	vec3 v = clamp( world * roomTemp.scale.xyz + roomTemp.bias.xyz, vec3( 0.0 ), vec3( 1.0 ) );
	return textureLod( sampler3D( roomTempVolume, ROOM_TEMP_SAMPLER ), v, 0.0 ).r * 160.0 - 60.0;
}
