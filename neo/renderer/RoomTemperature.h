// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __ROOMTEMPERATURE_H__
#define __ROOMTEMPERATURE_H__

/*
================================================================================================

	Room Temperature

	Every room (portal area) of a level has a temperature in degrees Celsius. Below ROOM_TEMP_FROST its
	surfaces frost over, below ROOM_TEMP_BREATH the game shows the breath of the living, above
	ROOM_TEMP_SHIMMER the air shimmers. In between nothing is drawn and nothing costs anything.

	Where a room's temperature comes from, the first that says something wins:
	1. leveltemps.txt: a place ("at x y z") or the room's name, in the block of the level
	2. the map: "temperature" on the info_location of the room (the game passes it on)
	3. a word in the room's name ("freezer", "reactor"...), the "*" block of the built in table or of the file
	4. the level's own surfaces: open sky, lava, the flesh of hell
	5. "default" of the level's block
	Start a change in TEMP_BUILT_IN (RoomTemperature.cpp), or in a level with the roomTemp command.

	The back end (Vulkan/vk_temperature.cpp) reads the temperatures from a coarse volume over the whole level,
	so they change softly through a door. A level without a cold or hot room has no volume.

================================================================================================
*/

class idRenderWorldLocal;

const float ROOM_TEMP_MILD		= 18.0f;	// a room nobody said anything about
const float ROOM_TEMP_FROST		= 0.0f;
const float ROOM_TEMP_BREATH	= 7.0f;
const float ROOM_TEMP_SHIMMER	= 35.0f;
const float ROOM_TEMP_UNKNOWN	= -1000.0f;	// SetArea(): the caller only knows the room's name

// what a texel of the volume can hold (shaders/room_temperature.glsl has the same two numbers)
const float ROOM_TEMP_LOWEST	= -60.0f;
const float ROOM_TEMP_RANGE		= 160.0f;

typedef struct {
	idBounds		bounds;
	int				size[3];
	idList<byte>	texels;			// size[0] * size[1] * size[2], see ROOM_TEMP_LOWEST
	int				generation;		// another number after every change, in every world
	float			coldest, hottest;	// of the rooms
} roomTempVolume_t;

class idRoomTemperature {
public:
							idRoomTemperature( void );

	void					Clear( void );
	// the areas and their models are loaded; forgets what the game said about the level before
	void					LoadMap( const idRenderWorldLocal &world );

	// celsius ROOM_TEMP_UNKNOWN = by the name only
	void					SetArea( int areaNum, float celsius, const char *roomName );
	float					At( const idRenderWorldLocal &world, const idVec3 &point );
	// NULL = no room of the level is cold or hot enough to show
	const roomTempVolume_t *Volume( const idRenderWorldLocal &world );
	// hot air within sight of a view at origin
	bool					HotNear( const idVec3 &origin ) const;

	// the roomTemp command
	void					Describe( const idRenderWorldLocal &world, const idVec3 &point );
	void					Pin( const idRenderWorldLocal &world, const idVec3 &point, float celsius );
	void					Reload( void );		// leveltemps.txt changed

private:
	typedef enum {
		FROM_DEFAULT,
		FROM_SURFACES,
		FROM_WORD,
		FROM_MAP,
		FROM_FILE
	} source_t;

	typedef struct {
		idStr				name;			// of its info_location
		float				fromMap;		// ROOM_TEMP_UNKNOWN = the map says nothing
		float				fromSurfaces;
		float				celsius;
		source_t			source;
	} room_t;

	idStr					level;			// "mars_city1"
	idList<room_t>			rooms;			// one per area
	idList<idBounds>		hot;			// the hot rooms, a little larger
	roomTempVolume_t		volume;
	bool					haveVolume;
	bool					resolved;

	void					Resolve( const idRenderWorldLocal &world );
	void					Build( const idRenderWorldLocal &world );
};

void	R_RoomTemperature_Init( void );		// commands
void	R_RoomTemperature_Shutdown( void );
// frost and mist on the visor ("Add water and blood on the visor" draws them): once per view of the player
void	R_RoomTemperature_Visor( float celsius, int time );

#endif /* !__ROOMTEMPERATURE_H__ */
