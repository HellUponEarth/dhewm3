// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later
// Code Modification - Uncapped Frame Rate: Whole file is new.
//
// Frames between the game's tics (com_uncapFPS). The game logic keeps running at 60 tics a second, which every
// script, animation and physics constant of the game is built on. With com_uncapFPS the session draws as many
// frames as the machine manages, and each frame shows the world part of the way from the previous tic to the
// current one. That costs up to one tic (16.7 ms) of delay, because the newest state is where a frame is heading.
#ifndef __FRAMEINTERPOLATION_H__
#define __FRAMEINTERPOLATION_H__

class idRenderWorld;
class idRenderWorldLocal;
class idRenderEntityLocal;
class idRenderLightLocal;
struct renderEntity_s;
struct renderLight_s;
struct renderView_s;

static const int INTERP_MAX_VIEWS = 4;		// scenes the game draws per frame that get a smooth camera

// called by the session
void	R_Interp_SetActive( idRenderWorld *world, bool active );
void	R_Interp_BeginTic( idRenderWorld *world );						// before each game tic
void	R_Interp_BeginFrame( idRenderWorld *world, float fraction );	// 0 = the previous tic, 1 = the current one

// called by the renderer
int		R_Interp_FramesSinceTic( void );	// frames drawn since the last tic: 0 without com_uncapFPS
void	R_Interp_EntityUpdate( idRenderWorldLocal *world, idRenderEntityLocal *def, const renderEntity_s *re );
void	R_Interp_LightUpdate( idRenderWorldLocal *world, idRenderLightLocal *light, const renderLight_s *rl );
void	R_Interp_ApplyWorld( idRenderWorldLocal *world );
void	R_Interp_RestoreWorld( idRenderWorldLocal *world );
void	R_Interp_View( idRenderWorldLocal *world, renderView_s &view );
// the joints to skin the entity with in this frame; clears its dynamic model when that shows another pose
const renderEntity_s *R_Interp_Pose( idRenderEntityLocal *def, renderEntity_s &copy );
void	R_Interp_FreePose( idRenderEntityLocal *def );

#endif /* !__FRAMEINTERPOLATION_H__ */
// End of Code Modification - Uncapped Frame Rate
