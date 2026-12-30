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

	UDP and TCP sockets for Linux, BSD and macOS. win32/win_net.cpp is the same for Windows, change both.

===============================================================================
*/

#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <sys/param.h>
#include <sys/ioctl.h>
#include <sys/uio.h>
#include <errno.h>
#include <sys/select.h>
#include <net/if.h>
#include <ifaddrs.h>

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "sys/sys_public.h"
#include "sys/net_address.h"	// Code Modification - Modern Multiplayer: text, comparing and LAN test moved there

#include "sys/posix/posix_public.h"

idPort clientPort, serverPort;

idCVar net_ip( "net_ip", "localhost", CVAR_SYSTEM, "local IP address" );
idCVar net_port( "net_port", "", CVAR_SYSTEM | CVAR_INTEGER, "local IP port number" );
idCVar net_ipv6( "net_ipv6", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE, "use IPv6 as well as IPv4" );	// Code Modification - Modern Multiplayer

/*
====================
NET_InitNetworking
====================
*/
// Code Modification - Modern Multiplayer: IPv6 addresses of the network cards too
void Sys_InitNetworking(void)
{
	struct ifaddrs *ifap, *ifp;

	Net_ClearInterfaces();

	if( getifaddrs( &ifap ) < 0 ) {
		common->FatalError( "InitNetworking: SIOCGIFCONF error - %s\n", strerror( errno ) );
		return;
	}

	for( ifp = ifap; ifp; ifp = ifp->ifa_next ) {
		if ( !ifp->ifa_addr || !ifp->ifa_netmask )
			continue;

		if ( ifp->ifa_addr->sa_family != AF_INET && ifp->ifa_addr->sa_family != AF_INET6 )
			continue;

		if ( !( ifp->ifa_flags & IFF_UP ) )
			continue;

		const unsigned char *mask;
		int maskBytes;
		if ( ifp->ifa_addr->sa_family == AF_INET6 ) {
			mask = (const unsigned char *)&( (struct sockaddr_in6 *)ifp->ifa_netmask )->sin6_addr;
			maskBytes = 16;
		} else {
			mask = (const unsigned char *)&( (struct sockaddr_in *)ifp->ifa_netmask )->sin_addr;
			maskBytes = 4;
		}
		int bits = 0;
		while ( bits < maskBytes * 8 && ( mask[bits / 8] & ( 0x80 >> ( bits & 7 ) ) ) ) {
			bits++;
		}

		netadr_t adr;
		Net_SockadrToNetadr( ifp->ifa_addr, adr );
		common->Printf( "found interface %s - %s/%d\n", ifp->ifa_name, Sys_NetAdrToString( adr ), bits );
		Net_AddInterface( adr, bits );
	}
	freeifaddrs(ifap);
}

/*
====================
IPSocket

family is AF_INET or AF_INET6. An IPv6 socket takes IPv6 only, IPv4 has its own.
====================
*/
static int IPSocket( int family, const char *net_interface, int port, netadr_t *bound_to = NULL ) {
	int newsocket;
	struct sockaddr_storage address;
	netadr_t adr;
	int i = 1;

	memset( &adr, 0, sizeof( adr ) );
	adr.type = family == AF_INET6 ? NA_IP6 : NA_IP;		// all zeros = every network card

	if ( net_interface && net_interface[0] && idStr::Icmp( net_interface, "localhost" ) ) {
		netadr_t list[16];
		const int num = Sys_StringToNetAdrs( net_interface, list, 16, true );
		int use = 0;
		while ( use < num && ( list[use].type == NA_IP6 ) != ( family == AF_INET6 ) ) {
			use++;
		}
		if ( use == num ) {
			return 0;		// net_ip has no address of this kind
		}
		adr = list[use];
	}
	adr.port = port == PORT_ANY ? 0 : port;

	common->Printf( "Opening %s socket: %s:%i\n", family == AF_INET6 ? "IPv6" : "IP", net_interface ? net_interface : "localhost", port );

	if ( ( newsocket = socket( family, SOCK_DGRAM, IPPROTO_UDP ) ) == -1 ) {
		if ( family == AF_INET6 && errno == EAFNOSUPPORT ) {
			common->Printf( "no IPv6 on this system\n" );
		} else {
			common->Printf( "ERROR: IPSocket: socket: %s\n", strerror( errno ) );
		}
		return 0;
	}
	// make it non-blocking
	int on = 1;
	if ( ioctl( newsocket, FIONBIO, &on ) == -1 ) {
		common->Printf( "ERROR: IPSocket: ioctl FIONBIO:%s\n",
				   strerror( errno ) );
		close( newsocket );
		return 0;
	}
	if ( family == AF_INET6 ) {
		if ( setsockopt( newsocket, IPPROTO_IPV6, IPV6_V6ONLY, (char *) &i, sizeof(i) ) == -1 ) {
			common->Printf( "ERROR: IPSocket: setsockopt IPV6_V6ONLY:%s\n", strerror( errno ) );
			close( newsocket );
			return 0;
		}
	} else if ( setsockopt( newsocket, SOL_SOCKET, SO_BROADCAST, (char *) &i, sizeof(i) ) == -1 ) {
		// make it broadcast capable
		common->Printf( "ERROR: IPSocket: setsockopt SO_BROADCAST:%s\n", strerror( errno ) );
		close( newsocket );
		return 0;
	}

	socklen_t len = Net_NetadrToSockadr( adr, address );
	if ( bind( newsocket, (const struct sockaddr *)&address, len ) == -1 ) {
		common->Printf( "ERROR: IPSocket: bind: %s\n", strerror( errno ) );
		close( newsocket );
		return 0;
	}

	if ( bound_to ) {
		len = sizeof( address );
		if ( getsockname( newsocket, (struct sockaddr *)&address, &len ) == -1 ) {
			common->Printf( "ERROR: IPSocket: getsockname: %s\n", strerror( errno ) );
			close( newsocket );
			return 0;
		}
		Net_SockadrToNetadr( (const struct sockaddr *)&address, *bound_to );
	}

	return newsocket;
}

/*
==================
ReadSocket
==================
*/
static bool ReadSocket( int netSocket, netadr_t &net_from, void *data, int &size, int maxSize ) {
	struct sockaddr_storage from;
	socklen_t fromlen = sizeof( from );

	if ( !netSocket ) {
		return false;
	}

	int ret = recvfrom( netSocket, data, maxSize, 0, (struct sockaddr *) &from, &fromlen );
	if ( ret == -1 ) {
		// those commonly happen, don't verbose
		if ( errno != EWOULDBLOCK && errno != ECONNREFUSED ) {
			common->DPrintf( "idPort::GetPacket recvfrom(): %s\n", strerror( errno ) );
		}
		return false;
	}
	Net_SockadrToNetadr( (const struct sockaddr *)&from, net_from );
	if ( ret >= maxSize || net_from.type == NA_BAD ) {
		return false;
	}
	size = ret;
	return true;
}
// End of Code Modification - Modern Multiplayer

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
idPort::Close
==================
*/
void idPort::Close() {
	if ( netSocket ) {
		close(netSocket);
		netSocket = 0;
	}
	// Code Modification - Modern Multiplayer
	if ( netSocket6 ) {
		close( netSocket6 );
		netSocket6 = 0;
	}
	port6 = 0;
	// End of Code Modification - Modern Multiplayer
	memset( &bound_to, 0, sizeof( bound_to ) );
}

/*
==================
idPort::GetPacket
==================
*/
bool idPort::GetPacket( netadr_t &net_from, void *data, int &size, int maxSize ) {
	// Code Modification - Modern Multiplayer
	return ReadSocket( netSocket, net_from, data, size, maxSize ) || ReadSocket( netSocket6, net_from, data, size, maxSize );
	// End of Code Modification - Modern Multiplayer
}

/*
==================
idPort::GetPacketBlocking
==================
*/
bool idPort::GetPacketBlocking( netadr_t &net_from, void *data, int &size, int maxSize, int timeout ) {
	fd_set				set;
	struct timeval		tv;
	int					ret;

	// Code Modification - Modern Multiplayer: wait on both sockets
	if ( !netSocket && !netSocket6 ) {
		return false;
	}

	if ( timeout < 0 ) {
		return GetPacket( net_from, data, size, maxSize );
	}

	FD_ZERO( &set );
	if ( netSocket ) {
		FD_SET( netSocket, &set );
	}
	if ( netSocket6 ) {
		FD_SET( netSocket6, &set );
	}

	tv.tv_sec = timeout / 1000;
	tv.tv_usec = ( timeout % 1000 ) * 1000;
	ret = select( Max( netSocket, netSocket6 ) + 1, &set, NULL, NULL, &tv );
	// End of Code Modification - Modern Multiplayer
	if ( ret == -1 ) {
		if ( errno == EINTR ) {
			common->DPrintf( "idPort::GetPacketBlocking: select EINTR\n" );
			return false;
		} else {
			common->Error( "idPort::GetPacketBlocking: select failed: %s\n", strerror( errno ) );
		}
	}

	if ( ret == 0 ) {
		// timed out
		return false;
	}
	return GetPacket( net_from, data, size, maxSize );	// Code Modification - Modern Multiplayer
}

/*
==================
idPort::SendPacket
==================
*/
void idPort::SendPacket( const netadr_t to, const void *data, int size ) {
	int ret;
	struct sockaddr_storage addr;

	if ( to.type == NA_BAD ) {
		common->Warning( "idPort::SendPacket: bad address type NA_BAD - ignored" );
		return;
	}

	// Code Modification - Modern Multiplayer
	const int sock = to.type == NA_IP6 ? netSocket6 : netSocket;
	if ( !sock ) {
		return;
	}

	const socklen_t len = Net_NetadrToSockadr( to, addr );
	ret = sendto( sock, data, size, 0, (struct sockaddr *) &addr, len );
	if ( ret == -1 && ( errno == ENETUNREACH || errno == EHOSTUNREACH || errno == EADDRNOTAVAIL ) ) {
		// joining tries every address of the host, and not every home has both kinds
		common->DPrintf( "no way to %s\n", Sys_NetAdrToString( to ) );
		return;
	}
	// End of Code Modification - Modern Multiplayer
	if ( ret == -1 ) {
		common->Printf( "idPort::SendPacket ERROR: to %s: %s\n", Sys_NetAdrToString( to ), strerror( errno ) );
	}
}

/*
==================
idPort::InitForPort
==================
*/
bool idPort::InitForPort( int portNumber ) {
	netSocket = IPSocket( AF_INET, net_ip.GetString(), portNumber, &bound_to );
	// Code Modification - Modern Multiplayer: IPv6 on the same port. Only net_ip can ask for a port without IPv4
	if ( net_ipv6.GetBool() ) {
		netadr_t bound6;
		if ( netSocket > 0 ) {
			netSocket6 = IPSocket( AF_INET6, net_ip.GetString(), bound_to.port, &bound6 );
			if ( netSocket6 <= 0 && portNumber == PORT_ANY ) {
				netSocket6 = IPSocket( AF_INET6, net_ip.GetString(), PORT_ANY, &bound6 );
			}
		} else if ( strchr( net_ip.GetString(), ':' ) ) {
			netSocket6 = IPSocket( AF_INET6, net_ip.GetString(), portNumber, &bound6 );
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
	return true;
}

//=============================================================================

/*
==================
idTCP::idTCP
==================
*/
idTCP::idTCP() {
	fd = 0;
	memset(&address, 0, sizeof(address));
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
	struct sockaddr_storage sadr;	// Code Modification - Modern Multiplayer
	if ( !Sys_StringToNetAdr( host, &address, true ) ) {
		common->Printf( "Couldn't resolve server name \"%s\"\n", host );
		return false;
	}
	// Code Modification - Modern Multiplayer
	if (!address.port) {
		address.port = port;
	}
	common->Printf( "\"%s\" resolved to %s\n", host, Sys_NetAdrToString( address ) );
	const socklen_t sadrLen = Net_NetadrToSockadr( address, sadr );
	// End of Code Modification - Modern Multiplayer

	if (fd) {
		common->Warning("idTCP::Init: already initialized?\n");
	}

	if ((fd = socket(sadr.ss_family, SOCK_STREAM, 0)) == -1) {	// Code Modification - Modern Multiplayer
		fd = 0;
		common->Printf("ERROR: idTCP::Init: socket: %s\n", strerror(errno));
		return false;
	}

	if ( connect( fd, (const sockaddr *)&sadr, sadrLen ) == -1 ) {	// Code Modification - Modern Multiplayer
		common->Printf( "ERROR: idTCP::Init: connect: %s\n", strerror( errno ) );
		close( fd );
		fd = 0;
		return false;
	}

	int status;
	if ((status = fcntl(fd, F_GETFL, 0)) != -1) {
		status |= O_NONBLOCK; /* POSIX */
		status = fcntl(fd, F_SETFL, status);
	}
	if (status == -1) {
		common->Printf("ERROR: idTCP::Init: fcntl / O_NONBLOCK: %s\n", strerror(errno));
		close(fd);
		fd = 0;
		return false;
	}

	common->DPrintf("Opened TCP connection\n");
	return true;
}

/*
==================
idTCP::Close
==================
*/
void idTCP::Close() {
	if (fd) {
		close(fd);
	}
	fd = 0;
}

/*
==================
idTCP::Read
==================
*/
int idTCP::Read(void *data, int size) {
	int nbytes;

	if (!fd) {
		common->Printf("idTCP::Read: not initialized\n");
		return -1;
	}

#if defined(_GNU_SOURCE) && defined(TEMP_FAILURE_RETRY)
	// handle EINTR interrupted system call with TEMP_FAILURE_RETRY -  this is probably GNU libc specific
	if ( ( nbytes = TEMP_FAILURE_RETRY( read( fd, data, size ) ) ) == -1 ) {
#else
	do {
	  nbytes = read( fd, data, size );
	} while ( nbytes == -1 && errno == EINTR );
	if ( nbytes == -1 ) {
#endif
		if (errno == EAGAIN) {
			return 0;
		}
		common->Printf("ERROR: idTCP::Read: %s\n", strerror(errno));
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

static void got_SIGPIPE( int signum ) {
	common->Printf( "idTCP: SIGPIPE\n" );
}

int	idTCP::Write(void *data, int size) {
	int nbytes;

	if ( !fd ) {
		common->Printf( "idTCP::Write: not initialized\n");
		return -1;
	}

	struct sigaction bak_action;
	struct sigaction action;

	action.sa_handler = got_SIGPIPE;
	sigemptyset( &action.sa_mask );
	action.sa_flags = 0;

	if ( sigaction( SIGPIPE, &action, &bak_action ) != 0 ) {
		common->Printf( "ERROR: idTCP::Write: failed to set temporary SIGPIPE handler\n" );
		Close();
		return -1;
	}

#if defined(_GNU_SOURCE) && defined(TEMP_FAILURE_RETRY)
	// handle EINTR interrupted system call with TEMP_FAILURE_RETRY -  this is probably GNU libc specific
	if ( ( nbytes = TEMP_FAILURE_RETRY ( write( fd, data, size ) ) ) == -1 ) {
#else
	  do {
		nbytes = write( fd, data, size );
	  } while ( nbytes == -1 && errno == EINTR );
	  if ( nbytes == -1 ) {
#endif
		common->Printf( "ERROR: idTCP::Write: %s\n", strerror( errno ) );
		Close();
		return -1;
	}

	if ( sigaction( SIGPIPE, &bak_action, NULL ) != 0 ) {
		common->Printf( "ERROR: idTCP::Write: failed to reset SIGPIPE handler\n" );
		Close();
		return -1;
	}

	return nbytes;
}
