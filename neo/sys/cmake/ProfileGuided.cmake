# Copyright (C) 2026 Dhewm3Enhanced contributors. Written by Claude (AI). License: COPYING.txt
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Profile guided optimization with Visual C++: the compiler learns from a play session what runs often. See
# docs/ProfileGuidedOptimization.md.
#
#	d3_profile_guided_code( target... )		libraries whose code ends up in one of the programs below
#	d3_profile_guided( target )				the exe or a game DLL
#
# PGO is OFF, LEARN or USE. Release only. PGO_DIR holds <target>.pgd (what the learning build knows about its own code)
# and the .pgc files (what a session counted). Both steps must be made from the same source.

if(NOT PGO MATCHES "^(LEARN|USE)$")
	message(FATAL_ERROR "PGO is ${PGO}, but must be OFF, LEARN or USE")
endif()
if(NOT MSVC)
	message(FATAL_ERROR "PGO=${PGO} is only written for Visual C++")
endif()

set(PGO_DIR "${CMAKE_BINARY_DIR}/pgo" CACHE PATH "Where PGO=LEARN puts the .pgd files and PGO=USE reads them and the .pgc files of the play session")
# Counting every way through a function (PATH) is more exact, but slows the game down more, and a game that stutters
# is not played like a real one. Two threads counting at once may lose a count (NOEXACT), which changes nothing.
set(PGO_LEARN_ARGS "NOEXACT,NOPATH,COUNTER64" CACHE STRING "Arguments of the linker's /GENPROFILE for PGO=LEARN")
file(MAKE_DIRECTORY "${PGO_DIR}")

if(PGO STREQUAL "LEARN")
	# the exe and the game DLLs of a learning build don't start without it
	get_filename_component(pgo_bin_dir "${CMAKE_LINKER}" DIRECTORY)
	find_file(PGO_RUNTIME pgort140.dll HINTS "${pgo_bin_dir}" NO_DEFAULT_PATH)
	if(NOT PGO_RUNTIME)
		message(FATAL_ERROR "pgort140.dll is not in ${pgo_bin_dir}: Visual Studio's profile guided optimization tools are missing")
	endif()
endif()

function(d3_profile_guided_code)
	foreach(target ${ARGN})
		target_compile_options(${target} PRIVATE $<$<CONFIG:Release>:/GL>)
		get_target_property(type ${target} TYPE)
		if(type STREQUAL "STATIC_LIBRARY")
			set_property(TARGET ${target} APPEND PROPERTY STATIC_LIBRARY_OPTIONS $<$<CONFIG:Release>:/LTCG>)
		endif()
	endforeach()
endfunction()

function(d3_profile_guided target)
	d3_profile_guided_code(${target})
	set(link_options /LTCG /INCREMENTAL:NO)

	if(PGO STREQUAL "LEARN")
		list(APPEND link_options "/GENPROFILE:${PGO_LEARN_ARGS},PGD=${PGO_DIR}/${target}.pgd")
		target_link_libraries(${target} pgobootrun.lib)
		add_custom_command(TARGET ${target} POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different "${PGO_RUNTIME}" "$<TARGET_FILE_DIR:${target}>")
	else()
		# The linker reads all <target>!*.pgc beside the .pgd and writes into the .pgd. It gets copies, so that linking
		# twice counts nothing twice. What was saved after each level is named <target>-level!*.pgc, hence the new names.
		file(GLOB sessions "${PGO_DIR}/${target}!*.pgc" "${PGO_DIR}/${target}-level!*.pgc")
		list(LENGTH sessions num_sessions)
		if(num_sessions EQUAL 0)
			# without counts everything would count as rarely used
			message(WARNING "PGO: nothing was learned about ${target} (no ${target}*.pgc in ${PGO_DIR}), it is optimized without")
		elseif(NOT EXISTS "${PGO_DIR}/${target}.pgd")
			message(FATAL_ERROR "PGO: ${PGO_DIR}/${target}.pgd is missing, the build with PGO=LEARN writes it")
		else()
			set(work_dir "${PGO_DIR}/use/${target}")
			file(REMOVE_RECURSE "${work_dir}")
			configure_file("${PGO_DIR}/${target}.pgd" "${work_dir}/${target}.pgd" COPYONLY)
			set(number 0)
			foreach(session ${sessions})
				math(EXPR number "${number} + 1")
				configure_file("${session}" "${work_dir}/${target}!${number}.pgc" COPYONLY)
			endforeach()
			list(APPEND link_options "/USEPROFILE:PGD=${work_dir}/${target}.pgd")
			message(STATUS "PGO: ${target} uses ${num_sessions} recordings")
		endif()
	endif()

	foreach(link_option ${link_options})
		target_link_options(${target} PRIVATE "$<$<CONFIG:Release>:${link_option}>")
	endforeach()
endfunction()

if(PGO STREQUAL "LEARN")
	# only the files that save the counts, so that PGO=USE compiles nothing else again
	set_property(SOURCE framework/Session.cpp game/Game_local.cpp d3xp/Game_local.cpp
		APPEND PROPERTY COMPILE_DEFINITIONS $<$<CONFIG:Release>:D3_PGO_LEARN>)
endif()
