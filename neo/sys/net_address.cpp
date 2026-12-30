/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

/*
===============================================================================

	Reading, printing and comparing internet addresses, IPv4 and IPv6, the same on every system.

	Text forms:		1.2.3.4   1.2.3.4:27666   2001:db8::1   [2001:db8::1]:27666   fe80::1%eth0   name   name:27666
	An IPv6 address holds colons itself, so with a port it stands in brackets.

===============================================================================
*/

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "sys/net_address.h"
#include "sys/sys_public.h"

#ifdef _WIN32
	// part of advapi32 since Windows XP, the header for it asks for more setup than the one line it takes
	extern "C" BOOLEAN NTAPI SystemFunction036( PVOID buffer, ULONG size );
	#define CloseSocket		closesocket
#else
	#include <stdio.h>
	#include <unistd.h>
	#define CloseSocket		close
	#define SOCKET			int
	#define INVALID_SOCKET	-1
#endif

typedef struct {
	netadr_t				adr;
	int						prefixBits;
} netInterface_t;

static const int			MAX_INTERFACES = 64;
static netInterface_t		interfaces[MAX_INTERFACES];
static int					numInterfaces;

static const unsigned char	loopback4[4] = { 127, 0, 0, 1 };
static const unsigned char	loopback6[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
static const unsigned char	mapped4[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };		// ::ffff:1.2.3.4

/*
====================
Net_NetadrToSockadr
====================
*/
int Net_NetadrToSockadr( const netadr_t &a, struct sockaddr_storage &s ) {
	memset( &s, 0, sizeof( s ) );

	if ( a.type == NA_IP6 ) {
		struct sockaddr_in6 *s6 = (struct sockaddr_in6 *)&s;
		s6->sin6_family = AF_INET6;
		s6->sin6_port = htons( a.port );
		s6->sin6_scope_id = a.scopeId;
		memcpy( &s6->sin6_addr, a.ip6, sizeof( a.ip6 ) );
		return sizeof( *s6 );
	}
	if ( a.type == NA_IP || a.type == NA_LOOPBACK || a.type == NA_BROADCAST ) {
		struct sockaddr_in *s4 = (struct sockaddr_in *)&s;
		s4->sin_family = AF_INET;
		s4->sin_port = htons( a.port );
		if ( a.type == NA_BROADCAST ) {
			s4->sin_addr.s_addr = INADDR_BROADCAST;
		} else {
			memcpy( &s4->sin_addr, a.ip, sizeof( a.ip ) );
		}
		return sizeof( *s4 );
	}
	return 0;
}

/*
====================
Net_SockadrToNetadr

Clears all of it first: addresses of the other kind must not leave old bytes behind.
====================
*/
void Net_SockadrToNetadr( const struct sockaddr *s, netadr_t &a ) {
	memset( &a, 0, sizeof( a ) );
	a.type = NA_BAD;

	if ( s->sa_family == AF_INET ) {
		const struct sockaddr_in *s4 = (const struct sockaddr_in *)s;
		memcpy( a.ip, &s4->sin_addr, sizeof( a.ip ) );
		a.port = ntohs( s4->sin_port );
		a.type = memcmp( a.ip, loopback4, sizeof( a.ip ) ) == 0 ? NA_LOOPBACK : NA_IP;
	} else if ( s->sa_family == AF_INET6 ) {
		const struct sockaddr_in6 *s6 = (const struct sockaddr_in6 *)s;
		memcpy( a.ip6, &s6->sin6_addr, sizeof( a.ip6 ) );
		a.port = ntohs( s6->sin6_port );
		if ( memcmp( a.ip6, mapped4, sizeof( mapped4 ) ) == 0 ) {
			// an IPv4 address in IPv6 clothes. One player must never look like two
			memcpy( a.ip, a.ip6 + 12, sizeof( a.ip ) );
			memset( a.ip6, 0, sizeof( a.ip6 ) );
			a.type = memcmp( a.ip, loopback4, sizeof( a.ip ) ) == 0 ? NA_LOOPBACK : NA_IP;
			return;
		}
		// only link local addresses need the network card. Others would compare as different with it
		if ( a.ip6[0] == 0xfe && ( a.ip6[1] & 0xc0 ) == 0x80 ) {
			a.scopeId = s6->sin6_scope_id;
		}
		a.type = NA_IP6;
	}
}

/*
====================
Net_ParsePort
====================
*/
static bool Net_ParsePort( const char *s, int &port ) {
	port = 0;
	if ( !*s ) {
		return false;
	}
	for ( ; *s; s++ ) {
		if ( *s < '0' || *s > '9' ) {
			return false;
		}
		port = port * 10 + ( *s - '0' );
		if ( port > 65535 ) {
			return false;
		}
	}
	return true;
}

/*
====================
Net_SplitHostPort

"host" gets the part in front of the port. Without a port, port is 0.
====================
*/
static bool Net_SplitHostPort( const char *s, char *host, int hostSize, int &port ) {
	port = 0;
	while ( *s == ' ' || *s == '\t' ) {
		s++;
	}
	if ( *s == '[' ) {
		const char *end = strchr( s, ']' );
		if ( !end || end - s > hostSize ) {
			return false;
		}
		idStr::Copynz( host, s + 1, Min( hostSize, (int)( end - s ) ) );
		return end[1] == '\0' || ( end[1] == ':' && Net_ParsePort( end + 2, port ) );
	}

	const char *colon = strchr( s, ':' );
	if ( (int)strlen( s ) >= hostSize ) {
		return false;
	}
	idStr::Copynz( host, s, hostSize );
	if ( colon && !strchr( colon + 1, ':' ) ) {		// two or more colons: an IPv6 address without a port
		host[colon - s] = '\0';
		return Net_ParsePort( colon + 1, port );
	}
	return true;
}

/*
====================
Sys_StringToNetAdrs
====================
*/
int Sys_StringToNetAdrs( const char *s, netadr_t *list, int maxAdrs, bool doDNSResolve ) {
	char host[256];
	int port;

	if ( !s || !Net_SplitHostPort( s, host, sizeof( host ), port ) || !host[0] ) {
		return 0;
	}

	// getaddrinfo gives ::1 first on many systems, but NA_LOOPBACK is what the rest of the engine knows
	if ( idStr::Icmp( host, "localhost" ) == 0 && maxAdrs > 0 ) {
		memset( &list[0], 0, sizeof( list[0] ) );
		list[0].type = NA_LOOPBACK;
		memcpy( list[0].ip, loopback4, sizeof( loopback4 ) );
		list[0].port = port;
		return 1;
	}

	struct addrinfo hints;
	struct addrinfo *found = NULL;
	memset( &hints, 0, sizeof( hints ) );
	hints.ai_family = AF_UNSPEC;
	hints.ai_socktype = SOCK_DGRAM;
	hints.ai_flags = AI_NUMERICHOST;
	if ( getaddrinfo( host, NULL, &hints, &found ) != 0 ) {
		found = NULL;
		hints.ai_flags = 0;
		if ( !doDNSResolve || getaddrinfo( host, NULL, &hints, &found ) != 0 ) {
			return 0;
		}
	}

	int num = 0;
	for ( int pass = 0; pass < 2; pass++ ) {
		for ( struct addrinfo *info = found; info && num < maxAdrs; info = info->ai_next ) {
			if ( ( info->ai_family == AF_INET6 ) != ( pass == 0 ) ) {
				continue;
			}
			netadr_t adr;
			Net_SockadrToNetadr( info->ai_addr, adr );
			adr.port = port;
			if ( adr.type == NA_BAD ) {
				continue;
			}
			bool known = false;
			for ( int i = 0; i < num; i++ ) {
				known = known || Sys_CompareNetAdr( list[i], adr );
			}
			if ( !known ) {
				list[num++] = adr;
			}
		}
	}
	freeaddrinfo( found );
	return num;
}

/*
====================
Sys_StringToNetAdr

A single address for callers that can't try several: IPv4 if there is one, it works from everywhere.
====================
*/
bool Sys_StringToNetAdr( const char *s, netadr_t *a, bool doDNSResolve ) {
	netadr_t list[16];
	int num = Sys_StringToNetAdrs( s, list, 16, doDNSResolve );

	for ( int i = 0; i < num; i++ ) {
		if ( list[i].type != NA_IP6 || i == num - 1 ) {
			*a = list[i];
			return true;
		}
	}
	memset( a, 0, sizeof( *a ) );
	a->type = NA_BAD;
	return false;
}

/*
====================
Net_PrintIP6

The short form of RFC 5952: the longest run of zeros becomes "::".
====================
*/
static void Net_PrintIP6( const unsigned char ip6[16], char *s, int size ) {
	int group[8];
	int bestStart = -1;
	int bestLen = 1;

	for ( int i = 0; i < 8; i++ ) {
		group[i] = ( ip6[i * 2] << 8 ) | ip6[i * 2 + 1];
	}
	for ( int i = 0; i < 8; i++ ) {
		int len = 0;
		while ( i + len < 8 && group[i + len] == 0 ) {
			len++;
		}
		if ( len > bestLen ) {
			bestStart = i;
			bestLen = len;
		}
	}

	idStr text;
	for ( int i = 0; i < 8; i++ ) {
		if ( i == bestStart ) {
			text += "::";
			i += bestLen - 1;
			continue;
		}
		if ( i > 0 && i != bestStart + bestLen ) {
			text += ":";
		}
		text += va( "%x", group[i] );
	}
	idStr::Copynz( s, text.c_str(), size );
}

/*
====================
Sys_NetAdrToString

Main thread only, and the text is good until the fourth call after it.
====================
*/
const char *Sys_NetAdrToString( const netadr_t a ) {
	static int index = 0;
	static char buf[4][80];
	char *s = buf[index];
	index = ( index + 1 ) & 3;

	if ( a.type == NA_LOOPBACK ) {
		if ( a.port ) {
			idStr::snPrintf( s, 80, "localhost:%i", a.port );
		} else {
			idStr::snPrintf( s, 80, "localhost" );
		}
	} else if ( a.type == NA_IP ) {
		idStr::snPrintf( s, 80, "%i.%i.%i.%i:%i", a.ip[0], a.ip[1], a.ip[2], a.ip[3], a.port );
	} else if ( a.type == NA_IP6 ) {
		char ip6[48];
		Net_PrintIP6( a.ip6, ip6, sizeof( ip6 ) );
		if ( a.scopeId ) {
			idStr::snPrintf( s, 80, "[%s%%%u]:%i", ip6, a.scopeId, a.port );
		} else {
			idStr::snPrintf( s, 80, "[%s]:%i", ip6, a.port );
		}
	} else {
		idStr::snPrintf( s, 80, a.type == NA_BROADCAST ? "broadcast:%i" : "no address", a.port );
	}
	return s;
}

/*
====================
Net_SamePrefix
====================
*/
static bool Net_SamePrefix( const unsigned char *a, const unsigned char *b, int bits ) {
	if ( memcmp( a, b, bits / 8 ) != 0 ) {
		return false;
	}
	const int rest = bits & 7;
	return rest == 0 || ( ( a[bits / 8] ^ b[bits / 8] ) >> ( 8 - rest ) ) == 0;
}

/*
====================
Sys_CompareNetAdrBase

Compares without the port
====================
*/
bool Sys_CompareNetAdrBase( const netadr_t a, const netadr_t b ) {
	if ( a.type != b.type ) {
		return false;
	}
	switch ( a.type ) {
		case NA_LOOPBACK:
			return true;
		case NA_IP:
			return memcmp( a.ip, b.ip, sizeof( a.ip ) ) == 0;
		case NA_IP6:
			return memcmp( a.ip6, b.ip6, sizeof( a.ip6 ) ) == 0 && ( a.scopeId == b.scopeId || !a.scopeId || !b.scopeId );
		default:
			// happens as long as there is no server yet, nothing to report
			return false;
	}
}

/*
====================
Sys_CompareNetAdr
====================
*/
bool Sys_CompareNetAdr( const netadr_t &a, const netadr_t &b ) {
	return a.port == b.port && Sys_CompareNetAdrBase( a, b );
}

/*
====================
Sys_CompareNetAdrHousehold
====================
*/
bool Sys_CompareNetAdrHousehold( const netadr_t &a, const netadr_t &b ) {
	if ( a.type == NA_IP6 && b.type == NA_IP6 ) {
		return Net_SamePrefix( a.ip6, b.ip6, 64 );
	}
	return Sys_CompareNetAdrBase( a, b );
}

/*
====================
Sys_IsPublicAddress
====================
*/
bool Sys_IsPublicAddress( const netadr_t &a ) {
	if ( a.type == NA_IP6 ) {
		// 2000::/3 is all that is given out. 2001:db8:: is for books, 2002:: and 2001:0:: are old tunnels that rarely work
		if ( ( a.ip6[0] & 0xe0 ) != 0x20 ) {
			return false;
		}
		if ( a.ip6[0] == 0x20 && a.ip6[1] == 0x02 ) {
			return false;
		}
		return !( a.ip6[0] == 0x20 && a.ip6[1] == 0x01 &&
				( ( a.ip6[2] == 0x0d && a.ip6[3] == 0xb8 ) || ( a.ip6[2] == 0 && a.ip6[3] == 0 ) ) );
	}
	if ( a.type != NA_IP ) {
		return false;
	}
	const unsigned char *ip = a.ip;
	if ( ip[0] == 0 || ip[0] == 10 || ip[0] == 127 || ip[0] >= 224 ) {
		return false;
	}
	if ( ip[0] == 100 && ( ip[1] & 0xc0 ) == 64 ) {
		return false;		// the provider shares one address between many homes
	}
	// for books, tests and protocols, no home has one
	if ( ( ip[0] == 192 && ip[1] == 0 && ( ip[2] == 0 || ip[2] == 2 ) ) || ( ip[0] == 198 && ( ip[1] & 0xfe ) == 18 ) ||
			( ip[0] == 198 && ip[1] == 51 && ip[2] == 100 ) || ( ip[0] == 203 && ip[1] == 0 && ip[2] == 113 ) ) {
		return false;
	}
	return !( ( ip[0] == 172 && ( ip[1] & 0xf0 ) == 16 ) || ( ip[0] == 192 && ip[1] == 168 ) || ( ip[0] == 169 && ip[1] == 254 ) );
}

/*
====================
Net_ClearInterfaces
====================
*/
void Net_ClearInterfaces( void ) {
	numInterfaces = 0;
}

/*
====================
Net_AddInterface
====================
*/
void Net_AddInterface( const netadr_t &a, int prefixBits ) {
	if ( numInterfaces < MAX_INTERFACES && prefixBits > 0 ) {
		interfaces[numInterfaces].adr = a;
		interfaces[numInterfaces].prefixBits = prefixBits;
		numInterfaces++;
	}
}

/*
====================
Sys_IsLANAddress
====================
*/
bool Sys_IsLANAddress( const netadr_t adr ) {
#if ID_NOLANADDRESS
	common->Printf( "Sys_IsLANAddress: ID_NOLANADDRESS\n" );
	return false;
#endif

	if ( adr.type == NA_LOOPBACK ) {
		return true;
	}
	if ( adr.type == NA_IP6 ) {
		// this machine, or a link local address, which never gets past a router
		if ( memcmp( adr.ip6, loopback6, sizeof( loopback6 ) ) == 0 || ( adr.ip6[0] == 0xfe && ( adr.ip6[1] & 0xc0 ) == 0x80 ) ) {
			return true;
		}
	} else if ( adr.type != NA_IP ) {
		return false;
	}

	for ( int i = 0; i < numInterfaces; i++ ) {
		const netadr_t &own = interfaces[i].adr;
		if ( adr.type == NA_IP6 ) {
			if ( own.type == NA_IP6 && Net_SamePrefix( own.ip6, adr.ip6, interfaces[i].prefixBits ) ) {
				return true;
			}
		} else if ( own.type != NA_IP6 && Net_SamePrefix( own.ip, adr.ip, interfaces[i].prefixBits ) ) {
			return true;
		}
	}
	return false;
}

/*
====================
Sys_GetLocalAddresses

Asks the system which of its addresses it would use towards the internet. Connecting a UDP socket only looks up the
way, no packet leaves the machine. The targets are addresses reserved for documentation.
====================
*/
int Sys_GetLocalAddresses( netadr_t *list, int maxAdrs ) {
	static const unsigned char far4[4] = { 192, 0, 2, 1 };
	static const unsigned char far6[16] = { 0x20, 0x01, 0x0d, 0xb8, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
	int num = 0;

	for ( int pass = 0; pass < 2 && num < maxAdrs; pass++ ) {
		netadr_t target;
		memset( &target, 0, sizeof( target ) );
		target.type = pass == 0 ? NA_IP6 : NA_IP;
		target.port = 9;
		memcpy( target.ip, far4, sizeof( far4 ) );
		memcpy( target.ip6, far6, sizeof( far6 ) );

		struct sockaddr_storage s;
		socklen_t len = Net_NetadrToSockadr( target, s );
		SOCKET sock = socket( pass == 0 ? AF_INET6 : AF_INET, SOCK_DGRAM, IPPROTO_UDP );
		if ( sock == INVALID_SOCKET ) {
			continue;
		}
		if ( connect( sock, (const struct sockaddr *)&s, len ) == 0 ) {
			len = sizeof( s );
			if ( getsockname( sock, (struct sockaddr *)&s, &len ) == 0 ) {
				Net_SockadrToNetadr( (const struct sockaddr *)&s, list[num] );
				list[num].port = 0;
				if ( list[num].type == NA_IP || list[num].type == NA_IP6 ) {
					num++;
				}
			}
		}
		CloseSocket( sock );
	}
	return num;
}

/*
====================
Sys_RandomBytes
====================
*/
void Sys_RandomBytes( void *data, int size ) {
#ifdef _WIN32
	if ( SystemFunction036( data, size ) ) {
		return;
	}
#else
	FILE *f = fopen( "/dev/urandom", "rb" );
	if ( f ) {
		setvbuf( f, NULL, _IONBF, 0 );		// takes only what is asked for
		const size_t got = fread( data, 1, size, f );
		fclose( f );
		if ( got == (size_t)size ) {
			return;
		}
	}
#endif
	// a guessable secret is worse than none
	common->FatalError( "Sys_RandomBytes: the system gives no random numbers" );
}
