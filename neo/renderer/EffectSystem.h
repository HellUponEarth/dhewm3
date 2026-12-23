/*
===========================================================================

Dhewm3Enhanced - Quake 4 effect runtime

This file is part of the Doom 3 GPL Source Code ("Doom 3 Source Code").

Doom 3 Source Code is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

Doom 3 Source Code is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Doom 3 Source Code.  If not, see <http://www.gnu.org/licenses/>.

===========================================================================
*/

// Code Modification - Quake 4 Effects: public interface of the clean-room effect runtime. It is our
// own interface, not Raven's: a game DLL reaches it through the engine extension registry
// (Com_GetEngineExtension( FX_SYSTEM_EXTENSION, FX_SYSTEM_VERSION )), and a ported game adapts its
// own effect calls to it. The runtime only exists under the Quake 4 game profile.

#ifndef __EFFECTSYSTEM_H__
#define __EFFECTSYSTEM_H__

#include "renderer/RenderWorld.h"

class idDeclEffect;
class idSoundWorld;

#define FX_SYSTEM_EXTENSION		"quake4.effects"
#define FX_SYSTEM_VERSION		1

typedef int fxHandle_t;			// 0 = no effect

typedef struct fxPlayParms_s {
	const idDeclEffect *	effect;
	idRenderWorld *			renderWorld;
	idSoundWorld *			soundWorld;			// NULL = no sounds
	idVec3					origin;
	idMat3					axis;				// [0] is the effect's forward direction
	idVec3					endOrigin;			// beams and other useEndOrigin values
	bool					hasEndOrigin;
	idVec3					gravity;			// world gravity vector, e.g. ( 0, 0, -1066 )
	float					shaderParms[MAX_ENTITY_SHADER_PARMS];	// 0-3 tint every particle
	float					attenuation;		// 0..1, the game's distance attenuation
	bool					loop;				// restart non-constant segments when they end
	bool					autoFree;			// free the handle when the effect has finished
	int						suppressSurfaceInViewID;
	int						allowSurfaceInViewID;
	bool					weaponDepthHack;
	int						soundListenerId;
} fxPlayParms_t;

// things only the game can do
typedef struct fxCallbacks_s {
	void *					userData;
	// spawn a debris entity; velocity is in world space
	void					( *SpawnEntity )( void *userData, const char *entityDef, const idVec3 &origin, const idMat3 &axis, const idVec3 &velocity );
} fxCallbacks_t;

class idEffectSystem {
public:
	virtual					~idEffectSystem() {}

	virtual void			SetCallbacks( const fxCallbacks_t *callbacks ) = 0;

	// returns 0 when the effect couldn't start
	virtual fxHandle_t		Play( const fxPlayParms_t &parms, int time ) = 0;
	// moves the effect; returns false when the handle is no longer valid
	virtual bool			Update( fxHandle_t handle, const fxPlayParms_t &parms, int time ) = 0;
	// stops spawning; live particles finish their life
	virtual void			Stop( fxHandle_t handle, int time ) = 0;
	// removes the effect at once and invalidates the handle
	virtual void			Free( fxHandle_t handle ) = 0;
	virtual bool			IsActive( fxHandle_t handle ) const = 0;
	virtual void			FreeAll( void ) = 0;

	// advances every effect to the given game time, call once per game frame
	virtual void			RunFrame( int time ) = 0;

	// strength of the camera shake and double vision at the view origin, 0 = none
	virtual float			GetShake( const idVec3 &viewOrigin, int time ) const = 0;
	virtual float			GetDoubleVision( const idVec3 &viewOrigin, int time ) const = 0;

	virtual const idDeclEffect *FindEffect( const char *name ) const = 0;
	// longest time the effect can run in ms, -1 = loops
	virtual int				GetDuration( const idDeclEffect *effect ) const = 0;
};

extern idEffectSystem *		effectSystem;	// NULL unless the Quake 4 profile is active

void						FX_Init( void );
void						FX_Shutdown( void );

#endif /* !__EFFECTSYSTEM_H__ */

// End of Code Modification - Quake 4 Effects
