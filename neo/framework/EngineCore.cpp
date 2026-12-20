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

// Code Modification - Engine Core: Whole file is new. Startup, per-frame and shutdown hooks of the engine core
// services that have no other home (memory system, SIMD SoA kernels), so framework/Common.cpp only needs one
// call in each place. See docs/EngineCore.md.

#include "sys/platform.h"
#include "idlib/CmdArgs.h"
#include "idlib/math/SimdSoA.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/Common.h"
#include "framework/MemorySystem.h"

#include "framework/EngineCore.h"

idCVar com_simdSoA( "com_simdSoA", "-1", CVAR_SYSTEM | CVAR_ARCHIVE | CVAR_INTEGER,
	"highest instruction set of the SoA math kernels (culling, binning, transforms): -1 = best the CPU supports, "
	"0 = scalar, 1 = SSE4.1, 2 = AVX2 + FMA", -1, 2 );

static void SoA_PrintLine( const char *line ) {
	common->Printf( "%s\n", line );
}

static void SoA_Test_f( const idCmdArgs &args ) {
	common->Printf( "SoA kernels: running %s, CPU supports %s\n", idSIMDSoA::GetLevelName( idSIMDSoA::GetLevel() ),
		idSIMDSoA::GetLevelName( idSIMDSoA::GetSupportedLevel() ) );
	const bool ok = idSIMDSoA::Test( SoA_PrintLine );
	common->Printf( "soaTest: %s\n", ok ? "all levels match the scalar reference" : S_COLOR_RED "MISMATCH - BUG!" );
}

static void EngineCore_ApplySoALevel( void ) {
	idSIMDSoA::Init( com_simdSoA.GetInteger() );
	com_simdSoA.ClearModified();
	common->Printf( "SoA math kernels: %s\n", idSIMDSoA::GetLevelName( idSIMDSoA::GetLevel() ) );
}

void EngineCore_Init( void ) {
	Mem_InitSystem();
	EngineCore_ApplySoALevel();
	cmdSystem->AddCommand( "soaTest", SoA_Test_f, CMD_FL_SYSTEM, "checks the SSE4.1 / AVX2 SoA math kernels against the scalar reference and times them" );
}

void EngineCore_BeginFrame( void ) {
	Mem_FrameBegin();
	if ( com_simdSoA.IsModified() ) {
		EngineCore_ApplySoALevel();
	}
}

void EngineCore_Shutdown( void ) {
	cmdSystem->RemoveCommand( "soaTest" );
	Mem_ShutdownSystem();
}

// End of Code Modification - Engine Core
