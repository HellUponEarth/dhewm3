/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __INTRODUCTION_H__
#define __INTRODUCTION_H__

/*
===============================================================================

	Ways to find a friend's game without a list of servers.

	Invite	A line of letters like D3-7K2M9-..., that the host sends to friends in any chat. It holds the addresses and
			the port of the host and nothing else, and works without anybody's server.

	idIntroduction
			For homes whose router opens no port. Both sides talk to a small server on the internet (net_introServer,
			tools/introserver) from the sockets they play with. It tells each the address of the other, both send at the
			same moment and both routers take the packets for answers ("hole punching"). If even that fails, the
			server can pass the packets on. Nothing is sent as long as net_introServer is empty, which is the default.

			Players never learn each other's address, only the host's is known to those who have the code.
			A reply counts only if it comes from the server's address and repeats our random number, and the
			server answers only after it has seen that the asking address is real (cookie). Without that, either
			could be used to flood somebody else.

===============================================================================
*/

const int			PORT_INTROSERVER		= 27670;
const int			MAX_PEER_ADDRESSES		= 8;		// ways to one host that are tried at once

// the invite for these addresses, "" if there is none among them. At most one of each kind
idStr				Invite_Encode( const netadr_t *list, int num );
// returns the number of addresses, 0 if the text is no invite or has a typing mistake
int					Invite_Decode( const char *text, netadr_t *list, int maxAdrs );
bool				Invite_IsInvite( const char *text );

typedef enum {
	INTRO_OFF,
	INTRO_ASKING,
	INTRO_READY,			// host: friends can use the code. Guest: got an address to try
	INTRO_NO_SERVER,		// no answer
	INTRO_UNKNOWN_CODE,
	INTRO_REFUSED			// the server is full
} introState_t;

class idIntroduction {
public:
						idIntroduction();

	static bool			IsAvailable( void );				// a server is set
	static bool			IsCode( const char *text );			// looks like the six letters of a host

	void				StartHost( idPort *port );
	void				StartGuest( idPort *port, const char *code );
	void				Stop( void );
	bool				IsRunning( void ) const { return port != NULL; }

	void				RunFrame( void );					// asks, asks again, keeps the way open
						// true if the message was from the introduction server or a hole punch and is dealt with
	bool				ProcessMessage( const netadr_t &from, const char *name, const idBitMsg &msg );

	introState_t		GetState( void ) const { return state; }
	const char *		GetCode( void ) const { return code.c_str(); }
						// guest: where the host may be, in the order they came
	int					GetPeers( netadr_t *list, int maxAdrs ) const;

private:
	struct link_t {			// IPv6 and IPv4 are asked separately, the server sees another address of us for each
		netadr_t		server;
		byte			cookie[8];
		bool			haveCookie;
		int				lastAsk;
		int				lastAnswer;
	};
	struct punch_t {
		netadr_t		to;
		byte			token[8];
		int				left;
		int				next;
	};
	static const int	MAX_PUNCHES = 32;

	idPort *			port;
	bool				host;
	introState_t		state;
	idStr				code;
	byte				number[8];			// repeated in every answer
	byte				secret[16];			// which host or guest this is, for the server only
	link_t				links[2];
	int					numLinks;
	int					startTime;
	punch_t				punches[MAX_PUNCHES];
	netadr_t			peers[MAX_PEER_ADDRESSES];
	int					numPeers;

	bool				Start( idPort *port );
	void				Ask( link_t &link );
	void				AddPunch( const netadr_t &to, const byte token[8] );
	void				AddPeer( const netadr_t &a );
};

#endif /* !__INTRODUCTION_H__ */
