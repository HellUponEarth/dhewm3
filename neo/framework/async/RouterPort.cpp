/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See framework/async/RouterPort.h.

// the C++ library first: the engine's headers define macros it can't take
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <thread>

#include "sys/platform.h"
#include "framework/Common.h"
#include "sys/sys_public.h"

#include "framework/async/RouterPort.h"

#ifndef MINIUPNP_STATICLIB
#define MINIUPNP_STATICLIB		// part of the engine, not a DLL
#endif
#include "libs/miniupnpc/include/miniupnpc.h"
#include "libs/miniupnpc/include/upnpcommands.h"
#include "libs/miniupnpc/include/upnperrors.h"

static const int	ROUTER_LEASE_SEC		= 3600;
static const int	ROUTER_RENEW_SEC		= 1500;		// twice within a lease, one renewal may fail
static const int	ROUTER_RETRY_SEC		= 60;
static const int	ROUTER_SEARCH_MSEC		= 2000;
static const int	ROUTER_CLOSE_MSEC		= 1500;		// how long quitting may wait for the router
static const int	ROUTER_OTHER_PORTS		= 4;		// tried if another game in the house already has the port

// Everything the thread touches. It never uses common, va or Sys_NetAdrToString, which are for the main thread
struct routerJob_t {
	std::mutex				lock;
	std::condition_variable	wake;
	bool					quit;
	bool					finished;
	int						port;
	int						port6;
	netadr_t				own6;
	char					own6Text[64];
	routerPort_t			status;
};

struct routerWork_s {
	std::shared_ptr<routerJob_t>	job;
};

/*
====================
Router_ParseIP4
====================
*/
static bool Router_ParseIP4( const char *s, netadr_t &a ) {
	int ip[4];
	char rest;
	memset( &a, 0, sizeof( a ) );
	a.type = NA_BAD;
	if ( sscanf( s, "%d.%d.%d.%d%c", &ip[0], &ip[1], &ip[2], &ip[3], &rest ) != 4 ) {
		return false;
	}
	for ( int i = 0; i < 4; i++ ) {
		if ( ip[i] < 0 || ip[i] > 255 ) {
			return false;
		}
		a.ip[i] = ip[i];
	}
	a.type = NA_IP;
	return true;
}

/*
====================
Router_Thread
====================
*/
static void Router_Thread( std::shared_ptr<routerJob_t> job ) {
	int			openPort = 0;			// what we hold at the router and have to give back
	char		pinhole[16] = "";
	UPNPUrls	urls;
	IGDdatas	data;
	bool		haveRouter = false;
	char		lanAddress[64] = "";	// this machine inside the house

	std::unique_lock<std::mutex> guard( job->lock );
	const int port = job->port;
	const int port6 = job->port6;
	const bool try6 = port6 != 0 && job->own6.type == NA_IP6;

	while ( !job->quit ) {
		guard.unlock();

		routerPort_t status;
		memset( &status, 0, sizeof( status ) );
		status.address.type = NA_BAD;
		status.state = ROUTER_FAILED;

		if ( !haveRouter ) {
			int error = 0;
			char wan[64] = "";
			UPNPDev *devices = upnpDiscover( ROUTER_SEARCH_MSEC, NULL, NULL, UPNP_LOCAL_PORT_ANY, 0, 2, &error );
			if ( devices ) {
				memset( &urls, 0, sizeof( urls ) );
				memset( &data, 0, sizeof( data ) );
				const int found = UPNP_GetValidIGD( devices, &urls, &data, lanAddress, sizeof( lanAddress ), wan, sizeof( wan ) );
				if ( found == UPNP_CONNECTED_IGD || found == UPNP_PRIVATEIP_IGD ) {
					haveRouter = true;
				} else if ( found != UPNP_NO_IGD ) {
					FreeUPNPUrls( &urls );
				}
				freeUPNPDevlist( devices );
			}
		}

		if ( haveRouter ) {
			char lease[16];
			char inside[16];
			char outside[16];
			char external[64] = "";
			D3_snprintfC99( lease, sizeof( lease ), "%d", ROUTER_LEASE_SEC );
			D3_snprintfC99( inside, sizeof( inside ), "%d", port );

			if ( UPNP_GetExternalIPAddress( urls.controlURL, data.first.servicetype, external ) == UPNPCOMMAND_SUCCESS ) {
				Router_ParseIP4( external, status.address );
				// a private address on the outside: the provider puts many homes behind one address
				status.shared = status.address.type == NA_IP && !Sys_IsPublicAddress( status.address );
			}

			for ( int i = 0; i < ROUTER_OTHER_PORTS && port != 0 && lanAddress[0]; i++ ) {
				const int tryPort = openPort ? openPort : port + i;
				if ( tryPort > 65535 ) {
					break;
				}
				D3_snprintfC99( outside, sizeof( outside ), "%d", tryPort );
				int result = UPNP_AddPortMapping( urls.controlURL, data.first.servicetype, outside, inside, lanAddress, "Doom 3", "UDP", NULL, lease );
				if ( result == 725 ) {
					// this router only knows ports without a time limit. It is given back like the others
					result = UPNP_AddPortMapping( urls.controlURL, data.first.servicetype, outside, inside, lanAddress, "Doom 3", "UDP", NULL, "0" );
				}
				if ( result == UPNPCOMMAND_SUCCESS ) {
					openPort = tryPort;
					status.mapped = true;
					status.address.port = tryPort;
					break;
				}
				if ( result != 718 || openPort ) {		// 718: somebody else has that port
					break;
				}
			}

			if ( try6 && urls.controlURL_6FC && urls.controlURL_6FC[0] ) {
				char inside6[16];
				D3_snprintfC99( inside6, sizeof( inside6 ), "%d", port6 );
				if ( pinhole[0] && UPNP_UpdatePinhole( urls.controlURL_6FC, data.IPv6FC.servicetype, pinhole, lease ) == UPNPCOMMAND_SUCCESS ) {
					status.pinhole = true;
				} else {
					char id[16] = "";
					// 17 = UDP, from anybody
					if ( UPNP_AddPinhole( urls.controlURL_6FC, data.IPv6FC.servicetype, "", "0", job->own6Text, inside6, "17", lease, id ) == UPNPCOMMAND_SUCCESS ) {
						memcpy( pinhole, id, sizeof( pinhole ) );
						status.pinhole = true;
					}
				}
			}
			if ( status.mapped || status.pinhole ) {
				status.state = ROUTER_OPEN;
			} else {
				FreeUPNPUrls( &urls );		// it may have been restarted, search again next time
				haveRouter = false;
			}
		}

		guard.lock();
		job->status = status;
		if ( !job->quit ) {
			job->wake.wait_for( guard, std::chrono::seconds( status.state == ROUTER_OPEN ? ROUTER_RENEW_SEC : ROUTER_RETRY_SEC ), [&]{ return job->quit; } );
		}
	}
	guard.unlock();

	if ( haveRouter ) {
		if ( openPort ) {
			char outside[16];
			D3_snprintfC99( outside, sizeof( outside ), "%d", openPort );
			UPNP_DeletePortMapping( urls.controlURL, data.first.servicetype, outside, "UDP", NULL );
		}
		if ( pinhole[0] ) {
			UPNP_DeletePinhole( urls.controlURL_6FC, data.IPv6FC.servicetype, pinhole );
		}
		FreeUPNPUrls( &urls );
	}

	guard.lock();
	job->finished = true;
	job->wake.notify_all();
}

/*
====================
idRouterPort::idRouterPort
====================
*/
idRouterPort::idRouterPort() {
	work = NULL;
}

/*
====================
idRouterPort::~idRouterPort
====================
*/
idRouterPort::~idRouterPort() {
	Close();
}

/*
====================
idRouterPort::Open
====================
*/
void idRouterPort::Open( int port, int port6 ) {
	if ( work ) {
		if ( work->job->port == port && work->job->port6 == port6 ) {
			return;
		}
		Close();
	}

	std::shared_ptr<routerJob_t> job = std::make_shared<routerJob_t>();
	job->quit = false;
	job->finished = false;
	job->port = port;
	job->port6 = port6;
	job->own6Text[0] = '\0';
	memset( &job->own6, 0, sizeof( job->own6 ) );
	memset( &job->status, 0, sizeof( job->status ) );
	job->status.state = ROUTER_ASKING;
	job->status.address.type = NA_BAD;

	netadr_t own[4];
	const int num = Sys_GetLocalAddresses( own, 4 );
	for ( int i = 0; i < num; i++ ) {
		if ( own[i].type == NA_IP6 && Sys_IsPublicAddress( own[i] ) ) {
			job->own6 = own[i];
			// without the brackets and the port
			idStr text = Sys_NetAdrToString( own[i] );
			text = text.Mid( 1, text.Find( ']' ) - 1 );
			idStr::Copynz( job->own6Text, text.c_str(), sizeof( job->own6Text ) );
			break;
		}
	}

	try {
		std::thread( Router_Thread, job ).detach();
	} catch ( const std::exception & ) {
		common->Printf( "couldn't start the thread that asks the router for a port\n" );
		return;
	}
	work = new routerWork_s;
	work->job = job;
}

/*
====================
idRouterPort::Close
====================
*/
void idRouterPort::Close( void ) {
	if ( !work ) {
		return;
	}
	// the thread keeps its share of the data, so a router that doesn't answer can't hold up the game
	std::shared_ptr<routerJob_t> job = work->job;
	delete work;
	work = NULL;

	std::unique_lock<std::mutex> guard( job->lock );
	job->quit = true;
	job->wake.notify_all();
	job->wake.wait_for( guard, std::chrono::milliseconds( ROUTER_CLOSE_MSEC ), [&]{ return job->finished; } );
}

/*
====================
idRouterPort::GetStatus
====================
*/
routerPort_t idRouterPort::GetStatus( void ) const {
	routerPort_t status;
	if ( work ) {
		std::lock_guard<std::mutex> guard( work->job->lock );
		status = work->job->status;
	} else {
		memset( &status, 0, sizeof( status ) );
		status.state = ROUTER_IDLE;
		status.address.type = NA_BAD;
	}
	return status;
}
