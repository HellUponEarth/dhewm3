#ifndef MINIUPNPCSTRINGS_H_INCLUDED
#define MINIUPNPCSTRINGS_H_INCLUDED

/* upstream makes this file while building and puts the name of the operating system into it. The router gets to
   read this text, so it says nothing about the player's machine here */
#define OS_STRING "UPnP"
#define MINIUPNPC_VERSION_STRING "2.3.3"

/* according to "UPnP Device Architecture 1.1" */
#define UPNP_VERSION_MAJOR 1
#define UPNP_VERSION_MINOR 1
#define UPNP_VERSION_STRING "UPnP/1.1"

#endif
