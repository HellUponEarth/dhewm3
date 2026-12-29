/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#include "sys/platform.h"
#include "idlib/math/Vector.h"
#include "framework/CVarSystem.h"
#include "sound/sound.h"

#include "sound/snd_doppler.h"

// On by default, the user asked for it in the whole game. Costs a few multiplications per sound, and one more
// OpenAL voice for the echo of a sound that moves fast (at most eight at once).
static idCVar s_doppler( "s_doppler", "1", CVAR_SOUND | CVAR_FLOAT | CVAR_ARCHIVE,
	"Doppler effect: moving things sound higher when they come closer and lower when they move away; 1 = as strong as in reality, 0 = off, original sound", 0.0f, 5.0f );

static const float	DOPPLER_SPEED_OF_SOUND	= 343.0f;	// meters per second
static const float	DOPPLER_MAX_SPEED		= 150.0f;	// meters per second; nothing flies that fast, so it was teleported
static const float	DOPPLER_SMOOTH			= 0.06f;	// seconds; monsters and head bobbing move in small jerks

/*
====================
Doppler_Enabled
====================
*/
bool Doppler_Enabled( void ) {
	return s_doppler.GetFloat() > 0.0f;
}

/*
====================
Doppler_UpdateMotion
====================
*/
void Doppler_UpdateMotion( soundMotion_t &motion, const idVec3 &origin, int gameTime ) {
	const int msec = gameTime - motion.lastTime;
	if ( motion.hasOrigin && msec == 0 ) {
		return;
	}
	if ( !motion.hasOrigin || msec < 0 || msec > 500 ) {
		motion.velocity.Zero();
		motion.hasVelocity = false;
	} else {
		const float seconds = msec * 0.001f;
		const idVec3 velocity = ( origin - motion.lastOrigin ) * ( DOOM_TO_METERS / seconds );
		if ( !( velocity.LengthSqr() < DOPPLER_MAX_SPEED * DOPPLER_MAX_SPEED ) ) {
			motion.velocity.Zero();			// also when the origin is no number
			motion.hasVelocity = false;
		} else if ( !motion.hasVelocity ) {
			motion.velocity = velocity;		// a rocket is at full speed at once
			motion.hasVelocity = true;
		} else {
			motion.velocity += ( velocity - motion.velocity ) * ( 1.0f - expf( -seconds / DOPPLER_SMOOTH ) );
		}
	}
	motion.lastOrigin = origin;
	motion.lastTime = gameTime;
	motion.hasOrigin = true;
}

/*
====================
Doppler_Pitch
====================
*/
float Doppler_Pitch( const soundMotion_t &listener, const idVec3 &arrive, const soundMotion_t &source, const idVec3 &leave ) {
	const float scale = s_doppler.GetFloat();
	const float limit = 0.5f * DOPPLER_SPEED_OF_SOUND;
	const float listenerSpeed = idMath::ClampFloat( -limit, limit, listener.velocity * arrive * scale );
	const float sourceSpeed = idMath::ClampFloat( -limit, limit, source.velocity * leave * scale );
	return idMath::ClampFloat( 0.5f, 2.0f, ( DOPPLER_SPEED_OF_SOUND + listenerSpeed ) / ( DOPPLER_SPEED_OF_SOUND - sourceSpeed ) );
}
