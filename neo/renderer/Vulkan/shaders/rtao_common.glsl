// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// What the C++ side tells rtao.comp and rtao_temporal.comp. Mirrors vkRTAOPush_t in vk_rtao.cpp.
layout( push_constant ) uniform RTAOParms {
	vec4	prevForward;	// view distance of a world position in the last frame: dot( xyz, p ) + w
	vec2	prevSize;		// render size of the last frame, 0 = its result can't be used
	uint	rays;			// per half resolution pixel
	uint	mask;			// VK_RT_MASK_*: what blocks
	float	mostFrames;		// longest average
} rtao;
