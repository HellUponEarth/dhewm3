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

/*
===============================================================================

	UDP and TCP sockets for Windows. posix/posix_net.cpp is the same for the other systems, change both.

===============================================================================
*/

#include "sys/platform.h"
#include "framework/Common.h"

#include "sys/win32/win_local.h"
#include "sys/net_address.h"	// Code Modification - Modern Multiplayer: text, comparing and LAN test moved there

#include <iptypes.h>
#include <iphlpapi.h>

static WSADATA	winsockdata;
static bool	winsockInitialized = false;

idCVar net_ip( "net_ip", "localhost", CVAR_SYSTEM, "local IP address" );
idCVar net_port( "net_port", "0", CVAR_SYSTEM | CVAR_INTEGER, "local IP port number" );
idCVar net_forceLatency( "net_forceLatency", "0", CVAR_SYSTEM | CVAR_INTEGER, "milliseconds latency" );
idCVar net_forceDrop( "net_forceDrop", "0", CVAR_SYSTEM | CVAR_INTEGER, "percentage packet loss" );
idCVar net_ipv6( "net_ipv6", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE, "use IPv6 as well as IPv4" );	// Code Modification - Modern Multiplayer

//=============================================================================


/*
====================
NET_ErrorString
====================
*/
const char *NET_ErrorString( void ) {
	int		code;

	code = WSAGetLastError();
	switch( code ) {
	case WSAEINTR: return "WSAEINTR";
	case WSAEBADF: return "WSAEBADF";
	case WSAEACCES: return "WSAEACCES";
	case WSAEDISCON: return "WSAEDISCON";
	case WSAEFAULT: return "WSAEFAULT";
	case WSAEINVAL: return "WSAEINVAL";
	case WSAEMFILE: return "WSAEMFILE";
	case WSAEWOULDBLOCK: return "WSAEWOULDBLOCK";
	case WSAEINPROGRESS: return "WSAEINPROGRESS";
	case WSAEALREADY: return "WSAEALREADY";
	case WSAENOTSOCK: return "WSAENOTSOCK";
	case WSAEDESTADDRREQ: return "WSAEDESTADDRREQ";
	case WSAEMSGSIZE: return "WSAEMSGSIZE";
	case WSAEPROTOTYPE: return "WSAEPROTOTYPE";
	case WSAENOPROTOOPT: return "WSAENOPROTOOPT";
	case WSAEPROTONOSUPPORT: return "WSAEPROTONOSUPPORT";
	case WSAESOCKTNOSUPPORT: return "WSAESOCKTNOSUPPORT";
	case WSAEOPNOTSUPP: return "WSAEOPNOTSUPP";
	case WSAEPFNOSUPPORT: return "WSAEPFNOSUPPORT";
	case WSAEAFNOSUPPORT: return "WSAEAFNOSUPPORT";
	case WSAEADDRINUSE: return "WSAEADDRINUSE";
	case WSAEADDRNOTAVAIL: return "WSAEADDRNOTAVAIL";
	case WSAENETDOWN: return "WSAENETDOWN";
	case WSAENETUNREACH: return "WSAENETUNREACH";
	case WSAENETRESET: return "WSAENETRESET";
	case WSAECONNABORTED: return "WSWSAECONNABORTEDAEINTR";
	case WSAECONNRESET: return "WSAECONNRESET";
	case WSAENOBUFS: return "WSAENOBUFS";
	case WSAEISCONN: return "WSAEISCONN";
	case WSAENOTCONN: return "WSAENOTCONN";
	case WSAESHUTDOWN: return "WSAESHUTDOWN";
	case WSAETOOMANYREFS: return "WSAETOOMANYREFS";
	case WSAETIMEDOUT: return "WSAETIMEDOUT";
	case WSAECONNREFUSED: return "WSAECONNREFUSED";
	case WSAELOOP: return "WSAELOOP";
	case WSAENAMETOOLONG: return "WSAENAMETOOLONG";
	case WSAEHOSTDOWN: return "WSAEHOSTDOWN";
	case WSASYSNOTREADY: return "WSASYSNOTREADY";
	case WSAVERNOTSUPPORTED: return "WSAVERNOTSUPPORTED";
	case WSANOTINITIALISED: return "WSANOTINITIALISED";
	case WSAHOST_NOT_FOUND: return "WSAHOST_NOT_FOUND";
	case WSATRY_AGAIN: return "WSATRY_AGAIN";
	case WSANO_RECOVERY: return "WSANO_RECOVERY";
	case WSANO_DATA: return "WSANO_DATA";
	default: return "NO ERROR";
	}
}

/*
====================
NET_IPSocket

family is AF_INET or AF_INET6. An IPv6 socket takes IPv6 only, IPv4 has its own.
====================
*/
// Code Modification - Modern Multiplayer: IPv6
int NET_IPSocket( int family, const char *net_interface, int port, netadr_t *bound_to ) {
	SOCKET				newsocket;
	struct sockaddr_storage	address;
	netadr_t			adr;
	unsigned long		_true = 1;
	int					i = 1;
	int					err;

	memset( &adr, 0, sizeof( adr ) );
	adr.type = family == AF_INET6 ? NA_IP6 : NA_IP;		// all zeros = every network card

	if( net_interface && net_interface[0] && idStr::Icmp( net_interface, "localhost" ) ) {
		netadr_t list[16];
		const int num = Sys_StringToNetAdrs( net_interface, list, 16, true );
		int use = 0;
		while( use < num && ( list[use].type == NA_IP6 ) != ( family == AF_INET6 ) ) {
			use++;
		}
		if( use == num ) {
			return 0;		// net_ip has no address of this kind
		}
		adr = list[use];
	}
	adr.port = port == PORT_ANY ? 0 : port;

	common->DPrintf( "Opening %s socket: %s:%i\n", family == AF_INET6 ? "IPv6" : "IP", net_interface ? net_interface : "localhost", port );

	if( ( newsocket = socket( family, SOCK_DGRAM, IPPROTO_UDP ) ) == INVALID_SOCKET ) {
		err = WSAGetLastError();
		if( err != WSAEAFNOSUPPORT ) {
			common->Printf( "WARNING: UDP_OpenSocket: socket: %s\n", NET_ErrorString() );
		}
		return 0;
	}

	// make it non-blocking
	if( ioctlsocket( newsocket, FIONBIO, &_true ) == SOCKET_ERROR ) {
		common->Printf( "WARNING: UDP_OpenSocket: ioctl FIONBIO: %s\n", NET_ErrorString() );
		closesocket( newsocket );
		return 0;
	}

	if( family == AF_INET6 ) {
		// the default on Windows, but not under every setup
		if( setsockopt( newsocket, IPPROTO_IPV6, IPV6_V6ONLY, (char *)&i, sizeof(i) ) == SOCKET_ERROR ) {
			common->Printf( "WARNING: UDP_OpenSocket: setsockopt IPV6_V6ONLY: %s\n", NET_ErrorString() );
			closesocket( newsocket );
			return 0;
		}
	} else if( setsockopt( newsocket, SOL_SOCKET, SO_BROADCAST, (char *)&i, sizeof(i) ) == SOCKET_ERROR ) {
		// make it broadcast capable
		common->Printf( "WARNING: UDP_OpenSocket: setsockopt SO_BROADCAST: %s\n", NET_ErrorString() );
		closesocket( newsocket );
		return 0;
	}

	// "nobody listens there" for one address would otherwise look like an empty socket and hold up everybody else
#ifndef SIO_UDP_CONNRESET
	#define SIO_UDP_CONNRESET _WSAIOW( IOC_VENDOR, 12 )
#endif
	BOOL report = FALSE;
	DWORD unused = 0;
	WSAIoctl( newsocket, SIO_UDP_CONNRESET, &report, sizeof( report ), NULL, 0, &unused, NULL, NULL );

	const int addressLen = Net_NetadrToSockadr( adr, address );
	if( bind( newsocket, (const struct sockaddr *)&address, addressLen ) == SOCKET_ERROR ) {
		common->Printf( "WARNING: UDP_OpenSocket: bind: %s\n", NET_ErrorString() );
		closesocket( newsocket );
		return 0;
	}

	// if the port was PORT_ANY, we need to query again to know the real port we got bound to
	// ( this used to be in idPort::InitForPort )
	if ( bound_to ) {
		int len = sizeof( address );
		getsockname( newsocket, (sockaddr *)&address, &len );
		Net_SockadrToNetadr( (sockaddr *)&address, *bound_to );
	}

	return newsocket;
}
// End of Code Modification - Modern Multiplayer

/*
==================
Net_WaitForUDPPacket
==================
*/
bool Net_WaitForUDPPacket( int netSocket, int netSocket6, int timeout ) {	// Code Modification - Modern Multiplayer: both sockets
	int					ret;
	fd_set				set;
	struct timeval		tv;

	if ( !netSocket && !netSocket6 ) {
		return false;
	}

	if ( timeout <= 0 ) {
		return true;
	}

	FD_ZERO( &set );
	// Code Modification - Modern Multiplayer
	if ( netSocket ) {
		FD_SET( (SOCKET)netSocket, &set );
	}
	if ( netSocket6 ) {
		FD_SET( (SOCKET)netSocket6, &set );
	}
	// End of Code Modification - Modern Multiplayer

	tv.tv_sec = 0;
	tv.tv_usec = timeout * 1000;

	ret = select( netSocket + 1, &set, NULL, NULL, &tv );

	if ( ret == -1 ) {
		common->DPrintf( "Net_WaitForUPDPacket select(): %s\n", strerror( errno ) );
		return false;
	}

	// timeout with no data
	if ( ret == 0 ) {
		return false;
	}

	return true;
}

/*
==================
Net_GetUDPPacket
==================
*/
bool Net_GetUDPPacket( int netSocket, netadr_t &net_from, char *data, int &size, int maxSize ) {
	int				ret;
	struct sockaddr_storage	from;		// Code Modification - Modern Multiplayer
	int				fromlen;
	int				err;

	if( !netSocket ) {
		return false;
	}

	fromlen = sizeof(from);
	ret = recvfrom( netSocket, data, maxSize, 0, (struct sockaddr *)&from, &fromlen );
	if ( ret == SOCKET_ERROR ) {
		err = WSAGetLastError();

		if( err == WSAEWOULDBLOCK || err == WSAECONNRESET ) {
			return false;
		}
		char	buf[1024];
		sprintf( buf, "Net_GetUDPPacket: %s\n", NET_ErrorString() );
		OutputDebugString( buf );
		return false;
	}

	Net_SockadrToNetadr( (const struct sockaddr *)&from, net_from );	// Code Modification - Modern Multiplayer

	if( ret == maxSize ) {
		char	buf[1024];
		sprintf( buf, "Net_GetUDPPacket: oversize packet from %s\n", Sys_NetAdrToString( net_from ) );
		OutputDebugString( buf );
		return false;
	}

	size = ret;

	return true;
}

/*
==================
Net_SendUDPPacket
==================
*/
void Net_SendUDPPacket( int netSocket, int length, const void *data, const netadr_t to ) {
	int				ret;
	struct sockaddr_storage	addr;		// Code Modification - Modern Multiplayer

	if( !netSocket ) {
		return;
	}

	// Code Modification - Modern Multiplayer
	const int addrLen = Net_NetadrToSockadr( to, addr );
	ret = sendto( netSocket, (const char *)data, length, 0, (const struct sockaddr *)&addr, addrLen );
	// End of Code Modification - Modern Multiplayer
	if( ret == SOCKET_ERROR ) {
		int err = WSAGetLastError();

		// wouldblock is silent
		if( err == WSAEWOULDBLOCK ) {
			return;
		}

		// some PPP links do not allow broadcasts and return an error
		if( ( err == WSAEADDRNOTAVAIL ) && ( to.type == NA_BROADCAST ) ) {
			return;
		}

		char	buf[1024];
		sprintf( buf, "Net_SendUDPPacket: %s\n", NET_ErrorString() );
		OutputDebugString( buf );
	}
}

/*
====================
Sys_InitNetworking
====================
*/
void Sys_InitNetworking( void ) {
	int		r;

	r = WSAStartup( MAKEWORD( 2, 2 ), &winsockdata );	// Code Modification - Modern Multiplayer: IPv6 came with version 2
	if( r ) {
		common->Printf( "WARNING: Winsock initialization failed, returned %d\n", r );
		return;
	}

	winsockInitialized = true;
	common->Printf( "Winsock Initialized\n" );

	PIP_ADAPTER_INFO pAdapterInfo;
	PIP_ADAPTER_INFO pAdapter = NULL;
	DWORD dwRetVal = 0;
	PIP_ADDR_STRING pIPAddrString;
	ULONG ulOutBufLen;
	bool foundloopback;

	Net_ClearInterfaces();	// Code Modification - Modern Multiplayer
	foundloopback = false;

	pAdapterInfo = (IP_ADAPTER_INFO *)malloc( sizeof( IP_ADAPTER_INFO ) );
	if( !pAdapterInfo ) {
		common->FatalError( "Sys_InitNetworking: Couldn't malloc( %u )", (unsigned int)sizeof( IP_ADAPTER_INFO ) );
	}
	ulOutBufLen = sizeof( IP_ADAPTER_INFO );

	// Make an initial call to GetAdaptersInfo to get
	// the necessary size into the ulOutBufLen variable
	if( GetAdaptersInfo( pAdapterInfo, &ulOutBufLen ) == ERROR_BUFFER_OVERFLOW ) {
		free( pAdapterInfo );
		pAdapterInfo = (IP_ADAPTER_INFO *)malloc( ulOutBufLen );
		if( !pAdapterInfo ) {
			common->FatalError( "Sys_InitNetworking: Couldn't malloc( %ld )", ulOutBufLen );
		}
	}

	if( ( dwRetVal = GetAdaptersInfo( pAdapterInfo, &ulOutBufLen) ) != NO_ERROR ) {
		// happens if you have no network connection
		common->Printf( "Sys_InitNetworking: GetAdaptersInfo failed (%ld).\n", dwRetVal );
	} else {
		pAdapter = pAdapterInfo;
		while( pAdapter ) {
			common->Printf( "Found interface: %s %s - ", pAdapter->AdapterName, pAdapter->Description );
			pIPAddrString = &pAdapter->IpAddressList;
			while( pIPAddrString ) {
				unsigned long ip_m;
				if( !idStr::Icmp( "127.0.0.1", pIPAddrString->IpAddress.String ) ) {
					foundloopback = true;
				}
				ip_m = ntohl( inet_addr( pIPAddrString->IpMask.String ) );
				//skip null netmasks
				if( !ip_m ) {
					common->Printf( "%s NULL netmask - skipped\n", pIPAddrString->IpAddress.String );
					pIPAddrString = pIPAddrString->Next;
					continue;
				}
				common->Printf( "%s/%s\n", pIPAddrString->IpAddress.String, pIPAddrString->IpMask.String );
				// Code Modification - Modern Multiplayer
				netadr_t adr;
				int bits = 0;
				while( bits < 32 && ( ip_m & ( 0x80000000u >> bits ) ) ) {
					bits++;
				}
				if( Sys_StringToNetAdr( pIPAddrString->IpAddress.String, &adr, false ) ) {
					Net_AddInterface( adr, bits );
				}
				// End of Code Modification - Modern Multiplayer
				pIPAddrString = pIPAddrString->Next;
			}
			pAdapter = pAdapter->Next;
		}
	}
	// for some retarded reason, win32 doesn't count loopback as an adapter...
	// Code Modification - Modern Multiplayer
	if( !foundloopback ) {
		common->Printf( "Sys_InitNetworking: adding loopback interface\n" );
		netadr_t loopback;
		Sys_StringToNetAdr( "127.0.0.1", &loopback, false );
		Net_AddInterface( loopback, 8 );
	}

	// GetAdaptersInfo only knows IPv4. Every home network with IPv6 uses 64 bits for the network
	ULONG size6 = 16 * 1024;
	for( int tries = 0; tries < 3; tries++ ) {
		IP_ADAPTER_ADDRESSES *adapters = (IP_ADAPTER_ADDRESSES *)malloc( size6 );
		if( !adapters ) {
			break;
		}
		const ULONG result = GetAdaptersAddresses( AF_INET6, GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER, NULL, adapters, &size6 );
		if( result == NO_ERROR ) {
			for( IP_ADAPTER_ADDRESSES *a = adapters; a; a = a->Next ) {
				for( IP_ADAPTER_UNICAST_ADDRESS *u = a->FirstUnicastAddress; u; u = u->Next ) {
					netadr_t adr;
					Net_SockadrToNetadr( u->Address.lpSockaddr, adr );
					if( adr.type == NA_IP6 ) {
						common->Printf( "Found IPv6 address: %s\n", Sys_NetAdrToString( adr ) );
						Net_AddInterface( adr, 64 );
					}
				}
			}
		}
		free( adapters );
		if( result != ERROR_BUFFER_OVERFLOW ) {
			break;
		}
	}
	// End of Code Modification - Modern Multiplayer
	free( pAdapterInfo );
}


/*
====================
Sys_ShutdownNetworking
====================
*/
void Sys_ShutdownNetworking( void ) {
	if ( !winsockInitialized ) {
		return;
	}
	WSACleanup();
	winsockInitialized = false;
}

//=============================================================================


#define MAX_UDP_MSG_SIZE	1400

typedef struct udpMsg_s {
	byte				data[MAX_UDP_MSG_SIZE];
	netadr_t			address;
	int					size;
	unsigned int		time;
	struct udpMsg_s *	next;
} udpMsg_t;

class idUDPLag {
public:
						idUDPLag( void );
						~idUDPLag( void );

	udpMsg_t *			sendFirst;
	udpMsg_t *			sendLast;
	udpMsg_t *			recieveFirst;
	udpMsg_t *			recieveLast;
	idBlockAlloc<udpMsg_t, 64> udpMsgAllocator;
};

idUDPLag::idUDPLag( void ) {
	sendFirst = sendLast = recieveFirst = recieveLast = NULL;
}

idUDPLag::~idUDPLag( void ) {
	udpMsgAllocator.Shutdown();
}

idUDPLag *udpPorts[65536];

/*
==================
idPort::idPort
==================
*/
idPort::idPort() {
	netSocket = 0;
	memset( &bound_to, 0, sizeof( bound_to ) );
	// Code Modification - Modern Multiplayer
	netSocket6 = 0;
	port6 = 0;
	// End of Code Modification - Modern Multiplayer
}

/*
==================
idPort::~idPort
==================
*/
idPort::~idPort() {
	Close();
}

/*
==================
InitForPort
==================
*/
bool idPort::InitForPort( int portNumber ) {
	netSocket = NET_IPSocket( AF_INET, net_ip.GetString(), portNumber, &bound_to );
	// Code Modification - Modern Multiplayer: IPv6 on the same port. Only net_ip can ask for a port without IPv4
	if ( net_ipv6.GetBool() ) {
		netadr_t bound6;
		if ( netSocket > 0 ) {
			netSocket6 = NET_IPSocket( AF_INET6, net_ip.GetString(), bound_to.port, &bound6 );
			if ( netSocket6 <= 0 && portNumber == PORT_ANY ) {
				netSocket6 = NET_IPSocket( AF_INET6, net_ip.GetString(), PORT_ANY, &bound6 );
			}
		} else if ( strchr( net_ip.GetString(), ':' ) ) {
			netSocket6 = NET_IPSocket( AF_INET6, net_ip.GetString(), portNumber, &bound6 );
		}
		if ( netSocket6 > 0 ) {
			port6 = bound6.port;
			if ( netSocket <= 0 ) {
				bound_to = bound6;
			}
		}
	}
	if ( netSocket <= 0 && netSocket6 <= 0 ) {
		netSocket = 0;
		netSocket6 = 0;
		memset( &bound_to, 0, sizeof( bound_to ) );
		return false;
	}
	netSocket = Max( netSocket, 0 );
	netSocket6 = Max( netSocket6, 0 );
	// End of Code Modification - Modern Multiplayer

	udpPorts[ bound_to.port ] = new idUDPLag;

	return true;
}

/*
==================
idPort::Close
==================
*/
void idPort::Close() {
	// Code Modification - Modern Multiplayer
	if ( netSocket || netSocket6 ) {
		if ( udpPorts[ bound_to.port ] ) {
			delete udpPorts[ bound_to.port ];
			udpPorts[ bound_to.port ] = NULL;
		}
		if ( netSocket ) {
			closesocket( netSocket );
		}
		if ( netSocket6 ) {
			closesocket( netSocket6 );
		}
		netSocket = 0;
		netSocket6 = 0;
		port6 = 0;
		memset( &bound_to, 0, sizeof( bound_to ) );
	}
	// End of Code Modification - Modern Multiplayer
}

/*
==================
idPort::GetPacket
==================
*/
bool idPort::GetPacket( netadr_t &from, void *data, int &size, int maxSize ) {
	udpMsg_t *msg;
	bool ret;

	while( 1 ) {

		// Code Modification - Modern Multiplayer
		ret = Net_GetUDPPacket( netSocket, from, (char *)data, size, maxSize ) || Net_GetUDPPacket( netSocket6, from, (char *)data, size, maxSize );
		// End of Code Modification - Modern Multiplayer
		if ( !ret ) {
			break;
		}

		if ( net_forceDrop.GetInteger() > 0 ) {
			if ( rand() < net_forceDrop.GetInteger() * RAND_MAX / 100 ) {
				continue;
			}
		}

		packetsRead++;
		bytesRead += size;

		if ( net_forceLatency.GetInteger() > 0 ) {

			assert( size <= MAX_UDP_MSG_SIZE );
			msg = udpPorts[ bound_to.port ]->udpMsgAllocator.Alloc();
			memcpy( msg->data, data, size );
			msg->size = size;
			msg->address = from;
			msg->time = Sys_Milliseconds();
			msg->next = NULL;
			if ( udpPorts[ bound_to.port ]->recieveLast ) {
				udpPorts[ bound_to.port ]->recieveLast->next = msg;
			} else {
				udpPorts[ bound_to.port ]->recieveFirst = msg;
			}
			udpPorts[ bound_to.port ]->recieveLast = msg;
		} else {
			break;
		}
	}

	if ( net_forceLatency.GetInteger() > 0 || ( udpPorts[ bound_to.port] && udpPorts[ bound_to.port ]->recieveFirst ) ) {

		msg = udpPorts[ bound_to.port ]->recieveFirst;
		if ( msg && msg->time <= Sys_Milliseconds() - net_forceLatency.GetInteger() ) {
			memcpy( data, msg->data, msg->size );
			size = msg->size;
			from = msg->address;
			udpPorts[ bound_to.port ]->recieveFirst = udpPorts[ bound_to.port ]->recieveFirst->next;
			if ( !udpPorts[ bound_to.port ]->recieveFirst ) {
				udpPorts[ bound_to.port ]->recieveLast = NULL;
			}
			udpPorts[ bound_to.port ]->udpMsgAllocator.Free( msg );
			return true;
		}
		return false;

	} else {
		return ret;
	}
}

/*
==================
idPort::GetPacketBlocking
==================
*/
bool idPort::GetPacketBlocking( netadr_t &from, void *data, int &size, int maxSize, int timeout ) {

	Net_WaitForUDPPacket( netSocket, netSocket6, timeout );	// Code Modification - Modern Multiplayer

	if ( GetPacket( from, data, size, maxSize ) ) {
		return true;
	}

	return false;
}

/*
==================
idPort::SendPacket
==================
*/
void idPort::SendPacket( const netadr_t to, const void *data, int size ) {
	udpMsg_t *msg;

	if ( to.type == NA_BAD ) {
		common->Warning( "idPort::SendPacket: bad address type NA_BAD - ignored" );
		return;
	}

	packetsWritten++;
	bytesWritten += size;

	if ( net_forceDrop.GetInteger() > 0 ) {
		if ( rand() < net_forceDrop.GetInteger() * RAND_MAX / 100 ) {
			return;
		}
	}

	if ( net_forceLatency.GetInteger() > 0 || ( udpPorts[ bound_to.port ] && udpPorts[ bound_to.port ]->sendFirst ) ) {

		assert( size <= MAX_UDP_MSG_SIZE );
		msg = udpPorts[ bound_to.port ]->udpMsgAllocator.Alloc();
		memcpy( msg->data, data, size );
		msg->size = size;
		msg->address = to;
		msg->time = Sys_Milliseconds();
		msg->next = NULL;
		if ( udpPorts[ bound_to.port ]->sendLast ) {
			udpPorts[ bound_to.port ]->sendLast->next = msg;
		} else {
			udpPorts[ bound_to.port ]->sendFirst = msg;
		}
		udpPorts[ bound_to.port ]->sendLast = msg;

		for ( msg = udpPorts[ bound_to.port ]->sendFirst; msg && msg->time <= Sys_Milliseconds() - net_forceLatency.GetInteger(); msg = udpPorts[ bound_to.port ]->sendFirst ) {
			Net_SendUDPPacket( msg->address.type == NA_IP6 ? netSocket6 : netSocket, msg->size, msg->data, msg->address );	// Code Modification - Modern Multiplayer
			udpPorts[ bound_to.port ]->sendFirst = udpPorts[ bound_to.port ]->sendFirst->next;
			if ( !udpPorts[ bound_to.port ]->sendFirst ) {
				udpPorts[ bound_to.port ]->sendLast = NULL;
			}
			udpPorts[ bound_to.port ]->udpMsgAllocator.Free( msg );
		}

	} else {
		Net_SendUDPPacket( to.type == NA_IP6 ? netSocket6 : netSocket, size, data, to );	// Code Modification - Modern Multiplayer
	}
}


//=============================================================================

/*
==================
idTCP::idTCP
==================
*/
idTCP::idTCP() {
	fd = 0;
	memset( &address, 0, sizeof( address ) );
}

/*
==================
idTCP::~idTCP
==================
*/
idTCP::~idTCP() {
	Close();
}

/*
==================
idTCP::Init
==================
*/
bool idTCP::Init( const char *host, short port ) {
	unsigned long	_true = 1;
	struct sockaddr_storage sadr;	// Code Modification - Modern Multiplayer

	if ( !Sys_StringToNetAdr( host, &address, true ) ) {
		common->Printf( "Couldn't resolve server name \"%s\"\n", host );
		return false;
	}
	// Code Modification - Modern Multiplayer
	if ( !address.port ) {
		address.port = port;
	}
	common->Printf( "\"%s\" resolved to %s\n", host, Sys_NetAdrToString( address ) );
	const int sadrLen = Net_NetadrToSockadr( address, sadr );
	// End of Code Modification - Modern Multiplayer

	if ( fd ) {
		common->Warning( "idTCP::Init: already initialized?" );
	}

	if ( ( fd = socket( sadr.ss_family, SOCK_STREAM, 0 ) ) == INVALID_SOCKET ) {	// Code Modification - Modern Multiplayer
		fd = 0;
		common->Printf( "ERROR: idTCP::Init: socket: %s\n", NET_ErrorString() );
		return false;
	}

	if ( connect( fd, (const struct sockaddr *)&sadr, sadrLen ) == SOCKET_ERROR ) {	// Code Modification - Modern Multiplayer
		common->Printf( "ERROR: idTCP::Init: connect: %s\n", NET_ErrorString() );
		closesocket( fd );
		fd = 0;
		return false;
	}

	// make it non-blocking
	if( ioctlsocket( fd, FIONBIO, &_true ) == SOCKET_ERROR ) {
		common->Printf( "ERROR: idTCP::Init: ioctl FIONBIO: %s\n", NET_ErrorString() );
		closesocket( fd );
		fd = 0;
		return false;
	}

	common->DPrintf( "Opened TCP connection\n" );
	return true;
}

/*
==================
idTCP::Close
==================
*/
void idTCP::Close() {
	if ( fd ) {
		closesocket( fd );
	}
	fd = 0;
}

/*
==================
idTCP::Read
==================
*/
int idTCP::Read( void *data, int size ) {
	int nbytes;

	if ( !fd ) {
		common->Printf("idTCP::Read: not initialized\n");
		return -1;
	}

	if ( ( nbytes = recv( fd, (char *)data, size, 0 ) ) == SOCKET_ERROR ) {
		if ( WSAGetLastError() == WSAEWOULDBLOCK ) {
			return 0;
		}
		common->Printf( "ERROR: idTCP::Read: %s\n", NET_ErrorString() );
		Close();
		return -1;
	}

	// a successful read of 0 bytes indicates remote has closed the connection
	if ( nbytes == 0 ) {
		common->DPrintf( "idTCP::Read: read 0 bytes - assume connection closed\n" );
		return -1;
	}

	return nbytes;
}

/*
==================
idTCP::Write
==================
*/
int idTCP::Write( void *data, int size ) {
	int nbytes;

	if ( !fd ) {
		common->Printf("idTCP::Write: not initialized\n");
		return -1;
	}

	if ( ( nbytes = send( fd, (char *)data, size, 0 ) ) == SOCKET_ERROR ) {
		common->Printf( "ERROR: idTCP::Write: %s\n", NET_ErrorString() );
		Close();
		return -1;
	}

	return nbytes;
}
