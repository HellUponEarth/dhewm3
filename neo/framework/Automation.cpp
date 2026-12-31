// Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
// SPDX-License-Identifier: GPL-3.0-or-later

/*
===============================================================================

	Remote control for tools: another program connects over TCP, sends console commands and reads what they print.

	Once per frame:			Automation_Frame
	New message:			HandleMessage. The answer goes out through SendReply
	Picture of an effect:	EffectPreview_Draw, for an engine that DarkRadiant started for that alone
	Text of the console:	Automation_CapturePrint, called by idCommonLocal::VPrintf

===============================================================================
*/

#include "sys/platform.h"

#ifdef _WIN32
	#include <winsock.h>
	typedef int socklen_t;
#else
	#include <sys/types.h>
	#include <sys/socket.h>
	#include <netinet/in.h>
	#include <arpa/inet.h>
	#include <fcntl.h>
	#include <unistd.h>
	#include <errno.h>
	#include <signal.h>
	typedef int SOCKET;
	#define INVALID_SOCKET	-1
	#define SOCKET_ERROR	-1
	#define closesocket		close
#endif

#include "idlib/Str.h"
#include "idlib/containers/List.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/FileSystem.h"
#include "framework/Session_local.h"
#include "ui/UserInterface.h"

#include "framework/Automation.h"
#include "framework/EffectPreview.h"

// CVAR_INIT: whoever connects can run console commands, so nothing but the command line may turn this on
static idCVar com_automation( "com_automation", "0", CVAR_SYSTEM | CVAR_BOOL | CVAR_INIT, "let the level editor DarkRadiant on this computer control the game (command line only)" );
static idCVar com_automationPort( "com_automationPort", "3879", CVAR_SYSTEM | CVAR_INTEGER | CVAR_INIT, "local TCP port of com_automation, DarkRadiant uses 3879", 1, 65535 );

// The messages are framed like this: "TDM[" length "]   " text "   (" length ")TDM"
// This is the protocol of The Dark Mod, which DarkRadiant speaks already.
static const int HEADER_SIZE = 12;
static const int FOOTER_SIZE = 12;
static const int MAX_MESSAGE_SIZE = 1024 * 1024;

bool automationCapturesPrints = false;

static SOCKET			listenSocket = INVALID_SOCKET;
static SOCKET			clientSocket = INVALID_SOCKET;
static bool				startFailed = false;
static idList<char>		input;
static idList<char>		output;
static idStr			captured;

/*
====================
SocketWouldBlock
====================
*/
static bool SocketWouldBlock( void ) {
#ifdef _WIN32
	return WSAGetLastError() == WSAEWOULDBLOCK;
#else
	return errno == EWOULDBLOCK || errno == EAGAIN || errno == EINTR;
#endif
}

/*
====================
SetNonBlocking
====================
*/
static bool SetNonBlocking( SOCKET s ) {
#ifdef _WIN32
	u_long on = 1;
	return ioctlsocket( s, FIONBIO, &on ) != SOCKET_ERROR;
#else
	return fcntl( s, F_SETFL, fcntl( s, F_GETFL, 0 ) | O_NONBLOCK ) != -1;
#endif
}

/*
====================
CloseClient
====================
*/
static void CloseClient( const char *reason ) {
	if ( clientSocket != INVALID_SOCKET ) {
		closesocket( clientSocket );
		clientSocket = INVALID_SOCKET;
		common->Printf( "DarkRadiant link: %s\n", reason );
	}
	input.Clear();
	output.Clear();
}

/*
====================
StartListening
====================
*/
static bool StartListening( int port ) {
#ifdef _WIN32
	WSADATA data;
	if ( WSAStartup( MAKEWORD( 1, 1 ), &data ) != 0 ) {
		return false;
	}
#endif
	listenSocket = socket( AF_INET, SOCK_STREAM, IPPROTO_TCP );
	if ( listenSocket == INVALID_SOCKET ) {
		return false;
	}

#ifndef _WIN32
	// allows to start the game again right after it was closed. On Windows this option would let another
	// program take over the port, and it isn't needed there.
	int on = 1;
	setsockopt( listenSocket, SOL_SOCKET, SO_REUSEADDR, (const char *)&on, sizeof( on ) );
#endif

	sockaddr_in address;
	memset( &address, 0, sizeof( address ) );
	address.sin_family = AF_INET;
	address.sin_port = htons( (unsigned short)port );
	address.sin_addr.s_addr = htonl( INADDR_LOOPBACK );	// never reachable from other computers

	if ( bind( listenSocket, (const sockaddr *)&address, sizeof( address ) ) == SOCKET_ERROR
		|| listen( listenSocket, 1 ) == SOCKET_ERROR
		|| !SetNonBlocking( listenSocket ) ) {
		closesocket( listenSocket );
		listenSocket = INVALID_SOCKET;
		return false;
	}
	return true;
}

/*
====================
LargerSendBuffer

	A picture has a megabyte. With the usual buffer of 64 KB it would leave over a dozen frames
====================
*/
static void LargerSendBuffer( SOCKET s ) {
	const int size = 8 * 1024 * 1024;
	setsockopt( s, SOL_SOCKET, SO_SNDBUF, (const char *)&size, sizeof( size ) );
}

/*
====================
AppendBytes
====================
*/
static void AppendBytes( idList<char> &list, const void *data, int size ) {
	const int start = list.Num();
	if ( list.GetGranularity() < 4096 ) {
		list.SetGranularity( 4096 );
	}
	list.AssureSize( start + size );
	memcpy( list.Ptr() + start, data, size );
}

/*
====================
RemoveFront
====================
*/
static void RemoveFront( idList<char> &list, int size ) {
	const int left = list.Num() - size;
	memmove( list.Ptr(), list.Ptr() + size, left );
	list.SetNum( left, false );
}

/*
====================
SendReply
====================
*/
static void SendReply( int seqno, const char *text, int size = -1 ) {
	const idStr header = va( "response %d\n", seqno );
	if ( size < 0 ) {
		size = idStr::Length( text );
	}

	const int length = header.Length() + size;
	AppendBytes( output, "TDM[", 4 );
	AppendBytes( output, &length, 4 );
	AppendBytes( output, "]   ", 4 );
	AppendBytes( output, header.c_str(), header.Length() );
	AppendBytes( output, text, size );
	AppendBytes( output, "   (", 4 );
	AppendBytes( output, &length, 4 );
	AppendBytes( output, ")TDM", 4 );
}

/*
====================
Automation_CapturePrint
====================
*/
void Automation_CapturePrint( const char *msg ) {
	// dmap can print a lot, the editor only needs the results at the end
	if ( captured.Length() > MAX_MESSAGE_SIZE / 2 ) {
		captured = captured.Right( MAX_MESSAGE_SIZE / 4 );
	}
	idStr text = msg;
	text.RemoveColors();
	captured += text;
}

/*
====================
RunConsoleCommands

	Runs the lines and replies with everything they printed.
====================
*/
static void RunConsoleCommands( int seqno, const idStr &lines ) {
	captured.Clear();
	automationCapturesPrints = true;

	try {
		int start = 0;
		while ( start < lines.Length() ) {
			int end = lines.Find( '\n', start );
			if ( end < 0 ) {
				end = lines.Length();
			}
			idStr line = lines.Mid( start, end - start );
			line.StripTrailingWhitespace();
			if ( line.Length() ) {
				cmdSystem->BufferCommandText( CMD_EXEC_NOW, line );
			}
			start = end + 1;
		}
	} catch ( idException &e ) {
		// the editor waits for a reply, and common still has to end this frame
		automationCapturesPrints = false;
		SendReply( seqno, va( "%s\nERROR: %s\n", captured.Right( 4096 ).c_str(), e.error ) );
		captured.Clear();
		throw;
	}

	automationCapturesPrints = false;
	SendReply( seqno, captured );
	captured.Clear();
}

/*
====================
SendStatus
====================
*/
static void SendStatus( int seqno ) {
	idStr map;
	if ( sessLocal.mapSpawned ) {
		map = sessLocal.GetCurrentMapName();
		map.BackSlashesToSlashes();
		map.StripLeadingOnce( "maps/" );
		map.StripFileExtension();
	}

	idUserInterface *gui = sessLocal.guiActive;
	SendReply( seqno, va( "currentfm %s\nmapname %s\nguiactive %s\n",
		cvarSystem->GetCVarString( "fs_game" ), map.c_str(), gui ? gui->Name() : "" ) );
}

/*
====================
HandleMessage

	The text starts with lines like: seqno 5 / message "action" / action "conexec" / content:
====================
*/
static void HandleMessage( const idStr &message ) {
	int seqno = 0;
	idStr type, name;
	int start = 0;

	while ( start < message.Length() ) {
		int end = message.Find( '\n', start );
		if ( end < 0 ) {
			end = message.Length();
		}
		const idStr line = message.Mid( start, end - start );
		start = end + 1;

		if ( line.Icmpn( "content:", 8 ) == 0 ) {
			break;
		}

		const int space = line.Find( ' ' );
		if ( space < 0 ) {
			continue;
		}
		const idStr key = line.Left( space );
		idStr value = line.Right( line.Length() - space - 1 );
		value.StripTrailingWhitespace();
		value.StripQuotes();

		if ( key.Icmp( "seqno" ) == 0 ) {
			seqno = atoi( value );
		} else if ( key.Icmp( "message" ) == 0 ) {
			type = value;
		} else {
			name = value;
		}
	}

	const idStr content = start < message.Length() ? message.Right( message.Length() - start ) : idStr();

	if ( EffectPreview_Active() ) {
		// nothing else: this engine has no game, and the port needs no console
		if ( type.Icmp( "effect" ) == 0 ) {
			static idList<char> picture;
			EffectPreview_Draw( content, picture );
			SendReply( seqno, picture.Ptr(), picture.Num() );
		} else {
			SendReply( seqno, "ERROR: this is the effect preview\n" );
		}
	} else if ( type.Icmp( "action" ) == 0 && name.Icmp( "conexec" ) == 0 ) {
		RunConsoleCommands( seqno, content );
	} else if ( type.Icmp( "query" ) == 0 && name.Icmp( "status" ) == 0 ) {
		SendStatus( seqno );
	} else {
		SendReply( seqno, va( "ERROR: %s \"%s\" is not supported\n", type.c_str(), name.c_str() ) );
	}
}

/*
====================
ReadMessage

	Returns true if a complete message was taken from the input.
====================
*/
static bool ReadMessage( idStr &message ) {
	// checked as early as possible, so that nothing but the editor gets anywhere. A web page in a browser on this
	// computer could connect to the port as well, but its requests start with the text of the HTTP protocol.
	const int numMagic = Min( input.Num(), 4 );
	if ( numMagic > 0 && memcmp( input.Ptr(), "TDM[", numMagic ) != 0 ) {
		CloseClient( "closed, the other program is not DarkRadiant" );
		return false;
	}
	if ( input.Num() < HEADER_SIZE ) {
		return false;
	}

	int length;
	memcpy( &length, input.Ptr() + 4, 4 );
	if ( length < 0 || length > MAX_MESSAGE_SIZE || memcmp( input.Ptr() + 8, "]   ", 4 ) != 0 ) {
		CloseClient( "closed after a damaged message" );
		return false;
	}

	const int total = HEADER_SIZE + length + FOOTER_SIZE;
	if ( input.Num() < total ) {
		return false;
	}

	const char *footer = input.Ptr() + HEADER_SIZE + length;
	int length2;
	memcpy( &length2, footer + 4, 4 );
	if ( memcmp( footer, "   (", 4 ) != 0 || length2 != length || memcmp( footer + 8, ")TDM", 4 ) != 0 ) {
		CloseClient( "closed after a damaged message" );
		return false;
	}

	message = idStr( input.Ptr() + HEADER_SIZE, 0, length );
	RemoveFront( input, total );
	return true;
}

/*
====================
FlushOutput
====================
*/
static void FlushOutput( void ) {
	int sent = 0;
	while ( clientSocket != INVALID_SOCKET && sent < output.Num() ) {
#ifdef MSG_NOSIGNAL
		const int flags = MSG_NOSIGNAL;	// an editor that went away must not end the game with SIGPIPE
#else
		const int flags = 0;
#endif
		const int result = (int)send( clientSocket, output.Ptr() + sent, output.Num() - sent, flags );
		if ( result > 0 ) {
			sent += result;
		} else if ( result < 0 && SocketWouldBlock() ) {
			break;	// go on in the next frame
		} else {
			CloseClient( "connection lost" );
			return;
		}
	}
	if ( sent > 0 ) {
		RemoveFront( output, sent );
	}
}

/*
====================
Automation_Frame
====================
*/
void Automation_Frame( void ) {
	if ( ( !com_automation.GetBool() && !EffectPreview_Active() ) || startFailed ) {
		return;
	}
	const int port = EffectPreview_Active() ? EffectPreview_Port() : com_automationPort.GetInteger();

	if ( listenSocket == INVALID_SOCKET ) {
		if ( !StartListening( port ) ) {
			startFailed = true;
			common->Warning( "DarkRadiant link: can't open port %d, is another game with com_automation running?", port );
			if ( EffectPreview_Active() ) {
				cmdSystem->BufferCommandText( CMD_EXEC_NOW, "quit\n" );	// the editor tries another port
			}
			return;
		}
		common->Printf( "DarkRadiant link: waiting for the editor on local port %d\n", port );
	}

	if ( clientSocket == INVALID_SOCKET ) {
		clientSocket = accept( listenSocket, NULL, NULL );
		if ( clientSocket == INVALID_SOCKET ) {
			return;
		}
		SetNonBlocking( clientSocket );
		if ( EffectPreview_Active() ) {
			LargerSendBuffer( clientSocket );
		}
		common->Printf( "DarkRadiant link: connected\n" );
	}

	char buffer[4096];
	while ( clientSocket != INVALID_SOCKET && input.Num() < MAX_MESSAGE_SIZE + HEADER_SIZE + FOOTER_SIZE ) {
		const int result = (int)recv( clientSocket, buffer, sizeof( buffer ), 0 );
		if ( result > 0 ) {
			AppendBytes( input, buffer, result );
		} else if ( result < 0 && SocketWouldBlock() ) {
			break;
		} else {
			CloseClient( "the editor closed the connection" );
		}
	}

	// a command can raise an error and leave this function, the other messages wait for the next frame then
	idStr message;
	while ( clientSocket != INVALID_SOCKET && ReadMessage( message ) ) {
		HandleMessage( message );
	}

	FlushOutput();
}

/*
====================
Automation_IsConnected
====================
*/
bool Automation_IsConnected( void ) {
	return clientSocket != INVALID_SOCKET;
}

/*
====================
Automation_Shutdown
====================
*/
void Automation_Shutdown( void ) {
	CloseClient( "closed" );
	if ( listenSocket != INVALID_SOCKET ) {
		closesocket( listenSocket );
		listenSocket = INVALID_SOCKET;
	}
}
