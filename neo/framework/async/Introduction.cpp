/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// See framework/async/Introduction.h. The server is tools/introserver/introserver.py, change both together.

#include "sys/platform.h"
#include "idlib/BitMsg.h"
#include "idlib/hashing/CRC32.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/async/MsgChannel.h"
#include "sys/sys_public.h"

#include "framework/async/Introduction.h"

static idCVar net_introServer( "net_introServer", "", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"address of an introduction server, which helps players behind home routers find each other. Empty: nobody is contacted" );
static idCVar net_introRelay( "net_introRelay", "1", CVAR_SYSTEM | CVAR_BOOL | CVAR_ARCHIVE | CVAR_NOCHEAT,
	"let the introduction server pass on the game's packets if there is no direct way to the host" );

static const int	INTRO_VERSION			= 1;
static const int	INTRO_PADDED_SIZE		= 200;		// questions are longer than the answers, so nobody gains by faking them
static const int	INTRO_ASK_MSEC			= 1000;
static const int	INTRO_KEEP_MSEC			= 15000;	// routers forget a way out after 30 seconds without packets
static const int	INTRO_NO_ANSWER_MSEC	= 8000;
static const int	INTRO_RELAY_MSEC		= 5000;		// give the direct way this long
static const int	INTRO_PUNCHES			= 10;
static const int	INTRO_PUNCH_MSEC		= 200;

// no I, L, O and U: easily mixed up, or words nobody wants to send
static const char	inviteLetters[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static const int	INVITE_VERSION			= 1;
static const int	INVITE_HAS_IP4			= 1 << 4;
static const int	INVITE_HAS_IP6			= 1 << 5;
static const int	MAX_INVITE_BYTES		= 1 + 6 + 18 + 2;

/*
====================
Invite_LetterValue
====================
*/
static int Invite_LetterValue( char c ) {
	if ( c >= 'a' && c <= 'z' ) {
		c -= 'a' - 'A';
	}
	if ( c == 'O' ) {
		c = '0';
	} else if ( c == 'I' || c == 'L' ) {
		c = '1';
	}
	const char *found = c ? strchr( inviteLetters, c ) : NULL;
	return found ? (int)( found - inviteLetters ) : -1;
}

/*
====================
Invite_Encode
====================
*/
idStr Invite_Encode( const netadr_t *list, int num ) {
	byte data[MAX_INVITE_BYTES];
	int size = 1;
	data[0] = INVITE_VERSION;

	for ( int pass = 0; pass < 2; pass++ ) {
		const netadrtype_t type = pass == 0 ? NA_IP : NA_IP6;
		for ( int i = 0; i < num; i++ ) {
			if ( list[i].type != type || !list[i].port ) {
				continue;
			}
			const int bytes = type == NA_IP ? 4 : 16;
			data[0] |= type == NA_IP ? INVITE_HAS_IP4 : INVITE_HAS_IP6;
			memcpy( data + size, type == NA_IP ? list[i].ip : list[i].ip6, bytes );
			size += bytes;
			data[size++] = list[i].port >> 8;
			data[size++] = list[i].port & 255;
			break;
		}
	}
	if ( size == 1 ) {
		return "";
	}
	const unsigned int crc = CRC32_BlockChecksum( data, size );
	data[size++] = ( crc >> 8 ) & 255;
	data[size++] = crc & 255;

	idStr text = "D3";
	int letters = 0;
	for ( int bit = 0; bit < size * 8; bit += 5, letters++ ) {
		int value = 0;
		for ( int i = bit; i < bit + 5; i++ ) {
			value = value * 2 + ( i < size * 8 ? ( data[i >> 3] >> ( 7 - ( i & 7 ) ) ) & 1 : 0 );
		}
		if ( letters % 5 == 0 ) {
			text += '-';
		}
		text += inviteLetters[value];
	}
	return text;
}

/*
====================
Invite_IsInvite
====================
*/
bool Invite_IsInvite( const char *text ) {
	while ( *text == ' ' || *text == '\t' ) {
		text++;
	}
	return idStr::Icmpn( text, "D3-", 3 ) == 0;
}

/*
====================
Invite_Decode
====================
*/
int Invite_Decode( const char *text, netadr_t *list, int maxAdrs ) {
	byte data[MAX_INVITE_BYTES + 1];
	int bits = 0;

	if ( !Invite_IsInvite( text ) ) {
		return 0;
	}
	memset( data, 0, sizeof( data ) );
	for ( text = strchr( text, '-' ); *text; text++ ) {
		if ( *text == '-' || *text == ' ' || *text == '\t' || *text == '\r' || *text == '\n' ) {
			continue;		// chat programs break long lines
		}
		const int value = Invite_LetterValue( *text );
		if ( value < 0 || bits + 5 > (int)sizeof( data ) * 8 ) {
			return 0;
		}
		for ( int i = 4; i >= 0; i--, bits++ ) {
			data[bits >> 3] |= ( ( value >> i ) & 1 ) << ( 7 - ( bits & 7 ) );
		}
	}

	const int size = 1 + ( ( data[0] & INVITE_HAS_IP4 ) ? 6 : 0 ) + ( ( data[0] & INVITE_HAS_IP6 ) ? 18 : 0 );
	if ( ( data[0] & 15 ) != INVITE_VERSION || size == 1 || bits / 8 != size + 2 ) {
		return 0;
	}
	const unsigned int crc = CRC32_BlockChecksum( data, size );
	if ( data[size] != ( ( crc >> 8 ) & 255 ) || data[size + 1] != ( crc & 255 ) ) {
		return 0;
	}

	// IPv6 comes first in the list: no router has to rewrite its packets
	int num = 0;
	for ( int pass = 0; pass < 2; pass++ ) {
		const bool six = pass == 0;
		if ( !( data[0] & ( six ? INVITE_HAS_IP6 : INVITE_HAS_IP4 ) ) || num >= maxAdrs ) {
			continue;
		}
		const byte *p = data + 1 + ( six && ( data[0] & INVITE_HAS_IP4 ) ? 6 : 0 );
		const int bytes = six ? 16 : 4;
		netadr_t &a = list[num];
		memset( &a, 0, sizeof( a ) );
		a.type = six ? NA_IP6 : NA_IP;
		memcpy( six ? a.ip6 : a.ip, p, bytes );
		a.port = ( p[bytes] << 8 ) | p[bytes + 1];
		// anybody can make an invite. It must not make this machine send to its own network or to everybody
		if ( a.port != 0 && Sys_IsPublicAddress( a ) ) {
			num++;
		}
	}
	return num;
}

/*
====================
idIntroduction::idIntroduction
====================
*/
idIntroduction::idIntroduction() {
	port = NULL;
	state = INTRO_OFF;
	numLinks = 0;
	numPeers = 0;
	host = false;
	startTime = 0;
	memset( punches, 0, sizeof( punches ) );
}

/*
====================
idIntroduction::IsAvailable
====================
*/
bool idIntroduction::IsAvailable( void ) {
	return net_introServer.GetString()[0] != '\0';
}

/*
====================
idIntroduction::IsCode
====================
*/
bool idIntroduction::IsCode( const char *text ) {
	int i;
	for ( i = 0; text[i]; i++ ) {
		if ( i >= 6 || Invite_LetterValue( text[i] ) < 0 ) {
			return false;
		}
	}
	return i == 6;
}

/*
====================
idIntroduction::Start
====================
*/
bool idIntroduction::Start( idPort *port ) {
	Stop();
	if ( !IsAvailable() ) {
		return false;
	}

	netadr_t list[16];
	const int num = Sys_StringToNetAdrs( net_introServer.GetString(), list, 16, true );
	for ( int i = 0; i < num && numLinks < 2; i++ ) {
		if ( numLinks == 1 && ( list[i].type == NA_IP6 ) == ( links[0].server.type == NA_IP6 ) ) {
			continue;		// one of each kind
		}
		if ( list[i].type == NA_IP6 && !port->GetPort6() ) {
			continue;
		}
		link_t &link = links[numLinks++];
		memset( &link, 0, sizeof( link ) );
		link.server = list[i];
		if ( !link.server.port ) {
			link.server.port = PORT_INTROSERVER;
		}
		link.lastAsk = Sys_Milliseconds() - INTRO_KEEP_MSEC;
	}
	if ( !numLinks ) {
		common->Printf( "introduction server \"%s\" not found\n", net_introServer.GetString() );
		state = INTRO_NO_SERVER;
		return false;
	}

	Sys_RandomBytes( number, sizeof( number ) );
	Sys_RandomBytes( secret, sizeof( secret ) );
	startTime = Sys_Milliseconds();
	state = INTRO_ASKING;
	this->port = port;
	return true;
}

/*
====================
idIntroduction::StartHost
====================
*/
void idIntroduction::StartHost( idPort *port ) {
	host = true;
	Start( port );
}

/*
====================
idIntroduction::StartGuest
====================
*/
void idIntroduction::StartGuest( idPort *port, const char *code ) {
	host = false;
	if ( Start( port ) ) {
		for ( int i = 0; i < 6; i++ ) {
			this->code += inviteLetters[ Max( 0, Invite_LetterValue( code[i] ) ) ];
		}
	}
}

/*
====================
idIntroduction::Stop

The server forgets a host by itself a minute after the last question.
====================
*/
void idIntroduction::Stop( void ) {
	port = NULL;
	state = INTRO_OFF;
	code = "";
	numLinks = 0;
	numPeers = 0;
	memset( punches, 0, sizeof( punches ) );
}

/*
====================
idIntroduction::GetPeers
====================
*/
int idIntroduction::GetPeers( netadr_t *list, int maxAdrs ) const {
	const int num = Min( numPeers, maxAdrs );
	for ( int i = 0; i < num; i++ ) {
		list[i] = peers[i];
	}
	return num;
}

/*
====================
idIntroduction::Ask
====================
*/
void idIntroduction::Ask( link_t &link ) {
	idBitMsg	msg;
	byte		msgBuf[512];
	netadr_t	own[4];
	netadr_t	lan;

	// for a friend in the same house, where the router may not lead packets back in. The server passes it on only
	// to somebody who comes from the same public address
	memset( &lan, 0, sizeof( lan ) );
	if ( link.server.type != NA_IP6 ) {
		const int num = Sys_GetLocalAddresses( own, 4 );
		for ( int i = 0; i < num; i++ ) {
			if ( own[i].type == NA_IP ) {
				lan = own[i];
				lan.port = port->GetPort();
			}
		}
	}

	msg.Init( msgBuf, sizeof( msgBuf ) );
	msg.WriteShort( CONNECTIONLESS_MESSAGE_ID );
	msg.WriteString( host ? "introHost" : "introJoin" );
	msg.WriteByte( INTRO_VERSION );
	msg.WriteData( number, sizeof( number ) );
	msg.WriteData( link.cookie, sizeof( link.cookie ) );
	msg.WriteData( secret, sizeof( secret ) );
	msg.WriteData( lan.ip, sizeof( lan.ip ) );
	msg.WriteUShort( lan.port );
	if ( !host ) {
		char letters[8];
		memset( letters, 0, sizeof( letters ) );
		idStr::Copynz( letters, code.c_str(), sizeof( letters ) );
		msg.WriteData( letters, sizeof( letters ) );
		msg.WriteByte( net_introRelay.GetBool() && Sys_Milliseconds() - startTime > INTRO_RELAY_MSEC ? 1 : 0 );
	}
	while ( msg.GetSize() < INTRO_PADDED_SIZE ) {
		msg.WriteByte( 0 );
	}
	port->SendPacket( link.server, msg.GetData(), msg.GetSize() );
	link.lastAsk = Sys_Milliseconds();
}

/*
====================
idIntroduction::RunFrame
====================
*/
void idIntroduction::RunFrame( void ) {
	if ( !port ) {
		return;
	}
	const int now = Sys_Milliseconds();
	int lastAnswer = startTime;

	for ( int i = 0; i < numLinks; i++ ) {
		link_t &link = links[i];
		if ( link.lastAnswer ) {
			lastAnswer = Max( lastAnswer, link.lastAnswer );
		}
		// a guest keeps asking until the game stops it: each question makes the host send again too
		const bool settled = host && ( state == INTRO_NO_SERVER || ( link.lastAnswer && now - link.lastAnswer < INTRO_KEEP_MSEC ) );
		if ( now - link.lastAsk >= ( settled ? INTRO_KEEP_MSEC : INTRO_ASK_MSEC ) ) {
			Ask( link );
		}
	}
	// a kind of address the server has but we can't use never answers, so any answer will do
	if ( now - lastAnswer > INTRO_NO_ANSWER_MSEC + ( host ? INTRO_KEEP_MSEC * 2 : 0 ) || ( state == INTRO_ASKING && now - startTime > INTRO_NO_ANSWER_MSEC ) ) {
		state = INTRO_NO_SERVER;
	}

	for ( int i = 0; i < MAX_PUNCHES; i++ ) {
		punch_t &punch = punches[i];
		if ( punch.left <= 0 || now - punch.next < 0 ) {
			continue;
		}
		idBitMsg	msg;
		byte		msgBuf[64];
		msg.Init( msgBuf, sizeof( msgBuf ) );
		msg.WriteShort( CONNECTIONLESS_MESSAGE_ID );
		msg.WriteString( "introPing" );
		msg.WriteData( punch.token, sizeof( punch.token ) );
		port->SendPacket( punch.to, msg.GetData(), msg.GetSize() );
		punch.left--;
		punch.next = now + INTRO_PUNCH_MSEC;
	}
}

/*
====================
idIntroduction::AddPunch
====================
*/
void idIntroduction::AddPunch( const netadr_t &to, const byte token[8] ) {
	int use = 0;
	for ( int i = 0; i < MAX_PUNCHES; i++ ) {
		if ( punches[i].left > 0 && Sys_CompareNetAdr( punches[i].to, to ) ) {
			use = i;
			break;
		}
		if ( punches[i].left < punches[use].left ) {
			use = i;
		}
	}
	punches[use].to = to;
	memcpy( punches[use].token, token, sizeof( punches[use].token ) );
	punches[use].left = INTRO_PUNCHES;
	punches[use].next = Sys_Milliseconds();
}

/*
====================
idIntroduction::AddPeer
====================
*/
void idIntroduction::AddPeer( const netadr_t &a ) {
	for ( int i = 0; i < numPeers; i++ ) {
		if ( Sys_CompareNetAdr( peers[i], a ) ) {
			return;
		}
	}
	if ( numPeers < MAX_PEER_ADDRESSES ) {
		peers[numPeers++] = a;
	}
}

/*
====================
Intro_ReadAddress

A byte for the kind: 4, 6, or 0 for the introduction server's own address, which it may not know itself.
====================
*/
static bool Intro_ReadAddress( const idBitMsg &msg, const netadr_t &server, netadr_t &a ) {
	const int kind = msg.ReadByte();
	int got = 0;
	int want = 0;

	memset( &a, 0, sizeof( a ) );
	if ( kind == 4 ) {
		a.type = NA_IP;
		want = sizeof( a.ip );
		got = msg.ReadData( a.ip, want );
	} else if ( kind == 6 ) {
		a.type = NA_IP6;
		want = sizeof( a.ip6 );
		got = msg.ReadData( a.ip6, want );
	} else if ( kind == 0 ) {
		a = server;
	} else {
		return false;
	}
	const bool complete = got == want && msg.GetRemaingData() >= 2;
	const int adrPort = msg.ReadUShort();
	if ( !complete || adrPort == 0 ) {
		return false;
	}
	a.port = adrPort;
	if ( kind == 0 ) {
		return true;
	}
	// the server names other players' homes, or a machine in ours. Never this machine, broadcast and the like
	if ( kind == 4 && a.ip[0] == 127 ) {
		return false;
	}
	return Sys_IsPublicAddress( a ) || ( kind == 4 && Sys_IsLANAddress( a ) );
}

/*
====================
idIntroduction::ProcessMessage
====================
*/
bool idIntroduction::ProcessMessage( const netadr_t &from, const char *name, const idBitMsg &msg ) {
	if ( idStr::Icmpn( name, "intro", 5 ) != 0 ) {
		return false;
	}
	if ( !port || idStr::Icmp( name, "introPing" ) == 0 ) {
		return true;		// a punch did its work by arriving
	}

	link_t *link = NULL;
	for ( int i = 0; i < numLinks; i++ ) {
		if ( Sys_CompareNetAdr( from, links[i].server ) ) {
			link = &links[i];
		}
	}
	byte echo[8];
	if ( !link || msg.ReadData( echo, sizeof( echo ) ) != sizeof( echo ) || memcmp( echo, number, sizeof( echo ) ) != 0 ) {
		return true;
	}
	const int now = Sys_Milliseconds();

	if ( idStr::Icmp( name, "introCookie" ) == 0 ) {
		byte cookie[8];
		if ( msg.ReadData( cookie, sizeof( cookie ) ) == sizeof( cookie ) ) {
			const bool first = !link->haveCookie || memcmp( cookie, link->cookie, sizeof( cookie ) ) != 0;
			memcpy( link->cookie, cookie, sizeof( cookie ) );
			link->haveCookie = true;
			if ( first ) {
				Ask( *link );
			}
		}
		return true;
	}
	link->lastAnswer = now;

	if ( host && idStr::Icmp( name, "introRoom" ) == 0 ) {
		char letters[8];
		if ( msg.ReadData( letters, sizeof( letters ) ) == sizeof( letters ) ) {
			letters[sizeof( letters ) - 1] = '\0';
			if ( IsCode( letters ) ) {
				if ( code.Icmp( letters ) != 0 ) {
					code = letters;
					common->Printf( "Friends can join with the code %s\n", code.c_str() );
				}
				state = INTRO_READY;
			}
		}
	} else if ( host && idStr::Icmp( name, "introPunch" ) == 0 ) {
		byte token[8];
		if ( msg.ReadData( token, sizeof( token ) ) != sizeof( token ) ) {
			return true;
		}
		const int num = idMath::ClampInt( 0, 2, msg.ReadByte() );
		for ( int i = 0; i < num; i++ ) {
			netadr_t a;
			if ( !Intro_ReadAddress( msg, link->server, a ) ) {
				break;
			}
			AddPunch( a, token );
		}
	} else if ( !host && idStr::Icmp( name, "introPeer" ) == 0 ) {
		byte token[8];
		if ( msg.ReadData( token, sizeof( token ) ) != sizeof( token ) ) {
			return true;
		}
		const int num = idMath::ClampInt( 0, 3, msg.ReadByte() );
		for ( int i = 0; i < num; i++ ) {
			netadr_t a;
			if ( !Intro_ReadAddress( msg, link->server, a ) ) {
				break;
			}
			AddPeer( a );
			AddPunch( a, token );
			state = INTRO_READY;
		}
	} else if ( idStr::Icmp( name, "introNo" ) == 0 ) {
		const int reason = msg.ReadByte();
		if ( state != INTRO_READY ) {
			state = reason == 1 ? INTRO_UNKNOWN_CODE : INTRO_REFUSED;
		}
	}
	return true;
}
