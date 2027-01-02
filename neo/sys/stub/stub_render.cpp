// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// The renderer front end is part of the dedicated server, the Vulkan back end is not. What the front end reads from the
// back end is defined here: everything is off and nothing is ever measured. A new link error of the server that names a
// VK_ or R_Stats_ function or an r_vk cvar is solved by adding it to this file.

#include "sys/platform.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"

idCVar r_vkRayTracing( "r_vkRayTracing", "0", CVAR_RENDERER | CVAR_BOOL, "not in the dedicated server" );
idCVar r_vkGI( "r_vkGI", "0", CVAR_RENDERER | CVAR_BOOL, "not in the dedicated server" );
idCVar r_vkGIMode( "r_vkGIMode", "0", CVAR_RENDERER | CVAR_INTEGER, "not in the dedicated server" );
idCVar r_vkPathTracing( "r_vkPathTracing", "0", CVAR_RENDERER | CVAR_BOOL, "not in the dedicated server" );
idCVar r_vkGlowLights( "r_vkGlowLights", "0", CVAR_RENDERER | CVAR_BOOL, "not in the dedicated server" );

float	VK_LampRadius( const viewLight_t * ) { return 0.0f; }
float	VK_LampExtent( const viewLight_t * ) { return 0.0f; }

void	R_Stats_Begin( void ) {}
int		R_Stats_Frames( void ) { return 0; }
void	R_Stats_End( renderStats_t &stats, idList<renderPassTime_t> &passes ) { memset( &stats, 0, sizeof( stats ) ); passes.Clear(); }
void	R_Stats_HoldResolution( bool ) {}
bool	R_Stats_View( idVec3 &, idMat3 & ) { return false; }
bool	R_Stats_VideoMemory( int *usedMB, int *budgetMB, int *cardMB ) { *usedMB = *budgetMB = *cardMB = 0; return false; }
void	R_Stats_SetEyes( int, float ) {}
int		R_Stats_Eyes( void ) { return 0; }
void	R_Stats_BeginEyes( void ) {}
