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

In addition, the Doom 3 Source Code is also subject to certain additional terms. You should have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public License which accompanied the Doom 3 Source Code.  If not, please request a copy in writing from id Software at the address below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

#ifndef __GAME_EDIT_H__
#define __GAME_EDIT_H__

#include "framework/DeclPDA.h"

#include "physics/Force_Drag.h"
#include "Entity.h"

class Player;

/*
===============================================================================

	Ingame cursor.

===============================================================================
*/

class idCursor3D : public idEntity {
public:
	CLASS_PROTOTYPE( idCursor3D );

							idCursor3D( void );
							~idCursor3D( void );

	void					Spawn( void );
	void					Present( void );
	void					Think( void );

	idForce_Drag			drag;
	idVec3					draggedPosition;
};


/*
===============================================================================

	Allows entities to be dragged through the world with physics.

===============================================================================
*/

class idDragEntity {
public:
							idDragEntity( void );
							~idDragEntity( void );

	void					Clear();
	void					Update( idPlayer *player );
	void					SetSelected( idEntity *ent );
	idEntity *				GetSelected( void ) const { return selected.GetEntity(); }
	void					DeleteSelected( void );
	void					BindSelected( void );
	void					UnbindSelected( void );

	// Code Modification - Carry Objects: dragging without the cursor, the player's own hands. See game_shared/Carry.cpp
	void					ClearCarry( void );
	void					SaveCarry( idSaveGame *savefile ) const;
	void					RestoreCarry( idRestoreGame *savefile );
	idEntity *				FindCarryable( idPlayer *player ) const;
	void					PickUp( idPlayer *player, idEntity *ent, const int weapon );
	void					Release( idPlayer *player, const float throwSpeed );
	bool					Steer( idPlayer *player );
	void					UpdateReleased( idPlayer *player );
	bool					CarriedHit( idPlayer *player, idEntity *ent, const trace_t &collision, const idVec3 &velocity );
	idEntity *				GetCarried( void ) const { return carried.GetEntity(); }
	int						GetCarryWeapon( void ) const { return carryWeapon; }
	float					CarrySpeedScale( void ) const;
	float					TooClose( const idPlayer *player ) const;

	int						carryTipTime;		// when the player may be told about the key again
	// End of Code Modification - Carry Objects

private:
	idEntityPtr<idEntity>	dragEnt;			// entity being dragged
	jointHandle_t			joint;				// joint being dragged
	int						id;					// id of body being dragged
	idVec3					localEntityPoint;	// dragged point in entity space
	idVec3					localPlayerPoint;	// dragged point in player space
	idStr					bodyName;			// name of the body being dragged
	idCursor3D *			cursor;				// cursor entity
	idEntityPtr<idEntity>	selected;			// last dragged entity

	// Code Modification - Carry Objects
	typedef struct {
		idEntityPtr<idEntity>	ent;
		int						time;			// when the player let go of it
		int						solidTime;		// it passes through the player at least until then
		bool					thrown;			// hurts what it hits
		bool					burst;			// a barrel that hit something and explodes now
	} releasedObject_t;

	idEntityPtr<idEntity>	carried;			// in the player's hands
	idMat3					carryAxis;			// of it, relative to the player's yaw
	int						carryWeapon;		// selected when it was picked up
	int						carryLostTime;		// when it was last where it should be
	float					carryTurn;			// degrees it is behind the view, not saved
	idList<releasedObject_t> released;			// still owned by the player
	// End of Code Modification - Carry Objects

	void					StopDrag( void );
};


/*
===============================================================================

	Handles ingame entity editing.

===============================================================================
*/
typedef struct selectedTypeInfo_s {
	idTypeInfo *typeInfo;
	idStr		textKey;
} selectedTypeInfo_t;

class idEditEntities {
public:
							idEditEntities( void );
	bool					SelectEntity( const idVec3 &origin, const idVec3 &dir, const idEntity *skip );
	void					AddSelectedEntity( idEntity *ent );
	void					RemoveSelectedEntity( idEntity *ent );
	void					ClearSelectedEntities( void );
	void					DisplayEntities( void );
	bool					EntityIsSelectable( idEntity *ent, idVec4 *color = NULL, idStr *text = NULL );
private:
	int						nextSelectTime;
	idList<selectedTypeInfo_t> selectableEntityClasses;
	idList<idEntity *>		selectedEntities;
};

#endif /* !__GAME_EDIT_H__ */
