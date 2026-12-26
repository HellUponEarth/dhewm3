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

#ifndef __FLUIDSERVICE_H__
#define __FLUIDSERVICE_H__

// Code Modification - Blood Fluid: an engine side particle fluid whose surface is drawn as real 3D geometry.
// Game DLLs get it through
//     common->GetAdditionalFunction( idCommon::FT_FluidService, (idCommon::FunctionPointer *)&getService, NULL )
// and fill it from their gore code (neo/game/BloodFluid.cpp).
//
// Why it is a service of the engine: the fluid is simulated and meshed on threads of its own, which a game DLL
// can't start safely (idlib's allocator is single threaded there), and its meshes are render models. The
// interface is plain arrays, so ports of other games can use it too.
//
// One frame of the game:
//     Collect()   the result of the last step, if it is done: changed meshes and new stains
//     Step()      hands over new blood and moved colliders and returns at once
// Neither waits for the threads. When a step takes longer than a frame, Collect returns false, the game keeps
// its input for the next frame, and the blood gets a bit slow instead of the game.
//
// Units, axes and winding are Doom 3's: inches, rows of an idMat3 are the local axes, clockwise is the front.
// All calls must come from the game thread.

class idRenderModel;
class idMaterial;

const int FLUID_SERVICE_VERSION = 1;
const int FLUID_MAX_COLLIDERS	= 64;

typedef struct fluidSettings_s {
	float					gravity[3];
	int						maxParticles;
	int						maxSurfaces;		// limit of render models
	float					maxMsec;			// a step that takes longer lowers the number of particles
	float					drySeconds;			// how long blood that came to rest stays 3D
	float					cellSize;			// detail of the surface, about a unit
	float					viewDistance;		// blood further from the view has no surface
	const idMaterial *		material;
} fluidSettings_t;

// blood that leaves a wound
typedef struct fluidEmit_s {
	float					origin[3];
	float					dir[3];
	float					baseVelocity[3];	// of the body the wound is in
	float					radius;
	float					spread;				// 0 = a jet, 1 = a half sphere
	float					speed;
	int						count;				// particles
} fluidEmit_t;

// something that moves and that blood runs over
typedef struct fluidCollider_s {
	int						id;					// >= 0, comes back with the stains it gets
	int						mesh;				// from AddMesh, or 0 = a box of halfExtents
	float					halfExtents[3];
	float					origin[3];
	float					axis[9];
} fluidCollider_t;

// a place that got bloody
typedef struct fluidStain_s {
	float					pos[3];
	float					normal[3];
	float					velocity[3];		// of the blood that hit it
	float					size;				// suggested diameter of the decal
	int						collider;			// id of the collider, -1 = the level
} fluidStain_t;

// one piece of the fluid's surface. index stays the same while the piece exists, so it can be bound to one
// render entity; origin zero and no rotation, the vertices are in world space.
typedef struct fluidSurface_s {
	int						index;
	idRenderModel *			model;				// NULL = this piece is gone
	float					mins[3];
	float					maxs[3];
	int						generation;			// put it into a shader parm, so the renderer notices the new mesh
} fluidSurface_t;

typedef struct fluidStats_s {
	int						particles;
	int						awake;
	int						limit;				// what maxMsec currently allows
	int						verts;
	int						surfaces;
	float					msec;				// of a step, on its own threads
} fluidStats_t;

class idFluidService {
public:
	virtual					~idFluidService( void ) {}
	virtual int				Version( void ) const = 0;

	// drops the level, all meshes and all blood; the game must have freed its render entities before
	virtual void			Reset( void ) = 0;

	// the level's collision triangles. triangleFlags may be NULL; 1 = blood that hits it is gone (sky)
	virtual void			SetWorld( const float *points, int numPoints, const int *indexes, const unsigned char *triangleFlags, int numTriangles ) = 0;
	// a door, lift or other solid model in its own space; valid until Reset. 0 = no triangles
	virtual int				AddMesh( const float *points, int numPoints, const int *indexes, int numTriangles ) = 0;

	// true: no step is running, the arrays hold what the last one changed and stay valid until Step or Reset
	virtual bool			Collect( const fluidSurface_t **surfaces, int *numSurfaces, const fluidStain_t **stains, int *numStains ) = 0;
	// only right after Collect returned true; false = nothing to do (no blood anywhere)
	virtual bool			Step( float seconds, const fluidSettings_t &settings, const float viewOrigin[3],
								const fluidEmit_t *emits, int numEmits, const fluidCollider_t *colliders, int numColliders ) = 0;
	virtual void			GetStats( fluidStats_t &stats ) const = 0;
};

// engine side
idFluidService *			Fluid_GetService( void );
// Blood of another color. It has its own drops, so the two colors never mix, and always runs on the processor: the graphics
// card's fluid is one global simulation. Few monsters need it.
idFluidService *			Fluid_GetSecondService( void );
void						Fluid_ShutdownService( void );
// End of Code Modification - Blood Fluid

#endif /* !__FLUIDSERVICE_H__ */
