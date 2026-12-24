/*
===========================================================================

Doom 3 GPL Source Code
Copyright (C) 1999-2011 id Software LLC, a ZeniMax Media company.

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

#include "sys/platform.h"
#include "renderer/ModelManager.h"

#include "Entity.h"
#include "Game_local.h"
#include "Gore.h"
#include "BloodFluid.h"

// Code Modification - Blood Fluid: See BloodFluid.h for the description.
// (interface only so far: the bodies follow)
idBloodFluid	bloodFluid;

idBloodFluid::idBloodFluid( void ) {}
bool idBloodFluid::Enabled( void ) { return false; }
void idBloodFluid::Clear( void ) {}
void idBloodFluid::Think( void ) {}
void idBloodFluid::AddWound( const bloodWound_t &wound ) {}
void idBloodFluid::Burst( const idVec3 &origin, const idVec3 &dir, float spread, float speed, float amount ) {}
void idBloodFluid::MoveWounds( idEntity *from, idEntity *to, const idList<jointHandle_t> &joints ) {}
void idBloodFluid::RemoveWounds( idEntity *ent, jointHandle_t joint ) {}
// End of Code Modification - Blood Fluid
