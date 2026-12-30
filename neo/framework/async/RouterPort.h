/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __ROUTERPORT_H__
#define __ROUTERPORT_H__

/*
===============================================================================

	Asks the home router of the player who hosts a game for an open port, so that friends can join without anybody
	setting up the router by hand. Uses UPnP, which games and consoles have used for this for twenty years.

	Talks only to the router in the player's own home, on a thread of its own because a router can take seconds
	to answer. The port is asked for an hour at a time and given back when the game ends, so that a crash doesn't
	leave it open. Off: net_portMapping 0.

===============================================================================
*/

typedef enum {
	ROUTER_IDLE,
	ROUTER_ASKING,
	ROUTER_OPEN,			// at least one way in, see routerPort_t
	ROUTER_FAILED
} routerState_t;

typedef struct {
	routerState_t	state;
	netadr_t		address;		// the home's address on the internet and the open port, NA_BAD if unknown
	bool			mapped;			// IPv4: the router passes on what arrives at that port
	bool			shared;			// IPv4: the router itself has no address of its own on the internet, so nobody gets in
	bool			pinhole;		// IPv6: the router's firewall lets the port through
} routerPort_t;

struct routerWork_s;

class idRouterPort {
public:
					idRouterPort();
					~idRouterPort();

	void			Open( int port, int port6 );	// returns at once. Asking for the same ports again does nothing
	void			Close( void );					// gives the port back
	routerPort_t	GetStatus( void ) const;

private:
	struct routerWork_s *	work;					// shared with the thread
};

#endif /* !__ROUTERPORT_H__ */
