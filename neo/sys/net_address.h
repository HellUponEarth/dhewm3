/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

#ifndef __SYS_NET_ADDRESS_H__
#define __SYS_NET_ADDRESS_H__

/*
===============================================================================

	Internet addresses, for the socket code of each system only (posix/posix_net.cpp, win32/win_net.cpp).
	Everybody else uses netadr_t and the functions in sys_public.h.

===============================================================================
*/

#ifdef _WIN32
	#include <winsock2.h>
	#include <ws2tcpip.h>
#else
	#include <sys/types.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <netdb.h>
#endif

#ifndef IPV6_V6ONLY
	#define IPV6_V6ONLY		27		// left out of the headers for old versions of Windows
#endif

// returns the length of the socket address, 0 if the type can't be sent to
int				Net_NetadrToSockadr( const netadr_t &a, struct sockaddr_storage &s );
				// NA_BAD for anything but IPv4 and IPv6
void			Net_SockadrToNetadr( const struct sockaddr *s, netadr_t &a );

				// the network cards, for Sys_IsLANAddress. prefixBits = how much of the address names the network
void			Net_ClearInterfaces( void );
void			Net_AddInterface( const netadr_t &a, int prefixBits );

#endif /* !__SYS_NET_ADDRESS_H__ */
