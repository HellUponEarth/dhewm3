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

#ifndef __GAME_WATCHERS_H__
#define __GAME_WATCHERS_H__

#include "Entity.h"

// Severed heads whose eyes follow the player.
//
// Many heads of the game have eyes that turn towards a joint in front of them ( deform eyeball ); the AI moves that joint
// while they live. This moves it for heads that came off, slowly at first and in small jerks like real eyes, for as long as
// the player is near and in sight. When the player goes, the eyes stay where they looked last.
//
// Nothing is saved: it looks for severed heads a few times per second, so a loaded game has them again by itself.
class idWatchers {
public:
	void				Clear( void );
	void				Think( void );

private:
	enum { MAX_WATCHERS = 24 };
	typedef struct watcher_s {
		idEntityPtr<idEntity> ent;
		jointHandle_t	head;			// the eyes are in the space of this joint, bind pose
		jointHandle_t	aim[2];			// what the eyes look at
		idVec3			eye[2];
		float			reach;			// from the eye to the aim joint
		idVec3			front;
		idVec3			up;
		int				wakeTime;
		int				nextLook;		// when the eyes jump again
		bool			sees;
		idAngles		goal;
		idAngles		look;
		idVec3			last[2];		// where the aim joints were put
		int				ops;
	} watcher_t;
	idList<watcher_t>	list;
	int					nextSearch;

	void				Search( void );
	void				Add( idAnimatedEntity *ent );
};

extern idWatchers		watchers;

#endif /* !__GAME_WATCHERS_H__ */
