cmake_minimum_required(VERSION 2.6...3.22 FATAL_ERROR)
project(dhewm3)

# TODO

# osx: place game .dylib's in the bundle (next to the binary)
# osx: -weak_framework ?

# maybe add these as options:
# TARGET_MONO
# SETUP
# SDK				-D_D3SDK

# don't add these as options, but document them?
# IDNET_HOST		-DIDNET_HOST=\\"%s\\"' % IDNET_HOST
# DEBUG_MEMORY		-DID_DEBUG_MEMORY', '-DID_REDIRECT_NEWDELETE
# LIBC_MALLOC		-DUSE_LIBC_MALLOC=0
# ID_NOLANADDRESS	-DID_NOLANADDRESS

# fallback for cmake versions without add_compile_options
if(NOT COMMAND add_compile_options)
	function(add_compile_options)
		foreach(arg ${ARGN})
			set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} ${arg}" PARENT_SCOPE)
			set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${arg}" PARENT_SCOPE)
		endforeach()
	endfunction()
endif()

option(LINUX_RELEASE_BINS "Set RPATH to \$ORIGIN/libs/ for Linux binary releases" OFF)

set(CMAKE_MODULE_PATH "${CMAKE_SOURCE_DIR}/sys/cmake")

if(LINUX_RELEASE_BINS)
	message(STATUS "Setting RPATH to \$ORIGIN/libs/ so you can put dependencies in there")
	set(CMAKE_SKIP_RPATH OFF CACHE BOOL "Skip RPATH" FORCE)
	set(CMAKE_INSTALL_RPATH_USE_LINK_PATH FALSE)
	set(CMAKE_BUILD_WITH_INSTALL_RPATH TRUE)
	set(CMAKE_INSTALL_RPATH "$ORIGIN/libs")
	set(ldflags "${ldflags} -Wl,-z,origin") # not sure this is even needed, but shouldn't hurt
else()
	set(CMAKE_SKIP_RPATH ON CACHE BOOL "Skip RPATH" FORCE)
endif()

set(DHEWM3BINARY "dhewm3")

include(CheckCXXCompilerFlag)
include(GNUInstallDirs OPTIONAL RESULT_VARIABLE GNUINSTALLDIRS)
include(TestBigEndian)

option(CORE			"Build the core" ON)
option(BASE			"Build the base game code" ON)
option(D3XP			"Build the d3xp game code" ON)
option(DEDICATED	"Build the dedicated server" OFF)
option(ONATIVE		"Optimize for the host CPU" OFF)
option(SDL2			"Use SDL2 instead of SDL1.2" ON)
option(SDL3			"Use SDL3 instead of SDL2 or SDL1.2" OFF)
option(IMGUI		"Build with Dear ImGui integration - requires SDL2/SDL3 and C++11" ON)
# Code Modification - Vulkan Renderer Stage 12: the Vulkan renderer is the only renderer of the engine
# executable (requires SDL2/SDL3 and C++17); the dedicated server has none.
set(VULKAN ON)
# End of Code Modification - Vulkan Renderer Stage 12
# Code Modification - Jolt Physics
option(JOLT			"Build the Jolt Physics service for game rigid bodies (libs/JoltPhysics, MIT) - requires C++17" ON)
# End of Code Modification - Jolt Physics
# Code Modification - Whole Program Optimization: off by default. Switching it compiles every file again, and each link takes longer.
option(WHOLE_PROGRAM_OPT "Optimize the engine across source files (/GL and /LTCG, -flto): slower to build" OFF)
# End of Code Modification - Whole Program Optimization
# Code Modification - Profile Guided Optimization: docs/ProfileGuidedOptimization.md
set(PGO OFF CACHE STRING "Visual C++: LEARN builds a game that counts what runs often, USE builds one arranged for it")
set_property(CACHE PGO PROPERTY STRINGS OFF LEARN USE)
# End of Code Modification - Profile Guided Optimization
option(REPRODUCIBLE_BUILD "Replace __DATE__ and __TIME__ by hardcoded values for reproducible builds" OFF)

option(TRACY		"Build and integrate the Tracy profiler, requires HARDLINK_GAME" OFF)

option(HARDLINK_GAME "Compile gamecode into executable (no game DLLs)" OFF)
# Code Modification - Quake 4 Support: the Quake 4 game library (q4game) is built from the player's own
# local port of the Quake 4 game code, which is never part of this repository. Point this at that folder.
set(Q4_GAME_DIR "" CACHE PATH "Folder with the locally rebuilt Quake 4 game code (contains CMakeLists.txt); empty = don't build it")
# End of Code Modification - Quake 4 Support

if(NOT MSVC) # GCC/clang or compatible, hopefully
	option(FORCE_COLORED_OUTPUT "Always produce ANSI-colored compiler warnings/errors (GCC/Clang only; esp. useful with ninja)." OFF)
	option(ASAN		"Enable GCC/Clang Adress Sanitizer (ASan)" OFF) # TODO: MSVC might also support this, somehow?
	option(UBSAN	"Enable GCC/Clang Undefined Behavior Sanitizer (UBSan), implies HARDLINK_GAME" OFF)

	if(UBSAN AND NOT HARDLINK_GAME)
		message(STATUS "UBSAN requires linking the gamecode into the executable, will enable HARDLINK_GAME")
		set(HARDLINK_GAME ON)
	endif()
endif()

if(NOT CMAKE_SYSTEM_PROCESSOR)
	message(FATAL_ERROR "No target CPU architecture set")
endif()

if(NOT CMAKE_SYSTEM_NAME)
	message(FATAL_ERROR "No target OS set")
endif()

# target cpu
set(cpu ${CMAKE_SYSTEM_PROCESSOR})

# Originally, ${CMAKE_SYSTEM_PROCESSOR} was supposed to contain the *target* CPU, according to CMake's documentation.
# As far as I can tell this has always been broken (always returns host CPU) at least on Windows
# (see e.g. https://cmake.org/pipermail/cmake-developers/2014-September/011405.html) and wasn't reliable on
# other systems either, for example on Linux with 32bit userland but 64bit kernel it returned the kernel CPU type
# (e.g. x86_64 instead of i686). Instead of fixing this, CMake eventually updated their documentation in 3.20,
# now it's officially the same as CMAKE_HOST_SYSTEM_PROCESSOR except when cross-compiling (where it's explicitly set)
# So we gotta figure out the actual target CPU type ourselves.. (why am I sticking to this garbage buildsystem?)
if(NOT (CMAKE_SYSTEM_PROCESSOR STREQUAL CMAKE_HOST_SYSTEM_PROCESSOR))
	# special case: cross-compiling, here CMAKE_SYSTEM_PROCESSOR should be correct, hopefully
	# (just leave cpu at ${CMAKE_SYSTEM_PROCESSOR})
elseif(MSVC)
	# because all this wasn't ugly enough, it turned out that, unlike standalone CMake, Visual Studio's
	# integrated CMake doesn't set CMAKE_GENERATOR_PLATFORM, so I gave up on guessing the CPU arch here
	# and moved the CPU detection to MSVC-specific code in neo/sys/platform.h
else() # not MSVC and not cross-compiling, assume GCC or clang (-compatible), seems to work for MinGW as well
	execute_process(COMMAND ${CMAKE_C_COMPILER} "-dumpmachine"
	                RESULT_VARIABLE cc_dumpmachine_res
	                OUTPUT_VARIABLE cc_dumpmachine_out)
	if(cc_dumpmachine_res EQUAL 0)
		string(STRIP ${cc_dumpmachine_out} cc_dumpmachine_out) # get rid of trailing newline
		message(STATUS "`${CMAKE_C_COMPILER} -dumpmachine` says: \"${cc_dumpmachine_out}\"")
		# gcc -dumpmachine and clang -dumpmachine seem to print something like "x86_64-linux-gnu" (gcc)
		# or "x64_64-pc-linux-gnu" (clang) or "i686-w64-mingw32" (32bit mingw-w64) i.e. starting with the CPU,
		# then "-" and then OS or whatever - so use everything up to first "-"
		string(REGEX MATCH "^[^-]+" cpu ${cc_dumpmachine_out})
		message(STATUS "  => CPU architecture extracted from that: \"${cpu}\"")
	else()
		message(WARNING "${CMAKE_C_COMPILER} -dumpmachine failed with error (code) ${cc_dumpmachine_res}")
		message(WARNING "will use the (sometimes incorrect) CMAKE_SYSTEM_PROCESSOR (${cpu}) to determine D3_ARCH")
	endif()
endif()

if(cpu STREQUAL "powerpc")
	set(cpu "ppc")
elseif(cpu STREQUAL "aarch64")
	# "arm64" is more obvious, and some operating systems (like macOS) use it instead of "aarch64"
	set(cpu "arm64")
elseif(cpu MATCHES "i.86")
	set(cpu "x86")
elseif(cpu MATCHES "[aA][mM][dD]64" OR cpu MATCHES "[xX]64")
	set(cpu "x86_64")
elseif(cpu MATCHES "[aA][rR][mM].*") # some kind of arm..
	# On 32bit Raspbian gcc -dumpmachine returns sth starting with "arm-",
	# while clang -dumpmachine says "arm6k-..." - try to unify that to "arm"
	if(CMAKE_SIZEOF_VOID_P EQUAL 8) # sizeof(void*) == 8 => must be arm64
		set(cpu "arm64")
	else() # should be 32bit arm then (probably "armv7l" "armv6k" or sth like that)
		set(cpu "arm")
	endif()
endif()

# target os
if(APPLE)
	set(os "macosx")
else()
	string(TOLOWER "${CMAKE_SYSTEM_NAME}" os)
endif()

add_definitions(-DD3_OSTYPE="${os}" -DD3_SIZEOFPTR=${CMAKE_SIZEOF_VOID_P})

if(MSVC)
	# for MSVC D3_ARCH is set in code (in neo/sys/platform.h)
	message(STATUS "Setting -DD3_SIZEOFPTR=${CMAKE_SIZEOF_VOID_P} -DD3_OSTYPE=\"${os}\" - NOT setting D3_ARCH, because we're targeting MSVC (VisualC++)")
	# make sure ${cpu} isn't (cant't be) used by CMake when building with MSVC
	unset(cpu)
else()
	add_definitions(-DD3_ARCH="${cpu}")
	message(STATUS "Setting -DD3_ARCH=\"${cpu}\" -DD3_SIZEOFPTR=${CMAKE_SIZEOF_VOID_P} -DD3_OSTYPE=\"${os}\" ")

	if(cpu MATCHES ".*64.*" AND NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
		# tough luck if some CPU architecture has "64" in its name but uses 32bit pointers
		message(SEND_ERROR "CMake thinks sizeof(void*) == 4, but the target CPU ${cpu} looks like a 64bit CPU!")
		message(FATAL_ERROR "If you're building in a 32bit chroot on a 64bit host, switch to it with 'linux32 chroot' or at least call cmake with linux32 (or your OSs equivalent)!")
	endif()
endif()

# build type
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "RelWithDebInfo")
endif()

# precompiled libraries from the dhewm3-libs repo
if(DHEWM3LIBS)
	if(CMAKE_CROSSCOMPILING)
		set(CMAKE_FIND_ROOT_PATH ${DHEWM3LIBS})
	else()
		set(ENV{CMAKE_PREFIX_PATH} ${DHEWM3LIBS})
	endif()

	# these are too stupid, give them a hint
	set(ENV{OPENALDIR} ${DHEWM3LIBS})
	set(ENV{SDLDIR} ${DHEWM3LIBS})
	set(ENV{SDL2DIR} ${DHEWM3LIBS})
endif()

if(CMAKE_MAJOR_VERSION LESS 3 OR ( CMAKE_MAJOR_VERSION EQUAL 3 AND CMAKE_MINOR_VERSION LESS 8 ))
	# cmake < 3.8 doesn't support source_group(TREE ...) so replace it with a dummy
	# (it's only cosmetical anyway, to make source files show up properly in Visual Studio)
	function(source_group)
	endfunction()
	message(STATUS "Using CMake < 3.8, doesn't support source_group(TREE ...), replacing it with a dummy")
	message(STATUS "  (this is only relevants for IDEs, doesn't matter for just compiling dhewm3)")
#else()
#	message(STATUS "Using CMake >= 3.8, supports source_group(TREE ...)")
endif()

# libs
find_package(OpenAL REQUIRED)
include_directories(${OPENAL_INCLUDE_DIR})

if (SDL3)
	if(SDL2)
		message(WARNING "You enabled both SDL2 and SDL3. Only one can be used at a time, disabling SDL2")
		set(SDL2 OFF CACHE BOOL "Use SDL2 (make sure SDL3 is disabled!)" FORCE)
	endif()
	# 1. Look for a SDL3 package,
	# 2. look for the SDL3-shared component, and
	# 3. fail if the shared component cannot be found.
	find_package(SDL3 REQUIRED CONFIG REQUIRED COMPONENTS SDL3-shared)
	# TODO: include dirs?
	set(SDLx_LIBRARY SDL3::SDL3)
	add_definitions(-DD3_SDL3=1)
elseif (SDL2)
	# skip SDL2main
	if(APPLE OR WIN32)
		set(SDL2_BUILDING_LIBRARY TRUE)
	endif()
	find_package(SDL2 REQUIRED)
	include_directories(${SDL2_INCLUDE_DIR})
	set(SDLx_LIBRARY ${SDL2_LIBRARY})
else()
	# skip SDLmain
	if(APPLE OR WIN32)
		set(SDL_BUILDING_LIBRARY TRUE)
	endif()
	find_package(SDL REQUIRED)
	include_directories(${SDL_INCLUDE_DIR})
	set(SDLx_LIBRARY ${SDL_LIBRARY})
endif()

if(REPRODUCIBLE_BUILD)
	# don't use __DATE__ and __TIME__ macros so builds are reproducible
	add_definitions(-DID_REPRODUCIBLE_BUILD)
endif()

if(IMGUI)
	if(SDL2 OR SDL3)
		# we need C++11 for ImGui
		set (CMAKE_CXX_STANDARD 11)
		message(STATUS "Dear ImGui integration enabled")
		if(AROS)
			add_definitions(-DIMGUI_DISABLE_DEFAULT_SHELL_FUNCTIONS)
		endif()
	else()
		message(WARNING "Disabling IMGUI because SDL1.2 is used - it needs SDL2 or SDL3!")
		set(IMGUI OFF)
		add_definitions(-DIMGUI_DISABLE)
	endif()
else()
	message(STATUS "Dear ImGui integration disabled")
	add_definitions(-DIMGUI_DISABLE)
endif()

if(NOT IMGUI)
	# without ImGui C++98 should suffices, preserves compatibility
	# with vintage system like PPC Macs
	set (CMAKE_CXX_STANDARD 98)
endif()

# Code Modification - Vulkan Renderer: the new renderer (renderer/Vulkan) and NVRHI (libs/nvrhi, MIT) need
# C++17, which is only enabled for the engine executable and the nvrhi library. Nothing links against a
# Vulkan SDK: SDL loads the Vulkan loader at runtime and the headers are in libs/vulkan (Apache-2.0).
if(VULKAN)
	if(CORE AND NOT SDL2 AND NOT SDL3)
		message(FATAL_ERROR "The engine needs SDL2 or SDL3 (the Vulkan renderer doesn't support SDL1.2)")
	elseif(NOT CORE)
		set(VULKAN OFF)
	else()
		message(STATUS "Vulkan renderer enabled")
	endif()
endif()
# End of Code Modification - Vulkan Renderer

if(DEFINED ENV{MSYSTEM})
	message(STATUS "Detected MSYS or similar environment. Using alternate curl path")
	set(CURL_NO_CURL_CMAKE ON)
endif()

find_package(CURL QUIET)
if(CURL_FOUND)
	set(ID_ENABLE_CURL ON)
	include_directories(${CURL_INCLUDE_DIR})
	message(STATUS "libcurl found and enabled")
else()
	message(WARNING "libcurl not found, server downloads won't be available (apart from that dhewm3 will work)")
	set(ID_ENABLE_CURL OFF)
	set(CURL_LIBRARY "")
endif()

if(TRACY)
	if(CMAKE_MAJOR_VERSION LESS 3 OR ( CMAKE_MAJOR_VERSION EQUAL 3 AND CMAKE_MINOR_VERSION LESS 11 ))
		message(WARNING "To build with support for Tracy, CMake 3.11 or newer is required (for the FetchContent module)!")
		unset(TRACY)
	else()
		add_definitions(-DTRACY_ENABLE=1)
		# on demand has some overhead per sample, but when it's disabled and dhewm3 is started
		# without the viewer it'll cache all the measurement data until the viewer connects
		# which will eat lots of RAM (growing the longer the game runs)
		add_definitions(-DTRACY_ON_DEMAND=1)
		option(TRACY_ENABLE "" ON)
		include(FetchContent)
		FetchContent_Declare(
			tracy
			GIT_REPOSITORY https://github.com/wolfpld/tracy.git
			GIT_TAG v0.12.2
			#GIT_TAG master
			GIT_SHALLOW TRUE
			GIT_PROGRESS TRUE
		)
		FetchContent_MakeAvailable(tracy)

		# make sure tracy/Tracy.hpp can be included everywhere, not just in dhewm3(ded) source
		FetchContent_GetProperties(tracy SOURCE_DIR tracy_src)
		include_directories("${tracy_src}/public")

		# link it into the executables
		set(sys_libs ${sys_libs} TracyClient)

		# to get calltraces for every sampled "zone" (expensive!)
		#add_definitions(-DTRACY_CALLSTACK=10)
	endif()
endif()


set(D3_COMPILER_IS_CLANG FALSE)
set(D3_COMPILER_IS_GCC_OR_CLANG FALSE)

if(MSVC)

else() # not MSVC

if(NOT WIN32)
	# libbacktrace support - TODO: might work with MinGW? we don't have a crash handler for win32 though..
	include(CheckCSourceCompiles)
	set(CMAKE_REQUIRED_LIBRARIES backtrace)
	check_c_source_compiles( "#include <backtrace.h>
	int main() { backtrace_create_state(NULL, 0, NULL, NULL); return 0; }" HAVE_LIBBACKTRACE )
	unset(CMAKE_REQUIRED_LIBRARIES)

	if(HAVE_LIBBACKTRACE)
		set(sys_libs ${sys_libs} backtrace)
		add_definitions(-DD3_HAVE_LIBBACKTRACE)
		message(STATUS "Using libbacktrace")
	else()
		message(WARNING "libbacktrace wasn't found. It's not required but recommended, because it provides useful backtraces if dhewm3 crashes")
	endif()
endif() # NOT WIN32

# check if this is some kind of clang (Clang, AppleClang, whatever)
# (convert compiler ID to lowercase so we match Clang, clang, AppleClang etc, regardless of case)
string(TOLOWER ${CMAKE_CXX_COMPILER_ID} compiler_id_lower)
if(compiler_id_lower MATCHES ".*clang.*")
	message(STATUS "Compiler \"${CMAKE_CXX_COMPILER_ID}\" detected as some kind of clang")
	set(D3_COMPILER_IS_CLANG TRUE)
	set(D3_COMPILER_IS_GCC_OR_CLANG TRUE)
elseif(CMAKE_COMPILER_IS_GNUCC)
	set(D3_COMPILER_IS_GCC_OR_CLANG TRUE)
endif()
unset(compiler_id_lower)

endif() # not MSVC

TEST_BIG_ENDIAN(is_big_endian)
if(is_big_endian)
	message(STATUS "Detected Big Endian architecture, setting -DD3_IS_BIG_ENDIAN=1")
	add_definitions(-DD3_IS_BIG_ENDIAN=1)
else()
	message(STATUS "Detected Little Endian architecture, setting -DD3_IS_BIG_ENDIAN=0")
	add_definitions(-DD3_IS_BIG_ENDIAN=0)
endif()

# compiler specific flags
if(D3_COMPILER_IS_GCC_OR_CLANG)
	add_compile_options(-pipe)
	add_compile_options(-Wall)

	if(NOT CMAKE_CROSSCOMPILING AND ONATIVE)
		add_compile_options(-march=native)
	elseif(NOT APPLE AND cpu STREQUAL "x86")
		add_compile_options(-march=pentium3)
	endif()

	if(FORCE_COLORED_OUTPUT)
		if(CMAKE_COMPILER_IS_GNUCC)
		   add_compile_options (-fdiagnostics-color=always)
		elseif (D3_COMPILER_IS_CLANG)
		   add_compile_options (-fcolor-diagnostics)
		endif ()
	endif ()

	if(cpu STREQUAL "e2k" AND CMAKE_COMPILER_IS_GNUCC)
		# O3 on E2K mcst-lcc approximately equal to O2 at X86/ARM gcc
		set(OPT_LEVEL "-O3")
	else()
		set(OPT_LEVEL "-O2")
	endif()

	set(CMAKE_C_FLAGS_DEBUG "-g -ggdb -D_DEBUG -O0")
	set(CMAKE_C_FLAGS_DEBUGALL "-g -ggdb -D_DEBUG")
	set(CMAKE_C_FLAGS_PROFILE "-g -ggdb -D_DEBUG -O1 -fno-omit-frame-pointer")
	set(CMAKE_C_FLAGS_RELEASE "${OPT_LEVEL} -fomit-frame-pointer")
	set(CMAKE_C_FLAGS_RELWITHDEBINFO "-g -ggdb ${OPT_LEVEL} -fno-omit-frame-pointer")
	set(CMAKE_C_FLAGS_MINSIZEREL "-Os -fomit-frame-pointer")

	set(CMAKE_CXX_FLAGS_DEBUGALL ${CMAKE_C_FLAGS_DEBUGALL})
	set(CMAKE_CXX_FLAGS_PROFILE ${CMAKE_C_FLAGS_PROFILE})

	# these options (together with -ffinite-math-only) should make compilers use direct
	# CPU instructions (if available) instead of libm calls for many math operations
	add_compile_options(-fno-math-errno -fno-trapping-math)
	if( (NOT cpu STREQUAL "arm64") OR APPLE OR WIN32 )
		# RPi5 on Linux has a weird bug with -ffinite-math-only (#749)
		# so only enable it for other CPU architectures or Apple or Windows ARM64 devices,
		# that most probably use different CPUs that hopefully don't have this bug
		add_compile_options(-ffinite-math-only)
	endif()

	# Doom3 code wouldn't work with strict aliasing optimizations
	add_compile_options(-fno-strict-aliasing)

	# dear idiot compilers, don't fuck up math code with useless FMA "optimizations"
	# (https://gcc.gnu.org/bugzilla/show_bug.cgi?id=100839)
	CHECK_CXX_COMPILER_FLAG("-ffp-contract=off" cxx_has_fp-contract)
	if(cxx_has_fp-contract)
		add_compile_options(-ffp-contract=off)
	endif()

	if(ASAN)
		# if this doesn't work, ASan might not be available on your platform, don't set ASAN then..
		add_compile_options(-fsanitize=address)
		set(sys_libs ${sys_libs} -fsanitize=address)
	endif()
	if(UBSAN)
		# if this doesn't work, UBSan might not be available on your platform, don't set UBSAN then..
		add_compile_options(-fsanitize=undefined)
		set(sys_libs ${sys_libs} -fsanitize=undefined)
	endif()

	if(NOT AROS AND NOT WIN32)
		CHECK_CXX_COMPILER_FLAG("-fvisibility=hidden" cxx_has_fvisibility)
		if(NOT cxx_has_fvisibility)
			message(FATAL_ERROR "Compiler does not support -fvisibility")
		endif()
		add_compile_options(-fvisibility=hidden)
	endif()

	# TODO fix these warnings
	add_compile_options(-Wno-sign-compare)
	add_compile_options(-Wno-switch)

	CHECK_CXX_COMPILER_FLAG("-Wdangling-reference" cxx_has_Wdangling_reference)
	if(cxx_has_Wdangling_reference)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Werror=dangling-reference")
	endif()

	CHECK_CXX_COMPILER_FLAG("-Woverloaded-virtual" cxx_has_Woverload_virtual)
	if(cxx_has_Woverload_virtual)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Woverloaded-virtual")
	endif()
	
	# shut up about using memcpy() on classes, in the cases doom3 uses it it seems to be fine
	CHECK_CXX_COMPILER_FLAG("-Wno-class-memaccess" cxx_has_Wno-class-memaccess)
	if(cxx_has_Wno-class-memaccess)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-class-memaccess")
	endif()

	# ignore warnings about variables named "requires" for now (in C++20 it's a keyword,
	#  but currently we barely use C++11 features)
	CHECK_CXX_COMPILER_FLAG("-Wno-c++20-compat" cxx_has_Wno-cpp20-compat)
	if(cxx_has_Wno-cpp20-compat)
		set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wno-c++20-compat")
	endif()

	if(AROS)
		set(CMAKE_SHARED_LIBRARY_SUFFIX ".aros-${cpu}")
		add_definitions(-DIOAPI_NO_64)
	elseif(APPLE)
		add_definitions(-DMACOS_X=1)

		if(cpu STREQUAL "x86_64")
			add_compile_options(-arch x86_64 -mmacosx-version-min=10.7)
			set(ldflags "${ldflags} -arch x86_64 -mmacosx-version-min=10.7")
		elseif(cpu STREQUAL "arm64")
			add_compile_options(-arch arm64 -mmacosx-version-min=10.7)
			set(ldflags "${ldflags} -arch arm64 -mmacosx-version-min=10.7")
		elseif(cpu STREQUAL "x86")
			CHECK_CXX_COMPILER_FLAG("-arch i386" cxx_has_arch_i386)
			if(cxx_has_arch_i386)
				add_compile_options(-arch i386)
				set(ldflags "${ldflags} -arch i386")
			endif()

			add_compile_options(-mmacosx-version-min=10.4)
			set(ldflags "${ldflags} -mmacosx-version-min=10.4")
		elseif(cpu STREQUAL "ppc")
			CHECK_CXX_COMPILER_FLAG("-arch ppc" cxx_has_arch_ppc)
			if(cxx_has_arch_ppc)
				add_compile_options(-arch ppc -mone-byte-bool)
				set(ldflags "${ldflags} -arch ppc -mone-byte-bool")
			endif()

			add_compile_options(-mmacosx-version-min=10.4)
			set(ldflags "${ldflags} -mmacosx-version-min=10.4")
		else()
			message(FATAL_ERROR "Unsupported CPU architecture for OSX")
		endif()

		set(sys_libs ${sys_libs} "-framework Carbon -framework Cocoa -framework IOKit")
	elseif(WIN32)
		# use 8MB stack instead of 1MB, so big models don't overflow it with _alloca()
		set(ldflags "${ldflags} -static-libgcc -static-libstdc++ -Wl,--stack,8388608")
	elseif(os STREQUAL "linux")
		set(sys_libs ${sys_libs} dl)
	elseif(os STREQUAL "freebsd")
		find_library(EXECINFO_LIBRARIES execinfo /usr/lib /usr/local/lib)
		set(sys_libs ${sys_libs} ${EXECINFO_LIBRARIES})
	endif()
elseif(MSVC)
	add_compile_options(/MP) # parallel build (use all cores, or as many as configured in VS)
	
	add_compile_options(/W3) # TODO: was /W4, caused trouble with VS2019 (and/or its integrated CMake? or only HarrieVG's setup?)
	add_compile_options(/we4840) # treat as error when passing a class to a vararg-function (probably printf-like)
	# treat several kinds of truncating int<->pointer conversions as errors (for more 64bit-safety)
	add_compile_options(/we4306 /we4311 /we4312 /we4302)
	# ignore the following warnings:
	add_compile_options(/wd4100) # unreferenced formal parameter
	add_compile_options(/wd4127) # conditional expression is constant
	add_compile_options(/wd4244) # possible loss of data
	add_compile_options(/wd4245) # signed/unsigned mismatch
	add_compile_options(/wd4267) # possible loss of data
	add_compile_options(/wd4714) # 'function' marked as __forceinline not inlined
	add_compile_options(/wd4996) # 'function': was declared deprecated
	add_compile_options(/wd4068) # unknown pragma
	add_compile_options(/wd4458) # declaration of 'variable' hides class member
	add_definitions(-D_ALLOW_KEYWORD_MACROS) # because of the "#define private public" and "#define protected public" in TypeInfo.cpp
	set(CMAKE_C_FLAGS_DEBUG "-D_DEBUG /Od /Zi /MDd")
	set(CMAKE_C_FLAGS_RELEASE "/Ox /Oy /MD")
	set(CMAKE_C_FLAGS_RELWITHDEBINFO "/Ox /Oy /Zi /MD")
	set(CMAKE_C_FLAGS_MINSIZEREL "/Ox /Oy /Os /MD")
	# use 8MB stack instead of 1MB, so big models don't overflow it with _alloca()
	set(ldflags "${ldflags} /STACK:8388608")
	# Code Modification - Crash Reports: a PDB next to the exe and the game DLLs, so that crash reports name the
	# functions. Linker only: the generated code and the compile options (and so existing object files) stay as
	# they were; /OPT brings back what /DEBUG would switch off.
	set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
	set(CMAKE_SHARED_LINKER_FLAGS_RELEASE "${CMAKE_SHARED_LINKER_FLAGS_RELEASE} /DEBUG /OPT:REF /OPT:ICF")
	# End of Code Modification - Crash Reports
else()
	message(FATAL_ERROR "Unsupported compiler")
endif()

set(CMAKE_CXX_FLAGS_DEBUG ${CMAKE_C_FLAGS_DEBUG})
set(CMAKE_CXX_FLAGS_RELWITHDEBINFO ${CMAKE_C_FLAGS_RELWITHDEBINFO})
# disable assertions in release builds
set(CMAKE_CXX_FLAGS_RELEASE "-DNDEBUG ${CMAKE_C_FLAGS_RELEASE}")
set(CMAKE_CXX_FLAGS_MINSIZEREL "-DNDEBUG ${CMAKE_C_FLAGS_MINSIZEREL}")

# mingw and msvc
if(WIN32)
	add_definitions(-DWINVER=0x0501)
	add_definitions(-D_WIN32_WINNT=0x0501)

	set(sys_libs ${sys_libs}
		winmm
		iphlpapi
		ws2_32 # Code Modification - Modern Multiplayer: IPv6, was wsock32
		ole32
	)
endif()

# optimize this source file even in debug builds, to make speed (esp. loading times) more bearable
# used for libs integrated here like stb_* and miniz(ip)
if(CMAKE_MAJOR_VERSION LESS 3 OR ( CMAKE_MAJOR_VERSION EQUAL 3 AND CMAKE_MINOR_VERSION LESS 11 ))
	function(always_optimize_sourcefile srcfilename)
		if(MSVC)
			set_source_files_properties(${srcfilename} PROPERTIES COMPILE_FLAGS "/Ox")
		else()
			set_source_files_properties(${srcfilename} PROPERTIES COMPILE_FLAGS "-O2")
		endif()
	endfunction()
else()
	function(always_optimize_sourcefile srcfilename)
		if(MSVC)
			set_source_files_properties(${srcfilename} PROPERTIES COMPILE_OPTIONS "/Ox")
		else()
			set_source_files_properties(${srcfilename} PROPERTIES COMPILE_OPTIONS "-O2")
		endif()
	endfunction()
endif()

# fallback for cmake versions without GNUInstallDirs
if(GNUINSTALLDIRS MATCHES "NOTFOUND")
	set(CMAKE_INSTALL_BINDIR		"bin"
		CACHE PATH "user executables (bin)")
	set(CMAKE_INSTALL_LIBDIR		"lib${LIB_SUFFIX}"
		CACHE PATH "object code libraries (lib${LIB_SUFFIX})")
	set(CMAKE_INSTALL_DATAROOTDIR	"share"
		CACHE PATH "read-only architecture-independent data root (share)")
	set(CMAKE_INSTALL_DATADIR		"${CMAKE_INSTALL_DATAROOTDIR}"
		CACHE PATH "read-only architecture-independent data (DATAROOTDIR)")

	mark_as_advanced(CMAKE_INSTALL_BINDIR CMAKE_INSTALL_LIBDIR CMAKE_INSTALL_DATAROOTDIR CMAKE_INSTALL_DATADIR)
	foreach(dir BINDIR LIBDIR DATAROOTDIR DATADIR)
		if(NOT IS_ABSOLUTE ${CMAKE_INSTALL_${dir}})
			set(CMAKE_INSTALL_FULL_${dir} "${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_${dir}}")
		else()
			set(CMAKE_INSTALL_FULL_${dir} "${CMAKE_INSTALL_${dir}}")
		endif()
	endforeach()
endif()

set(bindir		"${CMAKE_INSTALL_FULL_BINDIR}")
set(libdir		"${CMAKE_INSTALL_FULL_LIBDIR}/dhewm3")
set(datadir		"${CMAKE_INSTALL_FULL_DATADIR}/dhewm3")

configure_file(
	"${CMAKE_SOURCE_DIR}/config.h.in"
	"${CMAKE_BINARY_DIR}/config.h"
)

if(NOT MSVC)
message(STATUS "Building ${CMAKE_BUILD_TYPE} for ${os}-${cpu}")
endif()

if(NOT APPLE AND NOT WIN32)
	message(STATUS "The install target will use the following directories:")
	message(STATUS "  Binary directory:  ${bindir}")
	message(STATUS "  Library directory: ${libdir}")
	message(STATUS "  Data directory:    ${datadir}")
endif()

set(src_renderer
	renderer/Cinematic.cpp
	renderer/CinematicHD.cpp		# Code Modification - HD Videos
	renderer/GuiModel.cpp
	renderer/Image_files.cpp
	renderer/Image_init.cpp
	renderer/Image_load.cpp
	renderer/Image_process.cpp
	renderer/Image_program.cpp
	renderer/Interaction.cpp
	renderer/Material.cpp
	renderer/MegaTexture.cpp
	renderer/Model.cpp
	renderer/ModelDecal.cpp
	renderer/DecalVolumes.cpp
	renderer/LevelDecals.cpp
	renderer/ModelManager.cpp
	renderer/ModelOverlay.cpp
	renderer/Model_beam.cpp
	renderer/Model_lightning.cpp	# Code Modification - Electric Arcs
	renderer/Model_ase.cpp
	renderer/Model_liquid.cpp
	renderer/LiquidRipples.cpp
	renderer/Caustics.cpp
	renderer/GlassReflections.cpp	# Code Modification - Glass Reflections
	renderer/DetailTextures.cpp		# Code Modification - Detail Textures
	renderer/MeshesAhead.cpp	# Code Modification - Meshes Ahead
	renderer/Model_lwo.cpp
	renderer/Model_ma.cpp
	renderer/Model_md3.cpp
	renderer/Model_md5.cpp
	renderer/Model_iqm.cpp		# Code Modification - IQM Models
	renderer/Hair.cpp		# Code Modification - Real Hair
	renderer/Eyes.cpp		# Code Modification - Realistic Eyes
	renderer/GpuSkinning.cpp	# Code Modification - GPU Skinning: with the traces, which a server needs too
	renderer/ModelCarve.cpp	# Code Modification - Carving
	renderer/CarveMesh.cpp	# Code Modification - Carving
	renderer/CarveRim.cpp	# Code Modification - Weapon Wounds
	renderer/CarveTetra.cpp
	renderer/Model_prt.cpp
	renderer/EffectSystem.cpp # Code Modification - Quake 4 Effects
	renderer/Model_sprite.cpp
	renderer/RenderEntity.cpp
	renderer/RenderSystem.cpp
	renderer/RenderSystem_init.cpp
	renderer/RenderThread.cpp		# Code Modification - Render Thread
	renderer/FrameInterpolation.cpp	# Code Modification - Uncapped Frame Rate
	renderer/FrameInterpolation.h	# Code Modification - Uncapped Frame Rate
	renderer/ImageStreaming.cpp		# Code Modification - Texture Streaming
	renderer/ImageCacheFile.cpp		# Code Modification - KTX2 Textures
	renderer/RenderWorld.cpp
	renderer/RenderWorld_demo.cpp
	renderer/RenderWorld_load.cpp
	renderer/RenderWorld_portals.cpp
	renderer/VertexCache.cpp
	renderer/RenderCommon.cpp # Code Modification - Vulkan Renderer Stage 12: helpers kept from the OpenGL renderer
	renderer/tr_deform.cpp
	renderer/tr_font.cpp
	renderer/tr_guisurf.cpp
	renderer/tr_light.cpp
	renderer/tr_lightrun.cpp
	renderer/tr_main.cpp
	renderer/tr_polytope.cpp
	renderer/tr_rendertools.cpp
	renderer/tr_shadowbounds.cpp
	renderer/tr_stencilshadow.cpp
	renderer/VirtualTexture.cpp
	renderer/tr_blendlayers.cpp # Code Modification - Blend Layers
	renderer/MarsSky.cpp # Code Modification - Mars Sky
	renderer/LevelMood.cpp # Code Modification - Level Mood
	renderer/SurfaceShine.cpp # Code Modification - Surface Shine
	renderer/RoomTemperature.cpp # Code Modification - Room Temperature
	renderer/WallHoles.cpp # Code Modification - Wall Holes
	renderer/Visor.cpp # Code Modification - Visor
	renderer/WallPanels.cpp # Code Modification - Wall Panels
	renderer/LampShapes.cpp # Code Modification - Lamp Shapes
	renderer/tr_subview.cpp
	renderer/tr_trace.cpp
	renderer/tr_trisurf.cpp
	renderer/SmoothCurves.cpp # Code Modification - Smooth Curves

	renderer/stblib_impls.c
)

always_optimize_sourcefile(renderer/stblib_impls.c)

# I'm a bit sloppy with headers and just glob them in..
# they're only handled in CMake at all so they turn up in Visual Studio solutions..

# globs all the headers from ${PATHPREFIX}/ and adds them to ${SRCLIST}
function(add_globbed_headers SRCLIST PATHPREFIX)
	file(GLOB_RECURSE tmp_hdrs RELATIVE "${CMAKE_SOURCE_DIR}" "${PATHPREFIX}/*.h")
	set(${SRCLIST} ${tmp_hdrs} ${${SRCLIST}} PARENT_SCOPE)
endfunction()

add_globbed_headers(src_renderer "renderer")

# Code Modification - Vulkan Renderer: compiled into the engine executable only (not the dedicated server)
set(src_vulkan
	renderer/Vulkan/vk_backend.cpp
	renderer/Vulkan/vk_common.cpp
	renderer/Vulkan/vk_graph.cpp
	renderer/Vulkan/vk_scene.cpp
	renderer/Vulkan/vk_visbuffer.cpp
	renderer/Vulkan/vk_material.cpp
	renderer/Vulkan/vk_blascompact.cpp
	renderer/Vulkan/vk_micromap.cpp
	renderer/Vulkan/vk_raytrace.cpp		# Code Modification - Vulkan Renderer Stage 5
	renderer/Vulkan/vk_lighting.cpp		# Code Modification - Vulkan Renderer Stage 5
	renderer/Vulkan/vk_rtao.cpp	# Code Modification - Ray Traced Ambient Occlusion
	renderer/Vulkan/vk_forward.cpp		# Code Modification - Vulkan Renderer Stage 6
	renderer/Vulkan/vk_gi.cpp			# Code Modification - Vulkan Renderer Stage 7
	renderer/Vulkan/vk_particles.cpp	# Code Modification - Vulkan Renderer Stage 7b
	renderer/Vulkan/vk_embers.cpp	# Code Modification - Vulkan Renderer Particles
	renderer/Vulkan/vk_sparks.cpp	# Code Modification - Vulkan Renderer Particles
	renderer/Vulkan/vk_spark_lights.cpp	# Code Modification - Spark Lights
	renderer/Vulkan/vk_arcs.cpp	# Code Modification - Electric Arcs
	renderer/Vulkan/vk_reflections.cpp	# Code Modification - Vulkan Renderer Stage 8
	renderer/Vulkan/vk_glass.cpp	# Code Modification - Glass Reflections
	renderer/Vulkan/vk_caustics.cpp	# Code Modification - Light Ripples
	renderer/Vulkan/vk_gas.cpp	# Code Modification - Volumetric Gas
	renderer/Vulkan/vk_fluid.cpp	# Code Modification - GPU Blood Fluid
	renderer/Vulkan/vk_gas_effects.cpp	# Code Modification - Volumetric Gas
	renderer/Vulkan/vk_temperature.cpp	# Code Modification - Room Temperature
	renderer/Vulkan/vk_halfres.cpp	# Code Modification - Half Resolution Particles
	renderer/Vulkan/vk_sky.cpp	# Code Modification - Mars Sky
	renderer/Vulkan/vk_sss.cpp	# Code Modification - Vulkan Renderer Stage 12: skin subsurface scattering
	renderer/Vulkan/vk_vt.cpp	# Code Modification - Vulkan Renderer Stage 12: virtual texturing
	renderer/Vulkan/vk_stream.cpp	# Code Modification - Texture Streaming: MIP feedback
	renderer/Vulkan/vk_fsr.cpp			# Code Modification - FSR Upscaling
	renderer/Vulkan/vk_post.cpp			# Code Modification - Vulkan Renderer Stage 9
	renderer/Vulkan/vk_denoiser.cpp		# Code Modification - AMD Denoiser
	renderer/Vulkan/vk_visor.cpp		# Code Modification - Visor
	renderer/Vulkan/vk_glow.cpp		# Code Modification - Glow Lights
	renderer/Vulkan/vk_pathtracer.cpp	# Code Modification - Vulkan Renderer Stage 10
	renderer/Vulkan/vk_deform.cpp		# Code Modification - GPU Deformation
	renderer/Vulkan/vk_motion.cpp		# Code Modification - Vertex Motion Vectors
	renderer/Vulkan/vk_skin.cpp			# Code Modification - GPU Skinning
	renderer/Vulkan/vk_meshlod.cpp
	renderer/Vulkan/vk_decals.cpp
	renderer/Vulkan/vk_level_decals.cpp
	renderer/Vulkan/vk_weather.cpp
	renderer/Vulkan/vk_poseclusters.cpp	# Code Modification - Posed Clusters
	renderer/Vulkan/vk_clusterlod.cpp	# Code Modification - Cluster LOD
	renderer/Vulkan/vk_relief.cpp		# Code Modification - Texture Relief
	renderer/ReliefMesh.cpp				# Code Modification - Texture Relief
	renderer/Vulkan/vk_rayqueries.cpp	# Code Modification - GPU Ray Queries
	renderer/Vulkan/vk_device.cpp
	renderer/Vulkan/vk_glemu.cpp
	renderer/Vulkan/vk_imgui.cpp
	renderer/Vulkan/vk_shaders.cpp
)

set(src_nvrhi
	libs/nvrhi/src/common/aftermath.cpp
	libs/nvrhi/src/common/format-info.cpp
	libs/nvrhi/src/common/misc.cpp
	libs/nvrhi/src/common/state-tracking.cpp
	libs/nvrhi/src/common/utils.cpp
	libs/nvrhi/src/validation/validation-commandlist.cpp
	libs/nvrhi/src/validation/validation-device.cpp
	libs/nvrhi/src/vulkan/vulkan-allocator.cpp
	libs/nvrhi/src/vulkan/vulkan-buffer.cpp
	libs/nvrhi/src/vulkan/vulkan-commandlist.cpp
	libs/nvrhi/src/vulkan/vulkan-compute.cpp
	libs/nvrhi/src/vulkan/vulkan-constants.cpp
	libs/nvrhi/src/vulkan/vulkan-device.cpp
	libs/nvrhi/src/vulkan/vulkan-graphics.cpp
	libs/nvrhi/src/vulkan/vulkan-meshlets.cpp
	libs/nvrhi/src/vulkan/vulkan-queries.cpp
	libs/nvrhi/src/vulkan/vulkan-queue.cpp
	libs/nvrhi/src/vulkan/vulkan-raytracing.cpp
	libs/nvrhi/src/vulkan/vulkan-resource-bindings.cpp
	libs/nvrhi/src/vulkan/vulkan-shader.cpp
	libs/nvrhi/src/vulkan/vulkan-staging-texture.cpp
	libs/nvrhi/src/vulkan/vulkan-state-tracking.cpp
	libs/nvrhi/src/vulkan/vulkan-texture.cpp
	libs/nvrhi/src/vulkan/vulkan-upload.cpp
)
# End of Code Modification - Vulkan Renderer

set(src_framework
	framework/CVarSystem.cpp
	framework/CmdSystem.cpp
	framework/Common.cpp
	framework/Compressor.cpp
	framework/JobSystem.cpp # Code Modification - Job System
	framework/FluidService.cpp # Code Modification - Blood Fluid
	framework/fluid/FluidSim.cpp # Code Modification - Blood Fluid
	framework/MemorySystem.cpp # Code Modification - Memory System
	framework/EngineCore.cpp # Code Modification - Engine Core
	framework/CrashReport.cpp # Code Modification - Crash Reports
	framework/StreamingIO.cpp # Code Modification - Streaming I/O
	framework/SafeFile.cpp # Code Modification - Safe Files
	framework/SettingsBackup.cpp # Code Modification - Safe Files
	framework/Console.cpp
	framework/DemoFile.cpp
	framework/DeclAF.cpp
	framework/DeclEntityDef.cpp
	framework/DeclFX.cpp
	framework/DeclManager.cpp
	framework/DeclParticle.cpp
	framework/DeclPDA.cpp
	framework/DeclSkin.cpp
	framework/DeclTable.cpp
	framework/Dhewm3SettingsMenu.cpp
	framework/Launcher.cpp # Code Modification - Game Launcher
	framework/GraphicsPresets.cpp # Code Modification - Graphics Presets
	framework/HDRSetup.cpp # Code Modification - HDR Setup
	framework/GameProfile.cpp # Code Modification - Game Profiles
	framework/OriginalDoom3.cpp # Code Modification - Original Doom 3
	framework/DeclGuide.cpp # Code Modification - Quake 4 Support
	framework/EngineModule.cpp # Code Modification - Engine Modules
	framework/DeclEffect.cpp # Code Modification - Quake 4 Effects
	framework/DeclQ4Types.cpp # Code Modification - Quake 4 Support
	framework/Automation.cpp # Code Modification - DarkRadiant Link
	framework/EffectPreview.cpp # Code Modification - Effect Preview
	framework/Benchmark.cpp # Code Modification - Benchmark
	framework/FrameTimes.cpp # Code Modification - Slow Frame Log
	# Code Modification - Studio Editor: the in-engine level editor
	framework/studio/Studio.cpp
	framework/studio/StudioDoc.cpp
	framework/studio/StudioScene.cpp
	framework/studio/StudioBrush.cpp
	framework/studio/StudioPatch.cpp
	framework/studio/StudioPaint.cpp
	framework/studio/StudioPreview.cpp
	framework/studio/StudioMaterialEditor.cpp
	framework/studio/StudioFxEditor.cpp
	framework/studio/StudioGpuFx.cpp # Code Modification - Studio GPU Effects
	framework/studio/Studio.h
	framework/studio/StudioLocal.h
	# End of Code Modification - Studio Editor
	framework/EditField.cpp
	framework/EventLoop.cpp
	framework/File.cpp
	framework/FileSystem.cpp
	framework/KeyInput.cpp
	framework/UsercmdGen.cpp
	framework/Session_menu.cpp
	framework/Session.cpp
	framework/async/AsyncClient.cpp
	framework/async/AsyncNetwork.cpp
	framework/async/AsyncServer.cpp
	framework/async/Introduction.cpp # Code Modification - Modern Multiplayer
	framework/async/RouterPort.cpp # Code Modification - Modern Multiplayer
	framework/async/MsgChannel.cpp
	framework/async/NetworkSystem.cpp
	framework/async/ServerScan.cpp
	framework/miniz/miniz.c
	framework/minizip/ioapi.c
	framework/minizip/unzip.cpp
)

always_optimize_sourcefile(framework/miniz/miniz.c)
always_optimize_sourcefile(framework/minizip/ioapi.c)
always_optimize_sourcefile(framework/minizip/unzip.cpp)

add_globbed_headers(src_framework "framework")

set(src_cm
	cm/CollisionModel_contacts.cpp
	cm/CollisionModel_contents.cpp
	cm/CollisionModel_debug.cpp
	cm/CollisionModel_files.cpp
	cm/CollisionModel_load.cpp
	cm/CollisionModel_rotate.cpp
	cm/CollisionModel_trace.cpp
	cm/CollisionModel_translate.cpp
)

add_globbed_headers(src_cm "cm")

set(src_dmap
	tools/compilers/dmap/dmap.cpp
	tools/compilers/dmap/facebsp.cpp
	tools/compilers/dmap/leakfile.cpp
	tools/compilers/dmap/map.cpp
	tools/compilers/dmap/optimize.cpp
	tools/compilers/dmap/output.cpp
	tools/compilers/dmap/portals.cpp
	tools/compilers/dmap/shadowopt3.cpp
	tools/compilers/dmap/tritjunction.cpp
	tools/compilers/dmap/tritools.cpp
	tools/compilers/dmap/ubrush.cpp
	tools/compilers/dmap/usurface.cpp
)

add_globbed_headers(src_dmap "tools/compilers/dmap")

set(src_aas
	tools/compilers/aas/AASBuild.cpp
	tools/compilers/aas/AASBuild_file.cpp
	tools/compilers/aas/AASBuild_gravity.cpp
	tools/compilers/aas/AASBuild_ledge.cpp
	tools/compilers/aas/AASBuild_merge.cpp
	tools/compilers/aas/AASCluster.cpp
	tools/compilers/aas/AASFile.cpp
	tools/compilers/aas/AASFile_optimize.cpp
	tools/compilers/aas/AASFile_sample.cpp
	tools/compilers/aas/AASReach.cpp
	tools/compilers/aas/AASFileManager.cpp
	tools/compilers/aas/Brush.cpp
	tools/compilers/aas/BrushBSP.cpp
)

add_globbed_headers(src_aas "tools/compilers/aas")

set(src_roq
	tools/compilers/roqvq/NSBitmapImageRep.cpp
	tools/compilers/roqvq/codec.cpp
	tools/compilers/roqvq/roq.cpp
	tools/compilers/roqvq/roqParam.cpp
)

add_globbed_headers(src_roq "tools/compilers/roqvq")

set(src_renderbump
	tools/compilers/renderbump/renderbump.cpp
)

add_globbed_headers(src_renderbump "tools/compilers/renderbump")

set(src_snd
	sound/snd_acoustics.cpp # Code Modification - Ray Traced Sound
	sound/snd_cache.cpp
	sound/snd_decoder.cpp
	sound/snd_doppler.cpp
	sound/snd_efxfile.cpp
	sound/snd_emitter.cpp
	sound/snd_raytrace.cpp # Code Modification - Ray Traced Sound
	sound/snd_shader.cpp
	sound/snd_speech.cpp
	sound/snd_system.cpp
	sound/snd_wavebake.cpp
	sound/snd_wavefile.cpp
	sound/snd_waves.cpp
	sound/snd_world.cpp

	sound/stbvorbis_impl.c
)

# baking takes minutes even with optimizations
always_optimize_sourcefile(sound/snd_waves.cpp)
always_optimize_sourcefile(sound/snd_acoustics.cpp)

always_optimize_sourcefile(sound/stbvorbis_impl.c)

add_globbed_headers(src_snd "sound")

set(src_ui
	ui/BindWindow.cpp
	ui/ChoiceWindow.cpp
	ui/DeviceContext.cpp
	ui/EditWindow.cpp
	ui/FieldWindow.cpp
	ui/GameBearShootWindow.cpp
	ui/GameBustOutWindow.cpp
	ui/GameSSDWindow.cpp
	ui/GuiScript.cpp
	ui/GuiTargets.cpp # Code Modification - Voice Controls
	ui/ListGUI.cpp
	ui/ListWindow.cpp
	ui/MarkerWindow.cpp
	ui/RegExp.cpp
	ui/RenderWindow.cpp
	ui/ScreenButtons.cpp
	ui/SimpleWindow.cpp
	ui/SliderWindow.cpp
	ui/UserInterface.cpp
	ui/Window.cpp
	ui/Winvar.cpp
)

add_globbed_headers(src_ui "ui")

set(src_idlib
	idlib/bv/Bounds.cpp
	idlib/bv/Frustum.cpp
	idlib/bv/Sphere.cpp
	idlib/bv/Box.cpp
	idlib/geometry/DrawVert.cpp
	idlib/geometry/Winding2D.cpp
	idlib/geometry/Surface_SweptSpline.cpp
	idlib/geometry/Winding.cpp
	idlib/geometry/Surface.cpp
	idlib/geometry/Surface_Patch.cpp
	idlib/geometry/TraceModel.cpp
	idlib/geometry/JointTransform.cpp
	idlib/hashing/CRC32.cpp
	idlib/hashing/MD4.cpp
	idlib/hashing/MD5.cpp
	idlib/math/Angles.cpp
	idlib/math/Lcp.cpp
	idlib/math/Math.cpp
	idlib/math/Matrix.cpp
	idlib/math/Ode.cpp
	idlib/math/Plane.cpp
	idlib/math/Pluecker.cpp
	idlib/math/Polynomial.cpp
	idlib/math/Quat.cpp
	idlib/math/Rotation.cpp
	idlib/math/Simd.cpp
	idlib/math/Simd_Generic.cpp
	idlib/math/Simd_AltiVec.cpp
	idlib/math/Simd_MMX.cpp
	idlib/math/Simd_3DNow.cpp
	idlib/math/Simd_SSE.cpp
	idlib/math/Simd_SSE2.cpp
	idlib/math/Simd_SSE3.cpp
	idlib/math/Vector.cpp
	idlib/BitMsg.cpp
	idlib/LangDict.cpp
	idlib/Lexer.cpp
	idlib/Lib.cpp
	idlib/containers/HashIndex.cpp
	idlib/Dict.cpp
	idlib/Str.cpp
	idlib/Parser.cpp
	idlib/MapFile.cpp
	idlib/CmdArgs.cpp
	idlib/Token.cpp
	idlib/Base64.cpp
	idlib/Timer.cpp
	idlib/Heap.cpp
	# Code Modification - SIMD SoA Math
	idlib/math/SimdSoA.cpp
	idlib/math/SimdSoA_SSE41.cpp
	idlib/math/SimdSoA_AVX2.cpp
	# End of Code Modification - SIMD SoA Math
)

# Code Modification - SIMD SoA Math: only these two files are compiled for SSE4.1 / AVX2 + FMA. idSIMDSoA picks
# them at runtime after checking the CPU, so the rest of the engine (and the game DLLs) still run on any x86 CPU.
# Other architectures compile them as empty stubs and use the scalar kernels.
if(cpu STREQUAL "x86_64" OR cpu STREQUAL "x86")
	if(MSVC)
		set_source_files_properties(idlib/math/SimdSoA_AVX2.cpp PROPERTIES COMPILE_OPTIONS "/arch:AVX2")
	else()
		set_source_files_properties(idlib/math/SimdSoA_SSE41.cpp PROPERTIES COMPILE_OPTIONS "-msse4.1")
		set_source_files_properties(idlib/math/SimdSoA_AVX2.cpp PROPERTIES COMPILE_OPTIONS "-mavx2;-mfma")
	endif()
endif()
# End of Code Modification - SIMD SoA Math

add_globbed_headers(src_idlib "idlib")

# Code Modification - Voice Controls: not for the dedicated server
set(src_voice
	framework/VoiceControl.cpp
	framework/VoiceControl.h
	framework/VoiceRecognizer.cpp
	framework/VoiceRecognizer.h
)
# End of Code Modification - Voice Controls

if(IMGUI)

	if(SDL3)
		set(src_imgui libs/imgui/backends/imgui_impl_sdl3.cpp)
	else()
		set(src_imgui libs/imgui/backends/imgui_impl_sdl2.cpp)
	endif()

set(src_imgui ${src_imgui}
	libs/imgui/backends/imgui_impl_opengl2.cpp
	
	libs/imgui/imgui.h
	libs/imgui/imgui.cpp
	libs/imgui/imgui_draw.cpp
	libs/imgui/imgui_tables.cpp
	libs/imgui/imgui_widgets.cpp
	
	libs/imgui/imgui_demo.cpp
	
	sys/sys_imgui.h
	sys/sys_imgui.cpp
	sys/imgui_savestyle.cpp
)
else()
set(src_imgui sys/sys_imgui.h)
endif()


# game code that is ours and the same for Doom 3 and Resurrection of Evil: compiled into both libraries, each time
# against that library's own Entity.h, Player.h and so on
set(src_game_shared
	game_shared/BendDoor.cpp
	game_shared/BendLattice.cpp
	game_shared/Bleeding.cpp
	game_shared/BloodFluid.cpp
	game_shared/BloodTracks.cpp
	game_shared/VisorDrops.cpp
	game_shared/Breath.cpp
	game_shared/Cloth.cpp
	game_shared/Coop.cpp
	game_shared/DeathThroes.cpp
	game_shared/ElectricArcs.cpp
	game_shared/ecs/AISystems.cpp
	game_shared/ecs/Ecs.cpp
	game_shared/FaceAnim.cpp
	game_shared/FireSpread.cpp
	game_shared/Flesh.cpp
	game_shared/GameSteps.cpp
	game_shared/GlassBits.cpp
	game_shared/GlassPane.cpp
	game_shared/MapCloth.cpp
	game_shared/MapGlass.cpp
	game_shared/NetSmooth.cpp
	game_shared/OwnBody.cpp
	game_shared/GlassSheet.cpp
	game_shared/Gore.cpp
	game_shared/GoreLevel.cpp
	game_shared/GoreSounds.cpp
	game_shared/Guts.cpp
	game_shared/Horror.cpp
	game_shared/Organs.cpp
	game_shared/physics/JoltRagdoll.cpp
	game_shared/physics/JoltWorld.cpp
	game_shared/PlayBot.cpp
	game_shared/PlayBotGrid.cpp
	game_shared/PoseInertia.cpp
	game_shared/PrecacheSpawns.cpp
	game_shared/ProcAnim.cpp
	game_shared/PropMaterial.cpp
	game_shared/RemasterExplore.cpp
	game_shared/RemasterHud.cpp
	game_shared/Scares.cpp
	game_shared/Sinew.cpp
	game_shared/Slash.cpp
	game_shared/SoftTets.cpp
	game_shared/SteamLeaks.cpp
	game_shared/Tear.cpp
	game_shared/TouchShapes.cpp
	game_shared/TetFlesh.cpp
	game_shared/Vehicle.cpp
	game_shared/PropBreak.cpp
	game_shared/PropPiece.cpp
	game_shared/WallDamage.cpp
	game_shared/Watchers.cpp
	game_shared/WoundReact.cpp
	game_shared/Wounds.cpp
)

add_globbed_headers(src_game_shared "game_shared")

set(src_game
	${src_game_shared}
	game/AF.cpp
	game/AFEntity.cpp
	game/Actor.cpp
	game/Camera.cpp
	game/Entity.cpp
	game/BrittleFracture.cpp
	game/Fx.cpp
	game/GameEdit.cpp
	game/Game_local.cpp
	game/Game_network.cpp
	game/Item.cpp
	game/IK.cpp
	game/Light.cpp
	game/Misc.cpp
	game/Mover.cpp
	game/Moveable.cpp
	game/MultiplayerGame.cpp
	game/Player.cpp
	game/PlayerIcon.cpp
	game/PlayerView.cpp
	game/Projectile.cpp
	game/Pvs.cpp
	game/SecurityCamera.cpp
	game/SmokeParticles.cpp
	game/Sound.cpp
	game/Target.cpp
	game/Trigger.cpp
	game/Weapon.cpp
	game/WorldSpawn.cpp
	game/ai/AAS.cpp
	game/ai/AAS_debug.cpp
	game/ai/AAS_pathing.cpp
	game/ai/AAS_routing.cpp
	game/ai/AI.cpp
	game/ai/AI_events.cpp
	game/ai/AI_pathing.cpp
	game/ai/AI_Vagary.cpp
	game/gamesys/Class.cpp
	game/gamesys/Event.cpp
	game/gamesys/SaveGame.cpp
	game/gamesys/SysCmds.cpp
	game/gamesys/SysCvar.cpp
	game/gamesys/TypeInfo.cpp
	game/anim/Anim.cpp
	game/anim/Anim_Blend.cpp
	game/anim/Anim_Import.cpp
	game/anim/Anim_Testmodel.cpp
	game/script/Script_Compiler.cpp
	game/script/Script_Interpreter.cpp
	game/script/Script_Program.cpp
	game/script/Script_Thread.cpp
	game/physics/Clip.cpp
	game/physics/Force.cpp
	game/physics/Force_Constant.cpp
	game/physics/Force_Drag.cpp
	game/physics/Force_Field.cpp
	game/physics/Force_Spring.cpp
	game/physics/Physics.cpp
	game/physics/Physics_AF.cpp
	game/physics/Physics_Actor.cpp
	game/physics/Physics_Base.cpp
	game/physics/Physics_Monster.cpp
	game/physics/Physics_Parametric.cpp
	game/physics/Physics_Player.cpp
	game/physics/Physics_RigidBody.cpp
	game/physics/Physics_Static.cpp
	game/physics/Physics_StaticMulti.cpp
	game/physics/Push.cpp
)

add_globbed_headers(src_game "game")

set(src_d3xp
	${src_game_shared}
	d3xp/AF.cpp
	d3xp/AFEntity.cpp
	d3xp/Actor.cpp
	d3xp/Camera.cpp
	d3xp/Entity.cpp
	d3xp/BrittleFracture.cpp
	d3xp/Fx.cpp
	d3xp/GameEdit.cpp
	d3xp/Game_local.cpp
	d3xp/Game_network.cpp
	d3xp/Item.cpp
	d3xp/IK.cpp
	d3xp/Light.cpp
	d3xp/Misc.cpp
	d3xp/Mover.cpp
	d3xp/Moveable.cpp
	d3xp/MultiplayerGame.cpp
	d3xp/Player.cpp
	d3xp/PlayerIcon.cpp
	d3xp/PlayerView.cpp
	d3xp/Projectile.cpp
	d3xp/Pvs.cpp
	d3xp/SecurityCamera.cpp
	d3xp/SmokeParticles.cpp
	d3xp/Sound.cpp
	d3xp/Target.cpp
	d3xp/Trigger.cpp
	d3xp/Weapon.cpp
	d3xp/WorldSpawn.cpp
	d3xp/ai/AAS.cpp
	d3xp/ai/AAS_debug.cpp
	d3xp/ai/AAS_pathing.cpp
	d3xp/ai/AAS_routing.cpp
	d3xp/ai/AI.cpp
	d3xp/ai/AI_events.cpp
	d3xp/ai/AI_pathing.cpp
	d3xp/ai/AI_Vagary.cpp
	d3xp/gamesys/Class.cpp
	d3xp/gamesys/Event.cpp
	d3xp/gamesys/SaveGame.cpp
	d3xp/gamesys/SysCmds.cpp
	d3xp/gamesys/SysCvar.cpp
	d3xp/gamesys/TypeInfo.cpp
	d3xp/anim/Anim.cpp
	d3xp/anim/Anim_Blend.cpp
	d3xp/anim/Anim_Import.cpp
	d3xp/anim/Anim_Testmodel.cpp
	d3xp/script/Script_Compiler.cpp
	d3xp/script/Script_Interpreter.cpp
	d3xp/script/Script_Program.cpp
	d3xp/script/Script_Thread.cpp
	d3xp/physics/Clip.cpp
	d3xp/physics/Force.cpp
	d3xp/physics/Force_Constant.cpp
	d3xp/physics/Force_Drag.cpp
	d3xp/physics/Force_Field.cpp
	d3xp/physics/Force_Spring.cpp
	d3xp/physics/Physics.cpp
	d3xp/physics/Physics_AF.cpp
	d3xp/physics/Physics_Actor.cpp
	d3xp/physics/Physics_Base.cpp
	d3xp/physics/Physics_Monster.cpp
	d3xp/physics/Physics_Parametric.cpp
	d3xp/physics/Physics_Player.cpp
	d3xp/physics/Physics_RigidBody.cpp
	d3xp/physics/Physics_Static.cpp
	d3xp/physics/Physics_StaticMulti.cpp
	d3xp/physics/Push.cpp
	d3xp/Grabber.cpp
	d3xp/physics/Force_Grab.cpp
)

add_globbed_headers(src_d3xp "d3xp")

set(src_debuggerServer
	tools/debugger/DebuggerBreakpoint.h
	tools/debugger/DebuggerBreakpoint.cpp
	tools/debugger/DebuggerServer.h
	tools/debugger/DebuggerServer.cpp
	tools/debugger/DebuggerMessages.h
	tools/debugger/debugger.cpp
)

set(src_core
	${src_renderer}
	${src_framework}
	${src_cm}
	${src_dmap}
	${src_aas}
	${src_roq}
	${src_renderbump}
	${src_snd}
	${src_ui}
)

set(src_stub_openal		sys/stub/openal_stub.cpp)
set(src_stub_gl			sys/stub/stub_gl.cpp sys/stub/stub_render.cpp)


# Code Modification - Vulkan Renderer Stage 12: the MFC editors were removed, the server side of the script debugger stays
set(src_editor_tools "tools/edit_public.h" "tools/debugger/debugger_common.h")
list(APPEND src_editor_tools
	${src_debuggerServer}
)
# End of Code Modification - Vulkan Renderer Stage 12


if(AROS)
	set(DHEWM3BINARY "ADoom3")
	set(sys_libs ${sys_libs} dynmod)

	set(src_sys_base
		sys/cpu.cpp
		sys/threads.cpp
		sys/events.cpp
		sys/sys_local.cpp
		sys/aros/aros_net.cpp
		sys/aros/aros_signal.cpp
		sys/aros/aros_main.cpp
		 sys/aros/aros_dynmodcommon.cpp
		sys/aros/aros_support.cpp
		sys/aros/aros_dos.cpp
	)

	set(src_sys_core
		sys/glimp.cpp
	)
elseif(APPLE)
	set(OSX_RESOURCE_FILES
		"${CMAKE_SOURCE_DIR}/sys/osx/Doom3.icns"
		"${CMAKE_SOURCE_DIR}/sys/osx/Doom 3.rsrc"
	)

	set_source_files_properties(${OSX_RESOURCE_FILES} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)

	set(src_sys_base
		sys/cpu.cpp
		sys/threads.cpp
		sys/events.cpp
		sys/sys_local.cpp
		sys/posix/posix_net.cpp
		sys/net_address.cpp # Code Modification - Modern Multiplayer
		sys/posix/posix_main.cpp
		sys/OldLogs.cpp # Code Modification - Slow Frame Log
		sys/stub/crash_stub.cpp # Code Modification - Crash Reports
	)

	set(src_sys_core
		sys/glimp.cpp
		sys/osx/DOOMController.mm
		sys/osx/macosx_misc.mm
		sys/osx/SDLMain.m
		${OSX_RESOURCE_FILES}
	)
elseif(WIN32)

	set(src_sys_base
		sys/cpu.cpp
		sys/threads.cpp
		sys/events.cpp
		sys/sys_local.cpp
		sys/win32/win_crash.cpp # Code Modification - Crash Reports
		sys/LogFile.cpp # Code Modification - Background Log
		sys/win32/win_input.cpp
		sys/win32/win_main.cpp
		sys/OldLogs.cpp # Code Modification - Slow Frame Log
		sys/win32/win_net.cpp
		sys/net_address.cpp # Code Modification - Modern Multiplayer
		sys/win32/win_shared.cpp
		sys/win32/win_syscon.cpp
	)

	if(NOT SDL2 AND NOT SDL3)
		# only SDL1.2 still uses SDL_win32_main.c
		set(src_sys_base ${src_sys_base} sys/win32/SDL_win32_main.c)
	endif()

	# adding the few relevant headers in sys/ manually..
	set(src_sys_base ${src_sys_base}
		sys/platform.h
		sys/sys_local.h
		sys/sys_public.h
		sys/win32/win_local.h
	)

	set(src_sys_core
		sys/glimp.cpp
	)

	set(src_sys_core ${src_sys_core} "${CMAKE_SOURCE_DIR}/sys/win32/rc/dhewm3.rc" )

else()
	set(src_sys_base
		sys/cpu.cpp
		sys/threads.cpp
		sys/events.cpp
		sys/sys_local.cpp
		sys/posix/posix_net.cpp
		sys/net_address.cpp # Code Modification - Modern Multiplayer
		sys/posix/posix_main.cpp
		sys/OldLogs.cpp # Code Modification - Slow Frame Log
		sys/stub/crash_stub.cpp # Code Modification - Crash Reports
		sys/linux/main.cpp
	)

	set(src_sys_core
		sys/glimp.cpp
	)
endif()

include_directories(${CMAKE_BINARY_DIR})
include_directories(${CMAKE_SOURCE_DIR})

add_library(idlib STATIC ${src_idlib})
if(SDL3)
	target_link_libraries(idlib SDL3::Headers) # so it can use SDL_Endian.h
endif()
if (AROS)
	if(CMAKE_SYSTEM_PROCESSOR STREQUAL "i386")
		set(AROS_ARCH "x86")
	else()
		set(AROS_ARCH ${CMAKE_SYSTEM_PROCESSOR})
	endif()
else()
	if(D3_COMPILER_IS_GCC_OR_CLANG AND NOT MINGW)
		set_target_properties(idlib PROPERTIES COMPILE_FLAGS "-fPIC")
	endif()
endif()

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX neo FILES ${src_idlib})

if(HARDLINK_GAME)
	if(BASE)
		set(src_core ${src_core} ${src_game})
		set(game_includes "${CMAKE_SOURCE_DIR}/game" "${CMAKE_SOURCE_DIR}/game_shared")
		if(D3XP)
			message(WARNING "hardlinking the base game, d3xp will not be supported (disable BASE for D3XP support with HARDLINK_GAME)")
		endif()
		
	elseif(D3XP)
		set(src_core ${src_core} ${src_d3xp})
		set(game_includes "${CMAKE_SOURCE_DIR}/d3xp" "${CMAKE_SOURCE_DIR}/game_shared")
	endif()
endif()# HARDLINK_GAME

# Code Modification - Engine Modules: Engine code for other idTech 4 games that must stay out of this
# repository (see framework/EngineModule.h) is compiled in from folders on the builder's machine.
# Each folder's module.cmake appends to DHEWM3_PRIVATE_MODULE_SOURCES and may add include dirs.
set(DHEWM3_PRIVATE_MODULES "" CACHE STRING "';'-separated folders with private engine modules (module.cmake in each), empty = none")
set(DHEWM3_PRIVATE_MODULE_SOURCES "")
foreach(module_dir ${DHEWM3_PRIVATE_MODULES})
	if(NOT EXISTS "${module_dir}/module.cmake")
		message(FATAL_ERROR "private engine module folder ${module_dir} has no module.cmake")
	endif()
	set(DHEWM3_MODULE_DIR "${module_dir}")
	include("${module_dir}/module.cmake")
	message(STATUS "Private engine module: ${module_dir}")
endforeach()
# kept out of src_core: source_group(TREE) only accepts files inside this source tree
source_group("private modules" FILES ${DHEWM3_PRIVATE_MODULE_SOURCES})
# End of Code Modification - Engine Modules
# Code Modification - Jolt Physics: Jolt Physics 5.7 (MIT) with its own CMake file, pinned to what the
# engine needs: no GPU compute, debug renderer, profiler, object streams or install rules; the DLL MSVC runtime
# like the rest of dhewm3; cross platform determinism (the same simulation on every platform, for demos and
# multiplayer); no AVX so it runs on every x86-64 CPU; warnings not as errors. Only the engine includes Jolt's
# headers; game DLLs use the abstract idPhysicsService (framework/PhysicsService.h).
if(JOLT AND NOT CORE AND NOT DEDICATED)
	set(JOLT OFF)
endif()
if(JOLT)
	foreach(opt USE_STATIC_MSVC_RUNTIME_LIBRARY JPH_USE_DX12 JPH_USE_VK JPH_USE_MTL JPH_USE_CPU_COMPUTE
			ENABLE_ALL_WARNINGS ENABLE_INSTALL ENABLE_OBJECT_STREAM DEBUG_RENDERER_IN_DEBUG_AND_RELEASE
			PROFILER_IN_DEBUG_AND_RELEASE INTERPROCEDURAL_OPTIMIZATION FLOATING_POINT_EXCEPTIONS_ENABLED
			USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD USE_ASSERTS
			TARGET_UNIT_TESTS TARGET_HELLO_WORLD TARGET_PERFORMANCE_TEST TARGET_SAMPLES TARGET_VIEWER)
		set(${opt} OFF CACHE BOOL "" FORCE)
	endforeach()
	set(CROSS_PLATFORM_DETERMINISTIC ON CACHE BOOL "" FORCE)
	add_subdirectory(libs/JoltPhysics/Build ${CMAKE_BINARY_DIR}/jolt EXCLUDE_FROM_ALL)
	set_target_properties(Jolt PROPERTIES POSITION_INDEPENDENT_CODE ON)
	message(STATUS "Jolt Physics service enabled")
endif()

function(d3_add_jolt target)
	target_sources(${target} PRIVATE framework/JoltPhysics.cpp)
	target_compile_definitions(${target} PRIVATE D3_JOLT)
	target_link_libraries(${target} Jolt)
	set_target_properties(${target} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
	# Jolt's inline math in its headers must be compiled like Jolt: the SSE4.2 instructions it was built for
	# and no fused multiply-add (or the simulation differs between builds)
	if(NOT MSVC)
		if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64|i.86|x86")
			set_source_files_properties(framework/JoltPhysics.cpp PROPERTIES COMPILE_OPTIONS "-msse4.2;-mpopcnt;-ffp-contract=off")
		else()
			set_source_files_properties(framework/JoltPhysics.cpp PROPERTIES COMPILE_OPTIONS "-ffp-contract=off")
		endif()
	elseif(WIN32)
		set_source_files_properties(framework/JoltPhysics.cpp PROPERTIES COMPILE_DEFINITIONS NOMINMAX)
	endif()
	if(WIN32 AND NOT MSVC)
		set_property(SOURCE framework/JoltPhysics.cpp APPEND PROPERTY COMPILE_DEFINITIONS NOMINMAX)
	endif()
endfunction()
# End of Code Modification - Jolt Physics

# Code Modification - KTX2 Textures: Zstandard (BSD) packs the levels of the image cache files
add_library(zstd STATIC libs/zstd/zstd.c)
# End of Code Modification - KTX2 Textures

# Code Modification - Modern Multiplayer: miniupnpc (BSD) asks home routers for an open port
set(src_miniupnpc
	libs/miniupnpc/src/addr_is_reserved.c
	libs/miniupnpc/src/connecthostport.c
	libs/miniupnpc/src/igd_desc_parse.c
	libs/miniupnpc/src/minisoap.c
	libs/miniupnpc/src/minissdpc.c
	libs/miniupnpc/src/miniupnpc.c
	libs/miniupnpc/src/miniwget.c
	libs/miniupnpc/src/minixml.c
	libs/miniupnpc/src/portlistingparse.c
	libs/miniupnpc/src/receivedata.c
	libs/miniupnpc/src/upnpcommands.c
	libs/miniupnpc/src/upnpdev.c
	libs/miniupnpc/src/upnperrors.c
	libs/miniupnpc/src/upnpreplyparse.c
)
add_library(miniupnpc STATIC ${src_miniupnpc})
target_include_directories(miniupnpc PRIVATE libs/miniupnpc libs/miniupnpc/include)
target_compile_definitions(miniupnpc PRIVATE MINIUPNP_STATICLIB)
if(MSVC)
	target_compile_definitions(miniupnpc PRIVATE _CRT_SECURE_NO_WARNINGS _WINSOCK_DEPRECATED_NO_WARNINGS)
endif()
if(NOT WIN32)
	target_compile_definitions(miniupnpc PRIVATE _GNU_SOURCE _DEFAULT_SOURCE MINIUPNPC_SET_SOCKET_TIMEOUT MINIUPNPC_GET_SRC_ADDR)
endif()
# End of Code Modification - Modern Multiplayer

if(CORE)
	add_executable(${DHEWM3BINARY} WIN32 MACOSX_BUNDLE
		${src_core}
		${DHEWM3_PRIVATE_MODULE_SOURCES} # Code Modification - Engine Modules
		${src_sys_base}
		${src_sys_core}
		${src_imgui}
		${src_voice} # Code Modification - Voice Controls
		${src_editor_tools}
	)
	
	if(MSVC AND CMAKE_MAJOR_VERSION GREATER 3 OR ( CMAKE_MAJOR_VERSION EQUAL 3 AND CMAKE_MINOR_VERSION GREATER_EQUAL 6 ))
		# CMake >= 3.6 supports setting the default project started for debugging (instead of trying to launch ALL_BUILD ...)
		set_property(DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR} PROPERTY VS_STARTUP_PROJECT ${DHEWM3BINARY})
	endif()

	source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX neo FILES ${src_core} ${src_sys_base} ${src_sys_core} ${src_imgui} ${src_voice} ${src_editor_tools})

	target_include_directories(${DHEWM3BINARY} PRIVATE "${CMAKE_SOURCE_DIR}/libs/imgui")

	# Code Modification - Vulkan Renderer
	if(VULKAN)
		add_library(nvrhi STATIC ${src_nvrhi})
		set_target_properties(nvrhi PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON POSITION_INDEPENDENT_CODE ON)
		target_include_directories(nvrhi PUBLIC "${CMAKE_SOURCE_DIR}/libs/nvrhi/include" "${CMAKE_SOURCE_DIR}/libs/vulkan/include")
		target_include_directories(nvrhi PRIVATE "${CMAKE_SOURCE_DIR}/libs/nvrhi/src")
		target_compile_definitions(nvrhi PUBLIC NVRHI_WITH_AFTERMATH=0)
		if(WIN32)
			# the platform define changes Vulkan-Hpp's dispatcher layout, so the engine must see it too
			target_compile_definitions(nvrhi PUBLIC VK_USE_PLATFORM_WIN32_KHR)
			target_compile_definitions(nvrhi PRIVATE NOMINMAX)
			# windows.h comes in through vulkan.h there; the old editors still use its min / max macros
			set_source_files_properties(${src_vulkan} PROPERTIES COMPILE_DEFINITIONS NOMINMAX)
		endif()
		if(MSVC)
			# Vulkan-Hpp needs big object files
			target_compile_options(nvrhi PRIVATE /bigobj)
		endif()

		target_sources(${DHEWM3BINARY} PRIVATE ${src_vulkan})
		source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX neo FILES ${src_vulkan})
		set_target_properties(${DHEWM3BINARY} PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
		if(MSVC)
			target_compile_options(${DHEWM3BINARY} PRIVATE /bigobj)
		endif()
		target_link_libraries(${DHEWM3BINARY} nvrhi)

		# meshoptimizer (MIT): meshlets and LODs of the GPU scene
		file(GLOB src_meshoptimizer "libs/meshoptimizer/src/*.cpp")
		add_library(meshoptimizer STATIC ${src_meshoptimizer})
		set_target_properties(meshoptimizer PROPERTIES POSITION_INDEPENDENT_CODE ON)
		target_include_directories(meshoptimizer PUBLIC "${CMAKE_SOURCE_DIR}/libs/meshoptimizer/src" "${CMAKE_SOURCE_DIR}/libs/meshoptimizer")
		target_link_libraries(${DHEWM3BINARY} meshoptimizer)
	endif()
	# End of Code Modification - Vulkan Renderer

if(HARDLINK_GAME)
	target_include_directories(${DHEWM3BINARY} PRIVATE ${game_includes})
else()
	set_target_properties(${DHEWM3BINARY} PROPERTIES COMPILE_DEFINITIONS "__DOOM_DLL__")
endif()
	set_target_properties(${DHEWM3BINARY} PROPERTIES LINK_FLAGS "${ldflags}")
	# Code Modification - Vulkan Renderer: after COMPILE_DEFINITIONS was set above
	if(VULKAN)
		target_compile_definitions(${DHEWM3BINARY} PRIVATE D3_VULKAN)
	endif()
	# End of Code Modification - Vulkan Renderer
	# Code Modification - Jolt Physics
	if(JOLT)
		d3_add_jolt(${DHEWM3BINARY})
	endif()
	# End of Code Modification - Jolt Physics
	# Code Modification - Whole Program Optimization: Release only
	if(WHOLE_PROGRAM_OPT AND NOT PGO) # PGO brings its own
		set_target_properties(${DHEWM3BINARY} idlib PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE ON)
	endif()
	# End of Code Modification - Whole Program Optimization
	set_target_properties(${DHEWM3BINARY} PROPERTIES MACOSX_BUNDLE_INFO_PLIST ${PROJECT_SOURCE_DIR}/sys/osx/Info.plist)

	target_link_libraries(${DHEWM3BINARY}
		zstd # Code Modification - KTX2 Textures
		miniupnpc # Code Modification - Modern Multiplayer
		idlib
		${OPENAL_LIBRARY}
		${CURL_LIBRARY}
		${SDLx_LIBRARY}
		${sys_libs}
	)

	if(NOT APPLE AND NOT WIN32)
		install(TARGETS ${DHEWM3BINARY}
				RUNTIME DESTINATION "${bindir}"
				LIBRARY DESTINATION "${libdir}"
				ARCHIVE DESTINATION "${libdir}"
		)
	endif()
endif()

if(DEDICATED)
	add_executable(${DHEWM3BINARY}ded WIN32 MACOSX_BUNDLE
		${src_core}
		${DHEWM3_PRIVATE_MODULE_SOURCES} # Code Modification - Engine Modules
		${src_stub_openal}
		${src_stub_gl}
		${src_sys_base}
		${src_debuggerServer}
	)
	
	source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX neo FILES ${src_core} ${src_sys_base} ${src_stub_openal} ${src_stub_gl} ${src_debuggerServer})

if(HARDLINK_GAME)
	set_target_properties(${DHEWM3BINARY}ded PROPERTIES COMPILE_DEFINITIONS "IMGUI_DISABLE;ID_DEDICATED")
	target_include_directories(${DHEWM3BINARY}ded PRIVATE ${game_includes})
else()
	set_target_properties(${DHEWM3BINARY}ded PROPERTIES COMPILE_DEFINITIONS "IMGUI_DISABLE;ID_DEDICATED;__DOOM_DLL__")
endif()
	set_target_properties(${DHEWM3BINARY}ded PROPERTIES LINK_FLAGS "${ldflags}")
	# Code Modification - Jolt Physics: a dedicated server runs the game, so it needs the physics service too
	if(JOLT)
		d3_add_jolt(${DHEWM3BINARY}ded)
	endif()
	# End of Code Modification - Jolt Physics
	target_link_libraries(${DHEWM3BINARY}ded
		zstd # Code Modification - KTX2 Textures
		miniupnpc # Code Modification - Modern Multiplayer
		idlib
		${CURL_LIBRARY}
		${SDLx_LIBRARY}
		${sys_libs}
	)

	if(NOT APPLE AND NOT WIN32)
		install(TARGETS ${DHEWM3BINARY}ded
				RUNTIME DESTINATION "${bindir}"
				LIBRARY DESTINATION "${libdir}"
				ARCHIVE DESTINATION "${libdir}"
		)
	endif()
endif()

if(BASE AND NOT HARDLINK_GAME)
	if (AROS)
		add_executable(base ${src_game} sys/aros/aros_dynmodule.cpp sys/aros/aros_dynmodcommon.cpp)
		target_link_libraries(base idlib dynmodglue)
		set_target_properties(base PROPERTIES OUTPUT_NAME "base.aros-${AROS_ARCH}")
	else()
		add_library(base SHARED ${src_game})
	endif()
	
	source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX neo FILES ${src_game})
	
	set_target_properties(base PROPERTIES PREFIX "")
	set_target_properties(base PROPERTIES COMPILE_DEFINITIONS "GAME_DLL")
	target_include_directories(base PRIVATE "${CMAKE_SOURCE_DIR}/game" "${CMAKE_SOURCE_DIR}/game_shared")
	set_target_properties(base PROPERTIES LINK_FLAGS "${ldflags}")
	set_target_properties(base PROPERTIES INSTALL_NAME_DIR "@executable_path")
	if (AROS)
		target_link_libraries(base idlib dynmod)
	else()
		target_link_libraries(base idlib)
	endif()

	if(NOT APPLE AND NOT WIN32)
		install(TARGETS base
				RUNTIME DESTINATION "${bindir}"
				LIBRARY DESTINATION "${libdir}"
				ARCHIVE DESTINATION "${libdir}"
		)
	endif()
endif()

if(D3XP AND NOT HARDLINK_GAME)
	if (AROS)
		add_executable(d3xp ${src_d3xp} sys/aros/aros_dynmodule.cpp sys/aros/aros_dynmodcommon.cpp)
		target_link_libraries(d3xp dynmodglue)
		set_target_properties(d3xp PROPERTIES OUTPUT_NAME "d3xp.aros-${AROS_ARCH}")
	else()
		add_library(d3xp SHARED ${src_d3xp})
	endif()
	source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} PREFIX neo FILES ${src_d3xp})
	set_target_properties(d3xp PROPERTIES PREFIX "")
	set_target_properties(d3xp PROPERTIES COMPILE_DEFINITIONS "GAME_DLL;_D3XP;CTF")
	target_include_directories(d3xp PRIVATE "${CMAKE_SOURCE_DIR}/d3xp" "${CMAKE_SOURCE_DIR}/game_shared")
	set_target_properties(d3xp PROPERTIES LINK_FLAGS "${ldflags}")
	set_target_properties(d3xp PROPERTIES INSTALL_NAME_DIR "@executable_path")
	if (AROS)
		target_link_libraries(d3xp idlib dynmod)
	else()
		target_link_libraries(d3xp idlib)
	endif()

	if(NOT APPLE AND NOT WIN32)
		install(TARGETS d3xp
				RUNTIME DESTINATION "${bindir}"
				LIBRARY DESTINATION "${libdir}"
				ARCHIVE DESTINATION "${libdir}"
		)
	endif()
endif()

# Code Modification - Profile Guided Optimization: not Jolt, whose results must not depend on the build, and not Quake 4
if(PGO)
	include(ProfileGuided)
	d3_profile_guided_code(idlib)
	if(CORE)
		d3_profile_guided_code(nvrhi)
		d3_profile_guided(${DHEWM3BINARY})
	endif()
	if(BASE AND NOT HARDLINK_GAME)
		d3_profile_guided(base)
	endif()
	if(D3XP AND NOT HARDLINK_GAME)
		d3_profile_guided(d3xp)
	endif()
endif()
# End of Code Modification - Profile Guided Optimization

# Code Modification - Quake 4 Support: build the private Quake 4 game library (q4game) when its folder is
# given. The folder's CMakeLists.txt defines the target; it can use the idlib target and the engine source
# tree (DHEWM3_NEO_DIR), and DHEWM3_GAME_LDFLAGS for the same link flags as the Doom 3 game libraries.
if(Q4_GAME_DIR AND NOT HARDLINK_GAME)
	if(NOT EXISTS "${Q4_GAME_DIR}/CMakeLists.txt")
		message(FATAL_ERROR "Q4_GAME_DIR is set to ${Q4_GAME_DIR}, but there is no CMakeLists.txt in it")
	endif()
	set(DHEWM3_NEO_DIR "${CMAKE_SOURCE_DIR}")
	set(DHEWM3_GAME_LDFLAGS "${ldflags}")
	add_subdirectory("${Q4_GAME_DIR}" "${CMAKE_BINARY_DIR}/q4game")
endif()
# End of Code Modification - Quake 4 Support
