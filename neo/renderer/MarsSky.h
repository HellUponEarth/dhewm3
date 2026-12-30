// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef __MARSSKY_H__
#define __MARSSKY_H__

/*
================================================================================================

	The sky of Mars: haze, a sun, clouds of dust and storms in place of id's two sky pictures
	(textures/skies/desert and textures/skies/commoutside)

	Front end part. Finds the places of a level that are open to the sky, keeps the weather and tells the back end
	(Vulkan/vk_sky.cpp) both with every view. Nothing here is saved: the weather follows from the time of the level.

================================================================================================
*/

class idRenderWorldLocal;

const int MARS_SKY_MAX_SUNS = 4;

// one open place in view. The sun is a light of the back end only, no light of the level
typedef struct {
	idBounds		bounds;			// of the air under the sky and of the rooms that the sun can shine into from there
	uint64_t		areas;			// bit n: it can get to areas n, n + 64... (idRenderWorldLocal::LightReachAreas)
	const void *	id;				// the same one in every frame
} marsSun_t;

// how much of the sky each place sees, for the dust in the air
typedef struct {
	int				serial;			// changes with the level
	int				size[3];
	float			cell;
	idVec3			origin;
	const byte *	open;			// size[0] * size[1] * size[2], 255 = open to all sides
} marsAir_t;

typedef struct marsSkyView_s {
	float			time;			// seconds
	idVec3			sunDir;			// towards the sun
	idVec3			sunColor;		// of its light on a surface, in display values
	idVec3			dustColor;		// what the sky sends into the dust from all sides, in display values
	float			overcast;		// 0 = the evening of textures/skies/desert, 1 = the dark clouds of commoutside
	float			storm;			// 0 = clear, 1 = the storm is here
	float			front;			// 0 = none, 1 = the storm's wall has risen over the whole sky
	float			frontYaw;		// where it comes from
	float			flash, flashYaw;	// lightning inside of the storm
	idVec2			wind;			// how far the dust has been carried, in units
	int				numSuns;
	marsSun_t		suns[MARS_SKY_MAX_SUNS];
	marsAir_t		air;			// open == NULL: none
} marsSkyView_t;

class idMarsSky {
public:
							idMarsSky( void );

	void					Clear( void );
	// NULL when the level has no such sky or it is off. After the areas in view are known.
	const marsSkyView_t *	AddView( const idRenderWorldLocal &world, const viewDef_t *view );
	// is this area lit by a sun of the view last added? Its walls throw shadows from any distance then
	bool					AreaInSun( int area ) const;

private:
	typedef struct {
		idList<int>			areas;
		idBounds			bounds;
		bool				overcast;
		bool				inView;
	} openPlace_t;

	bool					built;			// also when it found nothing
	idList<openPlace_t>		places;
	idList<int>				placeOfArea;	// -1 = under a roof
	idList<byte>			open;
	marsAir_t				air;

	void					Build( const idRenderWorldLocal &world );
	void					BuildAir( const idRenderWorldLocal &world, const idList<const idRenderModel *> &models );
	uint64_t				ReachAreas( const idRenderWorldLocal &world, const openPlace_t &place ) const;
	void					SetWeather( marsSkyView_t &sky, int time ) const;
};

// one of the two materials that show this sky
bool						R_IsMarsSky( const idMaterial *material );

#endif /* !__MARSSKY_H__ */
