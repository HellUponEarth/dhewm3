/*
===========================================================================

Copyright (C) 2026 Dhewm3Enhanced contributors
Written by Claude (AI).

This file is free software: you can redistribute it and/or modify it under the terms of the GNU General
Public License as published by the Free Software Foundation, either version 3 of the License, or (at your
option) any later version. It comes WITHOUT ANY WARRANTY, see the license in COPYING.txt.

===========================================================================
*/

// Code Modification - Crash Reports: Whole file is new. The systems without a crash watcher; the POSIX builds
// print a backtrace from their signal handler instead (sys/posix/posix_main.cpp).

#include "sys/platform.h"
#include "sys/sys_public.h"
#include "sys/crash_public.h"

void Sys_CrashInit( void ) {}
crashShared_t *Sys_CrashShared( void ) { return NULL; }
unsigned int Sys_CrashTime( void ) { return (unsigned int)Sys_Milliseconds(); }
crashThread_t *Sys_CrashInitThread( const char * ) { return NULL; }
void Sys_CrashReport( crashKind_t, const char * ) {}

// End of Code Modification - Crash Reports
