/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __DECALVOLUMES_H__
#define __DECALVOLUMES_H__

/*
===============================================================================

	Decal volumes: bullet holes, scorch marks and blood as boxes instead of
	triangles.

	The old way (ModelDecal.cpp, ModelOverlay.cpp) cuts a piece out of every
	mesh a decal touches, and draws the pieces. Its cost grows with the
	triangles below the decal and with every decal that was ever made. Here a
	decal is one record of 128 bytes that never changes after it was made. The
	graphics card sorts the records into blocks of the view, and each pixel
	reads the few that its block has (Vulkan/vk_decals.cpp).

	A record belongs to a receiver, and its box is in the receiver's own space:

	  the level		world space
	  a door, a crate	the entity's space, so the decal moves with it
	  a body			the space of the model's rest pose, so the blood stays
						where it hit the skin however the body bends

	Start here to change what a decal does when it is made; to change how it
	looks, start at Vulkan/shaders/decals_apply.comp.

	r_decalVolumes 0 brings the old way back, with the decals that are there.

===============================================================================
*/

class idRenderWorldLocal;
class idRenderEntityLocal;
struct viewDef_s;

// how a decal's material goes onto the surface. Mirrored in shaders/decals_common.glsl.
typedef enum {
	DECALMODE_NONE = -1,		// can't be a volume: the old way draws it
	DECALMODE_STACKED,			// covers what is below it, newer ones on top
	DECALMODE_JOINED,			// wet: overlapping ones become one layer
	DECALMODE_LIQUID,			// the same for a clear liquid that tints what is below (blood)
	DECALMODE_FILTER			// unlit, multiplies the surface: id's bullet holes and scorch marks
} decalMode_t;

decalMode_t				R_DecalVolumeMode( const idMaterial *material );

const int MAX_DECAL_MATERIALS = 254;		// in use at once; 8 bits in a record

// info of a record: material | DECAL_* | fade depth / box depth as unorm16 << 16
const uint32_t DECAL_PERSPECTIVE	= 1 << 8;	// s and t are divided by z
const uint32_t DECAL_BODY			= 1 << 9;	// in the rest pose. Neither fades nor takes the material's decalInfo colors
const uint32_t DECAL_DRIES			= 1 << 10;	// DECAL_BODY that does fade by the decalInfo
const uint32_t DECAL_LEVEL			= 1 << 10;	// without DECAL_BODY: one that id put there, only for the rays. startTime = the part of 0..1 it covers
const uint32_t DECAL_WEAPON			= 1 << 11;	// on the player's gun, whose depth isn't the real one
const uint32_t DECAL_SOAKED			= 1 << 12;	// blood in the cloth of a body; the shader makes the shape
const uint32_t DECAL_BEAD			= 1 << 13;	// a drop on it
const uint32_t DECAL_PATCH			= 1 << 14;	// with DECAL_SOAKED: a large one around a wound
const uint32_t DECAL_POOL			= 1 << 15;	// blood on the floor; the shader makes the shape
const uint32_t DECAL_FREE			= 0xffffffff;	// this slot has no decal

// what a pixel needs, 64 bytes. Mirrored in shaders/decals_common.glsl.
typedef struct {
	float				s[4], t[4], z[4];	// dot( row, ( p, 1 ) ): inside the box when all are in 0..1. z grows into the surface
	uint32_t			info;
	int					startTime;
	uint32_t			order;				// newer decals have larger ones
	uint32_t			receiver;			// entity index + 1, 0 = the level
} decalVolume_t;

// what the sorting into blocks needs, 64 bytes
typedef struct {
	float				center[3];
	uint32_t			space;				// index into the view's spaces
	float				axis[3][4];			// from the center to the middle of three sides
} decalBox_t;

// a mesh of a body with blood on it: the vertexes in the rest pose. Found by the index list, which all poses share.
typedef struct decalRestMesh_s {
	const glIndex_t *	indexes;
	uint32_t			id;					// never used again for another mesh
	int					numVerts;
	const idVec3 *		xyz;
} decalRestMesh_t;

// everything the back end needs, in frame memory: it runs while the game makes the next decals
typedef struct decalVolumesView_s {
	uint32_t			store;				// which world's decals
	uint32_t			serial;				// of the newest change that is included
	int					time;
	int					numSlots;			// slots after this one were never used
	int					numUpdates;			// changed since the back end's last answer
	int *				updateSlots;
	decalVolume_t *		updateVolumes;
	decalBox_t *		updateBoxes;
	int					numSpaces;			// 0 = the world
	float				(*spaces)[12];		// rows of the matrix to world space
	int					numMaterials;
	const idMaterial **	materials;
	const float **		registers;
	int					numRestMeshes;
	decalRestMesh_t *	restMeshes;
} decalVolumesView_t;

// a decal as the game asked for it, so that r_decalVolumes can be switched with decals around
typedef struct {
	int					entity;				// -1 = everything around it
	idFixedWinding		winding;
	idVec3				origin;
	bool				parallel;
	float				fadeDepth;
	const idMaterial *	material;
	int					startTime;
	int					endTime;
	int					decalId;
} decalRequest_t;

/*
===============================================================================

	idDecalVolumes

	All decal boxes of a level.

===============================================================================
*/

class idDecalVolumes {
public:
						idDecalVolumes();

	// r_decalVolumes, and a renderer that can draw them
	static bool			Enabled( void );

	void				Clear( void );

	// Works out the box of a decal. False = it can't be a volume.
	bool				BeginDecal( const idFixedWinding &winding, const idVec3 &origin, bool parallel, float fadeDepth,
							const idMaterial *material, int startTime, int decalId );
	// then puts it onto the level or an entity
	void				AddToLevel( const idRenderWorldLocal *world );
	void				AddToEntity( const idRenderEntityLocal *def );
	// Blood on a body, see idRenderWorldLocal::ProjectOverlay(). False = not taken.
	// startTime 0 = it stays, else it goes by the material's decalInfo like those on the level.
	bool				AddToBody( idRenderEntityLocal *def, const idPlane axis[2], const idMaterial *material, int startTime );

	// The same for the skin around one point, without a trace. inward: into the body. shape and id: see idRenderWorld::ProjectSkinOverlay()
	bool				AddToSkin( idRenderEntityLocal *def, const idPlane axis[2], const idMaterial *material, const idVec3 &point, const idVec3 &inward, int joint, int shape, int id );

	// A pool on the level that takes the place of the one with the same id. See idRenderWorld::ProjectPool()
	bool				AddPool( const idRenderWorldLocal *world, const idVec3 &origin, const idVec3 &normal, float radius, float depth, const idMaterial *material, int startTime, int id );

	void				Expire( int decalId );
	void				RemoveFromEntity( int entity, bool body );
	// The entity gets another model: a carved copy has the same rest pose, so the blood can stay
	void				ChangeModel( const idRenderEntityLocal *def, const idRenderModel *next );

	// for the switch
	void				Note( const decalRequest_t &request );
	void				FollowSwitch( idRenderWorldLocal *world );

	// what the back end needs for this view, NULL = no decals
	decalVolumesView_t *	AddView( const viewDef_s *view );
	void				PrintStats( void ) const;

private:
	typedef struct {
		uint32_t		serial;				// of the last change
		bool			used;
		bool			body;
		int				entity;				// -1 = the level
		int				decalId;
		int				endTime;
		int				area;				// of the level, -1 = not known
		int				space;
	} slotInfo_t;

	typedef struct {
		int				entity;				// -1 = the world
		int				joint;				// -1 = the entity's own space
		int				users;				// 0 = free
		float			rest[12];			// the joint in the rest pose
	} space_t;

	uint32_t			id;
	uint32_t			serial;
	uint32_t			lastOrder;
	int					numUsed;
	int					nextExpiry;
	bool				wasEnabled;
	int					keptBody;		// ChangeModel(): entity whose blood outlives its model
	idList<decalVolume_t>	volumes;	// these three have the same indexes
	idList<decalBox_t>	boxes;
	idList<slotInfo_t>	slots;
	idList<int>			freeSlots;
	idList<space_t>		spaces;
	idList<const idMaterial *>	materials;
	idList<int>			entityDecals;	// how many an entity has, so that the many without any are dealt with at once
	idList<decalRequest_t>	requests;
	idVec3				viewOrigin;		// of the last view
	int					viewCount;

	struct {								// BeginDecal()
		int				endTime, decalId;
		decalVolume_t	volume;
		idVec3			center;
		idVec3			axis[3];
	} pending;

	void				PutOnSkin( const idRenderEntityLocal *def, const class idRenderModelMD5 *model, const idPlane axis[2], int material, const idVec3 &point,
							const idVec3 &inward, int joint, float halfDepth, uint32_t flags, uint32_t order, int startTime, int endTime, int decalId );
	void				LimitBody( int entity );
	int					FindMaterial( const idMaterial *material );
	int					FindSpace( int entity, int joint );
	int					AllocSlot( void );
	void				FreeSlot( int slot );
	void				Evict( void );
	void				RemoveExpired( int time );
	void				MakeVolume( const idVec3 &origin, const idMat3 &axis, decalVolume_t &volume, decalBox_t &box ) const;
	int					Add( const decalVolume_t &volume, const decalBox_t &box, int entity, int endTime, int decalId );
};

// The last change the back end has on the graphics card. Until it says so, every view brings the change again, so a view
// that is never drawn loses nothing.
void					R_DecalVolumes_SetSent( uint32_t store, uint32_t serial );

void					R_DecalVolumesInfo_f( const idCmdArgs &args );

#endif /* !__DECALVOLUMES_H__ */
