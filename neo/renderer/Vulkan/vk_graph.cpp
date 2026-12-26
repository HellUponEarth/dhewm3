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

===========================================================================
*/

// Code Modification - Vulkan Renderer ///////////////////////////////////////////////////////////////
// Frame graph: parallel command recording, graphics + async compute submission, and the dynamic
// resolution scaler. See "Frame graph" in vk_local.h for the rules passes follow.
//
// Why one command list per pass: recording is the CPU cost of a GPU-driven renderer that is left after
// per object work moved to the GPU, and NVRHI command lists can be recorded on any thread, so passes
// record side by side on the job system. Submission stays on the main thread and in pass order, which
// keeps results identical to serial recording.

// NVRHI and the C++ standard headers must come before idlib's string macros (strcmp etc.) or MSVC fails.
#include <nvrhi/vulkan.h>
// Code Modification - Vulkan Renderer Pass Times
#include <algorithm>
#include <mutex>	// Code Modification - Benchmark
#include <string>
#include <unordered_map>
#include <vector>
// End of Code Modification - Vulkan Renderer Pass Times

#include "sys/platform.h"
#include "framework/CrashReport.h"	// Code Modification - Crash Reports
#include "framework/JobSystem.h"
#include "renderer/tr_local.h"
#include "renderer/RenderStats.h"	// Code Modification - Benchmark

#include "framework/FrameTimes.h"
#include "renderer/Vulkan/vk_local.h"

idCVar r_vkParallelRecording( "r_vkParallelRecording", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: record the command lists of the frame's passes in parallel on the job system "
	"(needs com_jobs 1 to have worker threads)" );
idCVar r_vkDynamicResolution( "r_vkDynamicResolution", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE,
	"Vulkan renderer: lower the 3D render resolution when the GPU can't hold r_vkDynResTargetMs; the "
	"temporal upscaler brings it back to the output size" );
idCVar r_vkDynResTargetMs( "r_vkDynResTargetMs", "0", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: GPU frame time the dynamic resolution aims for, in milliseconds; 0 = the display "
	"refresh rate (r_displayRefresh, 60 Hz when unset)" );
// Code Modification - Vulkan Renderer Dynamic Resolution Fix: half resolution looked like a depth of field
// blur at 1080p; 0.75 keeps the upscaled image sharp
idCVar r_vkDynResMin( "r_vkDynResMin", "0.75", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: smallest dynamic resolution scale per axis", 0.25f, 1.0f );
// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
idCVar r_vkDynResMax( "r_vkDynResMax", "1", CVAR_RENDERER | CVAR_FLOAT | CVAR_ARCHIVE,
	"Vulkan renderer: largest dynamic resolution scale per axis (below 1 renders below the output size "
	"all the time)", 0.25f, 1.0f );
idCVar r_vkShowGraph( "r_vkShowGraph", "0", CVAR_RENDERER | CVAR_BOOL,
	"Vulkan renderer: print the passes of the next frame graph and the dynamic resolution state" );
// Code Modification - Vulkan Renderer Pass Times: per pass GPU times for profiling (the user's 1080p 60 FPS
// target); reads the timers dynamic resolution already takes, so it costs nothing but the printing
idCVar r_vkPassTimes( "r_vkPassTimes", "0", CVAR_RENDERER | CVAR_INTEGER,
	"Vulkan renderer: every this many frames, print each pass's average GPU time (ms per frame), 0 = off", 0, 100000 );
// End of Code Modification - Vulkan Renderer Pass Times

extern idCVar r_displayRefresh;

const int VK_MAX_PASSES = 64;
// frame times averaged by the dynamic resolution scaler
// Code Modification - Vulkan Renderer Dynamic Resolution Fix: longer average (was 4)
const int VK_DYNRES_HISTORY = 8;
// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix

typedef struct {
	const char *				name;
	vkQueue_t					queue;
	vkPassFunc_t				func;
	void *						data;
	int							waitFor[4];		// passes on the other queue, -1 = unused
	nvrhi::CommandListHandle	lists[VK_MAX_FRAMES];	// per frame slot, reused
	uint64_t					submitted;		// submission instance once submitted, 0 = not yet
	bool						countAsync;		// Code Modification - Async BLAS Builds
	int							timer;			// Code Modification - Vulkan Renderer Dynamic Resolution Fix: its timed span, -1 = none
} vkGraphPass_t;

// Code Modification - Vulkan Renderer Dynamic Resolution Fix: timed spans per frame slot (the frame list's
// submissions and the graphics queue passes of every view)
const int VK_MAX_TIMED_SPANS = 256;
// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix

static struct {
	vkGraphPass_t				passes[VK_MAX_PASSES];
	int							numPasses;
	bool						begun;

	// dynamic resolution
	float						history[VK_DYNRES_HISTORY];
	int							historyCount;
	int							historyNext;
	int							settleFrames;	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
	nvrhi::TimerQueryHandle		spanTimers[VK_MAX_FRAMES][VK_MAX_TIMED_SPANS];
	int							spansUsed[VK_MAX_FRAMES];
	bool						spansLost[VK_MAX_FRAMES];	// ran out of timers: not a sample
	const char *				spanNames[VK_MAX_FRAMES][VK_MAX_TIMED_SPANS];	// Code Modification - Vulkan Renderer Pass Times
	bool						spanDetail[VK_MAX_FRAMES][VK_MAX_TIMED_SPANS];	// Code Modification - Benchmark: not part of the frame's sum
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	byte						spanBeside[VK_MAX_FRAMES][VK_MAX_TIMED_SPANS];	// Code Modification - Async BLAS Builds: 1 = async work the frame waits for, 2 = graphics passes that run beside it
} vkg;

/*
================================================================================================

	Init / shutdown

================================================================================================
*/

void VK_Graph_Init( void ) {
	memset( vkg.history, 0, sizeof( vkg.history ) );
	vkg.historyCount = 0;
	vkg.historyNext = 0;
	vkg.settleFrames = 0;	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
	vkg.numPasses = 0;
	vkg.begun = false;
	// Code Modification - Vulkan Renderer Dynamic Resolution Fix: created on first use
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		vkg.spansUsed[i] = 0;
		vkg.spansLost[i] = false;
	}
	vkr.frameListSpan = -1;
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	vkr.gpuFrameMs = 0.0f;
	vkr.renderScale = 1.0f;
}

void VK_Graph_Shutdown( void ) {
	for ( int i = 0; i < VK_MAX_PASSES; i++ ) {
		for ( int j = 0; j < VK_MAX_FRAMES; j++ ) {
			vkg.passes[i].lists[j] = nullptr;
		}
	}
	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
	for ( int i = 0; i < VK_MAX_FRAMES; i++ ) {
		for ( int j = 0; j < VK_MAX_TIMED_SPANS; j++ ) {
			vkg.spanTimers[i][j] = nullptr;
		}
		vkg.spansUsed[i] = 0;
		vkg.spansLost[i] = false;
	}
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	vkg.numPasses = 0;
	vkg.begun = false;
}

/*
================================================================================================

	Building

================================================================================================
*/

void VK_Graph_Begin( void ) {
	vkg.numPasses = 0;
	vkg.begun = true;
}

int VK_Graph_AddPass( const char *name, vkQueue_t queue, vkPassFunc_t func, void *data ) {
	if ( !vkg.begun || vkg.numPasses >= VK_MAX_PASSES ) {
		common->Warning( "Vulkan: frame graph pass '%s' dropped", name );
		return -1;
	}
	vkGraphPass_t &pass = vkg.passes[vkg.numPasses];
	pass.name = name;
	pass.queue = queue;
	pass.func = func;
	pass.data = data;
	for ( int i = 0; i < 4; i++ ) {
		pass.waitFor[i] = -1;
	}
	pass.submitted = 0;
	pass.countAsync = false;	// Code Modification - Async BLAS Builds
	pass.timer = -1;	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
	return vkg.numPasses++;
}

// Code Modification - Async BLAS Builds
void VK_Graph_CountAsync( int pass ) {
	if ( pass >= 0 && pass < vkg.numPasses ) {
		vkg.passes[pass].countAsync = true;
	}
}
// End of Code Modification - Async BLAS Builds

void VK_Graph_DependsOn( int pass, int mustFinish ) {
	if ( pass < 0 || mustFinish < 0 || pass >= vkg.numPasses || mustFinish >= pass ) {
		return;		// unknown, or not earlier: submission order can't satisfy it
	}
	if ( vkg.passes[pass].queue == vkg.passes[mustFinish].queue ) {
		return;		// same queue: already ordered
	}
	for ( int i = 0; i < 4; i++ ) {
		if ( vkg.passes[pass].waitFor[i] == mustFinish ) {
			return;
		}
		if ( vkg.passes[pass].waitFor[i] < 0 ) {
			vkg.passes[pass].waitFor[i] = mustFinish;
			return;
		}
	}
	common->Warning( "Vulkan: frame graph pass '%s' waits for too many passes", vkg.passes[pass].name );
}

/*
================================================================================================

	Execution

================================================================================================
*/

static nvrhi::CommandQueue VK_NvrhiQueue( vkQueue_t queue ) {
	if ( queue == VKQ_ASYNC && vkr.asyncCompute ) {
		return nvrhi::CommandQueue::Compute;
	}
	return nvrhi::CommandQueue::Graphics;
}

// the command list of a pass for the current frame slot, created on first use
static nvrhi::ICommandList *VK_PassList( vkGraphPass_t &pass ) {
	nvrhi::CommandListHandle &list = pass.lists[vkr.frameIndex];
	nvrhi::CommandQueue queue = VK_NvrhiQueue( pass.queue );
	if ( list && list->getDesc().queueType != queue ) {
		list = nullptr;		// r_vkAsyncCompute changed with vid_restart; never mid frame
	}
	if ( !list ) {
		nvrhi::CommandListParameters params;
		params.setQueueType( queue );
		list = vkr.device->createCommandList( params );
	}
	return list;
}

// job: records the passes [begin, end)
static void VK_RecordPassesJob( void *data, int begin, int end ) {
	nvrhi::ICommandList **lists = (nvrhi::ICommandList **)data;
	for ( int i = begin; i < end; i++ ) {
		vkGraphPass_t &pass = vkg.passes[i];
		nvrhi::ICommandList *cmd = lists[i];
		cmd->open();
		VK_Graph_BeginSpan( cmd, pass.timer );	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
		cmd->beginMarker( pass.name );
		VK_Checkpoint( cmd, pass.name );	// Code Modification - Crash Reports
		pass.func( cmd, pass.data );
		cmd->endMarker();
		VK_Graph_EndSpan( cmd, pass.timer );	// Code Modification - Vulkan Renderer Dynamic Resolution Fix
		cmd->close();
	}
}

void VK_Graph_Execute( void ) {
	if ( !vkg.begun ) {
		return;
	}
	vkg.begun = false;
	if ( vkg.numPasses == 0 ) {
		return;
	}

	idStepWatch steps;
	// command lists are created on the main thread (device calls), recording may be spread over workers
	nvrhi::ICommandList *lists[VK_MAX_PASSES];
	// Code Modification - Async BLAS Builds: from the pass it waits for up to the first graphics pass that waits for async work
	int besideFirst = VK_MAX_PASSES, besideLast = -1;
	for ( int i = 0; i < vkg.numPasses; i++ ) {
		const vkGraphPass_t &pass = vkg.passes[i];
		if ( pass.countAsync && VK_NvrhiQueue( pass.queue ) == nvrhi::CommandQueue::Compute ) {
			besideFirst = 0;
			for ( int w = 0; w < 4; w++ ) {
				besideFirst = Max( besideFirst, pass.waitFor[w] + 1 );
			}
			besideLast = vkg.numPasses - 1;
		}
	}
	for ( int i = besideFirst; i <= besideLast; i++ ) {
		if ( VK_NvrhiQueue( vkg.passes[i].queue ) != nvrhi::CommandQueue::Graphics ) {
			continue;
		}
		for ( int w = 0; w < 4; w++ ) {
			const int dep = vkg.passes[i].waitFor[w];
			if ( dep >= 0 && VK_NvrhiQueue( vkg.passes[dep].queue ) == nvrhi::CommandQueue::Compute ) {
				besideLast = i - 1;
			}
		}
	}
	// End of Code Modification - Async BLAS Builds
	for ( int i = 0; i < vkg.numPasses; i++ ) {
		lists[i] = VK_PassList( vkg.passes[i] );
		// Code Modification - Vulkan Renderer Dynamic Resolution Fix: the graphics queue's passes count toward
		// the frame's GPU time; async compute overlaps them and doesn't
		// Code Modification - Benchmark: while passes are being measured, async compute gets a time too, outside the sum
		vkg.passes[i].timer = VK_NvrhiQueue( vkg.passes[i].queue ) == nvrhi::CommandQueue::Graphics ? VK_Graph_TakeSpan( vkg.passes[i].name )
			: VK_Graph_TakeDetailSpan( vkg.passes[i].name );
		// Code Modification - Async BLAS Builds
		if ( vkg.passes[i].countAsync && vkg.passes[i].timer < 0 ) {
			vkg.passes[i].timer = VK_Graph_TakeSpan( vkg.passes[i].name );
		}
		if ( vkg.passes[i].timer >= 0 && besideLast >= 0 ) {
			const int span = vkg.passes[i].timer;
			if ( VK_NvrhiQueue( vkg.passes[i].queue ) == nvrhi::CommandQueue::Graphics ) {
				vkg.spanBeside[vkr.frameIndex][span] = i >= besideFirst && i <= besideLast ? 2 : 0;
			} else if ( vkg.passes[i].countAsync ) {
				vkg.spanDetail[vkr.frameIndex][span] = true;
				vkg.spanBeside[vkr.frameIndex][span] = 1;
			}
		}
		// End of Code Modification - Async BLAS Builds
		// End of Code Modification - Benchmark
		// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	}
	if ( r_vkParallelRecording.GetBool() && jobSystem && jobSystem->IsMultithreaded() && vkg.numPasses > 1 ) {
		jobSystem->ParallelFor( "vkRecordPasses", VK_RecordPassesJob, lists, vkg.numPasses, 1 );
	} else {
		VK_RecordPassesJob( lists, 0, vkg.numPasses );
	}

	steps.Step( RENDERSTEP_RECORD );
	// everything the frame list recorded so far (2D, uploads) runs first
	VK_FlushFrameList();

	// submit in order; consecutive passes on one queue go in one batch, a batch ends in front of a pass
	// that has to wait for the other queue
	nvrhi::ICommandList *batch[VK_MAX_PASSES];
	int batchCount = 0;
	nvrhi::CommandQueue batchQueue = nvrhi::CommandQueue::Graphics;
	int batchFirst = 0;
	uint64_t lastAsync = 0;

	for ( int i = 0; i <= vkg.numPasses; i++ ) {
		bool flush = ( i == vkg.numPasses );
		if ( !flush && batchCount > 0 ) {
			vkGraphPass_t &pass = vkg.passes[i];
			if ( VK_NvrhiQueue( pass.queue ) != batchQueue ) {
				flush = true;
			}
			// Code Modification - Async BLAS Builds: a batch signals when all of it is done. The scene upload alone lets the async
			// queue start while the graphics queue goes on with the visibility buffer and the materials.
			for ( int j = i; j < vkg.numPasses && !flush; j++ ) {
				if ( vkg.passes[j].countAsync && VK_NvrhiQueue( vkg.passes[j].queue ) != batchQueue ) {
					for ( int w = 0; w < 4; w++ ) {
						flush = flush || vkg.passes[j].waitFor[w] == i - 1;
					}
				}
			}
			// End of Code Modification - Async BLAS Builds
			// a pass that waits for the other queue starts a new batch, the wait goes in front of it
			for ( int w = 0; w < 4 && !flush; w++ ) {
				int dep = pass.waitFor[w];
				if ( dep >= 0 && VK_NvrhiQueue( vkg.passes[dep].queue ) != batchQueue ) {
					flush = true;
				}
			}
		}
		if ( flush && batchCount > 0 ) {
			uint64_t instance = vkr.device->executeCommandLists( batch, batchCount, batchQueue );
			for ( int j = batchFirst; j < i; j++ ) {
				vkg.passes[j].submitted = instance;
			}
			if ( batchQueue == nvrhi::CommandQueue::Compute ) {
				lastAsync = instance;
			}
			batchCount = 0;
		}
		if ( i == vkg.numPasses ) {
			break;
		}

		vkGraphPass_t &pass = vkg.passes[i];
		nvrhi::CommandQueue queue = VK_NvrhiQueue( pass.queue );
		if ( batchCount == 0 ) {
			batchQueue = queue;
			batchFirst = i;
			// cross queue waits go in front of the batch
			for ( int w = 0; w < 4; w++ ) {
				int dep = pass.waitFor[w];
				if ( dep < 0 ) {
					continue;
				}
				nvrhi::CommandQueue depQueue = VK_NvrhiQueue( vkg.passes[dep].queue );
				if ( depQueue != queue && vkg.passes[dep].submitted ) {
					vkr.device->queueWaitForCommandList( queue, depQueue, vkg.passes[dep].submitted );
				}
			}
		}
		batch[batchCount++] = lists[i];
	}

	// the frame's later graphics work (2D on top, present) and the end of frame event must not overtake
	// async work of this graph
	if ( lastAsync ) {
		vkr.device->queueWaitForCommandList( nvrhi::CommandQueue::Graphics, nvrhi::CommandQueue::Compute, lastAsync );
	}
	steps.Step( RENDERSTEP_SUBMIT );

	if ( r_vkShowGraph.GetBool() ) {
		common->Printf( "frame graph: %d passes, async compute %s, render scale %.2f, GPU frame %.2f ms\n",
			vkg.numPasses, vkr.asyncCompute ? "on" : "off", vkr.renderScale, vkr.gpuFrameMs );
		for ( int i = 0; i < vkg.numPasses; i++ ) {
			const vkGraphPass_t &pass = vkg.passes[i];
			common->Printf( "  %2d %-8s %s", i, pass.queue == VKQ_ASYNC ? "async" : "graphics", pass.name );
			for ( int w = 0; w < 4; w++ ) {
				if ( pass.waitFor[w] >= 0 ) {
					common->Printf( " (waits for %d)", pass.waitFor[w] );
				}
			}
			common->Printf( "\n" );
		}
		r_vkShowGraph.SetBool( false );
	}
}

/*
================================================================================================

	Dynamic resolution

	The GPU time of a frame is the sum of timed spans around the work it submits to the graphics queue
	(see VK_Graph_TakeSpan), read when its frame slot comes around again (the frame is finished by then,
	so this never stalls). The scale follows the average of the last frames: GPU time grows about with
	the pixel count, so the per axis scale changes by the square root of target / measured. Raising the
	scale is damped so the resolution doesn't oscillate.

================================================================================================
*/

// Code Modification - Vulkan Renderer Dynamic Resolution Fix ///////////////////////////////////////////
// A frame's GPU time is the sum of timed spans around each piece of work it submits to the graphics queue
// (every submission of the frame list and every graphics pass of every view), not one span from its first
// to its last command: the GPU idles between submissions while the CPU runs the game and records the next
// view, and with vsync the frames are spread out, so one span measured CPU time and waits (3-48 ms at a few
// ms of work) and kept the scale at its minimum.

// a timer for a span of the current frame (main thread only), -1 when they ran out
int VK_Graph_TakeSpan( const char *name ) {
	const int slot = vkr.frameIndex;
	if ( vkg.spansUsed[slot] >= VK_MAX_TIMED_SPANS ) {
		vkg.spansLost[slot] = true;
		return -1;
	}
	nvrhi::TimerQueryHandle &timer = vkg.spanTimers[slot][vkg.spansUsed[slot]];
	if ( !timer ) {
		timer = vkr.device->createTimerQuery();
		if ( !timer ) {
			vkg.spansLost[slot] = true;
			return -1;
		}
	}
	vkg.spanNames[slot][vkg.spansUsed[slot]] = name;	// Code Modification - Vulkan Renderer Pass Times
	vkg.spanDetail[slot][vkg.spansUsed[slot]] = false;	// Code Modification - Benchmark
	vkg.spanBeside[slot][vkg.spansUsed[slot]] = 0;	// Code Modification - Async BLAS Builds
	return vkg.spansUsed[slot]++;
}

// Code Modification - Benchmark: a time that isn't added to the frame's total, because it is a part of another
// span (glass or particles in the frame list) or overlaps the graphics queue (async compute). Only taken while
// somebody looks at the pass times: each one splits the frame list's rendering in two.
int VK_Graph_TakeDetailSpan( const char *name ) {
	if ( r_vkPassTimes.GetInteger() <= 0 && !R_Stats_Collecting() ) {
		return -1;
	}
	const int slot = vkr.frameIndex;
	if ( vkg.spansUsed[slot] >= VK_MAX_TIMED_SPANS - 32 ) {
		return -1;		// leave room for the spans dynamic resolution needs
	}
	const int span = VK_Graph_TakeSpan( name );
	if ( span >= 0 ) {
		vkg.spanDetail[slot][span] = true;
	}
	return span;
}
// End of Code Modification - Benchmark

void VK_Graph_BeginSpan( nvrhi::ICommandList *cmd, int span ) {
	if ( span >= 0 ) {
		cmd->beginTimerQuery( vkg.spanTimers[vkr.frameIndex][span] );
	}
}

void VK_Graph_EndSpan( nvrhi::ICommandList *cmd, int span ) {
	if ( span >= 0 ) {
		cmd->endTimerQuery( vkg.spanTimers[vkr.frameIndex][span] );
	}
}
// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix ///////////////////////////////////

// Code Modification - Benchmark ///////////////////////////////////////////////////////////////////////
// The numbers of a capture. The back end (render thread) adds to them and the benchmark reads them on the main
// thread, hence the lock; it is only taken while a capture runs.
typedef struct {
	double		total;
	float		worst;
	bool		counted;
} vkPassSum_t;

static struct {
	std::mutex									lock;
	bool										collecting;
	int											skipFrames;		// recorded before the capture started
	int											frames;
	double										gpuMs;
	double										gpuWholeMs;
	float										gpuWorstMs;
	std::unordered_map<std::string, vkPassSum_t> passes;
	double										frontEndMs;
	int											frontEndFrames;
	double										backEndMs;
	int											backEndFrames;
	double										clusters;
	double										instances;
	int											statFrames;
	double										copiedBytes;
	int											copiedFrames;
	int											renderWidth, renderHeight;
} vkStats;

static bool vkHoldResolution;

void R_Stats_HoldResolution( bool hold ) {
	vkHoldResolution = hold;
}

// Code Modification - Lumen GI: r_vkGIAuto keeps still then too
bool VK_Graph_ResolutionHeld( void ) {
	return vkHoldResolution;
}
// End of Code Modification - Lumen GI

bool R_Stats_View( idVec3 &origin, idMat3 &axis ) {
	if ( !tr.primaryWorld ) {
		return false;
	}
	origin = tr.primaryRenderView.vieworg;
	axis = tr.primaryRenderView.viewaxis;
	return true;
}

bool R_Stats_Collecting( void ) {
	return vkStats.collecting;
}

void R_Stats_Begin( void ) {
	std::lock_guard<std::mutex> guard( vkStats.lock );
	vkStats.skipFrames = VK_MAX_FRAMES + 1;
	vkStats.frames = 0;
	vkStats.gpuMs = 0.0;
	vkStats.gpuWholeMs = 0.0;
	vkStats.gpuWorstMs = 0.0f;
	vkStats.passes.clear();
	vkStats.frontEndMs = 0.0;
	vkStats.frontEndFrames = 0;
	vkStats.backEndMs = 0.0;
	vkStats.backEndFrames = 0;
	vkStats.clusters = 0.0;
	vkStats.instances = 0.0;
	vkStats.statFrames = 0;
	vkStats.copiedBytes = 0.0;
	vkStats.copiedFrames = 0;
	vkStats.renderWidth = 0;
	vkStats.renderHeight = 0;
	vkStats.collecting = true;
}

int R_Stats_Frames( void ) {
	std::lock_guard<std::mutex> guard( vkStats.lock );
	return vkStats.frames;
}

void R_Stats_AddFrontEnd( double ms ) {
	if ( !vkStats.collecting ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkStats.lock );
	vkStats.frontEndMs += ms;
	vkStats.frontEndFrames++;
}

void R_Stats_AddBackEnd( double ms ) {
	if ( !vkStats.collecting ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkStats.lock );
	vkStats.backEndMs += ms;
	vkStats.backEndFrames++;
}

void VK_Graph_AddSceneStats( int clusters, int instances ) {
	if ( !vkStats.collecting ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkStats.lock );
	vkStats.clusters += clusters;
	vkStats.instances += instances;
	vkStats.statFrames++;
}

void VK_Graph_AddCopiedBytes( uint64_t bytes ) {
	if ( !vkStats.collecting ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkStats.lock );
	vkStats.copiedBytes += (double)bytes;
	vkStats.copiedFrames++;
}

static void VK_Stats_AddFrame( int slot, int used, const float *spanMs, float ms, float wholeMs ) {
	if ( !vkStats.collecting ) {
		return;
	}
	std::lock_guard<std::mutex> guard( vkStats.lock );
	if ( vkStats.skipFrames > 0 ) {
		vkStats.skipFrames--;
		return;
	}
	// a pass can run more than once in a frame (mirrors, several submissions of the frame list)
	std::unordered_map<std::string, vkPassSum_t> frame;
	for ( int i = 0; i < used; i++ ) {
		vkPassSum_t &p = frame[vkg.spanNames[slot][i] ? vkg.spanNames[slot][i] : "?"];
		p.total += spanMs[i];
		p.counted = !vkg.spanDetail[slot][i];
	}
	for ( const auto &p : frame ) {
		vkPassSum_t &sum = vkStats.passes[p.first];
		sum.total += p.second.total;
		sum.worst = Max( sum.worst, (float)p.second.total );
		sum.counted = p.second.counted;
	}
	vkStats.frames++;
	vkStats.gpuMs += ms;
	vkStats.gpuWholeMs += wholeMs;
	vkStats.gpuWorstMs = Max( vkStats.gpuWorstMs, ms );
	VK_Graph_RenderSize( vkr.width, vkr.height, &vkStats.renderWidth, &vkStats.renderHeight );
}

void R_Stats_End( renderStats_t &stats, idList<renderPassTime_t> &passes ) {
	std::lock_guard<std::mutex> guard( vkStats.lock );
	vkStats.collecting = false;
	memset( &stats, 0, sizeof( stats ) );
	passes.Clear();
	idStr::Copynz( stats.gpuName, vkr.deviceName, sizeof( stats.gpuName ) );
	idStr::Copynz( stats.driver, vkr.driverVersion, sizeof( stats.driver ) );
	stats.frames = vkStats.frames;
	const double frames = Max( 1, vkStats.frames );
	stats.gpuMs = (float)( vkStats.gpuMs / frames );
	stats.gpuWholeMs = (float)( vkStats.gpuWholeMs / frames );
	stats.gpuWorstMs = vkStats.gpuWorstMs;
	stats.frontEndMs = (float)( vkStats.frontEndMs / Max( 1, vkStats.backEndFrames ) );	// several views can make one frame
	stats.backEndMs = (float)( vkStats.backEndMs / Max( 1, vkStats.backEndFrames ) );
	stats.clusters = (int)( vkStats.clusters / Max( 1, vkStats.statFrames ) );
	stats.visibleInstances = (int)( vkStats.instances / Max( 1, vkStats.statFrames ) );
	stats.copiedMB = (float)( vkStats.copiedBytes / Max( 1, vkStats.copiedFrames ) / ( 1024.0 * 1024.0 ) );
	stats.renderWidth = vkStats.renderWidth;
	stats.renderHeight = vkStats.renderHeight;
	stats.outputWidth = vkr.width;
	stats.outputHeight = vkr.height;
	R_Stats_VideoMemory( &stats.memoryUsedMB, &stats.memoryBudgetMB, &stats.memoryCardMB );
	for ( const auto &p : vkStats.passes ) {
		renderPassTime_t t;
		idStr::Copynz( t.name, p.first.c_str(), sizeof( t.name ) );
		t.avgMs = (float)( p.second.total / frames );
		t.worstMs = p.second.worst;
		t.counted = p.second.counted;
		int at = 0;
		while ( at < passes.Num() && passes[at].avgMs >= t.avgMs ) {
			at++;
		}
		passes.Insert( t, at );
	}
}
// End of Code Modification - Benchmark ////////////////////////////////////////////////////////////////

// Code Modification - Volumetric Gas: what the gas passes took, for their own limit (r_vkGasBudgetMs)
static float vkGasPassMs;

float VK_Graph_GasMs( void ) {
	return vkGasPassMs;
}
// End of Code Modification - Volumetric Gas

// Code Modification - GPU Blood Fluid: the same for r_vkBloodFluidMs
static float vkFluidPassMs;

float VK_Graph_FluidMs( void ) {
	return vkFluidPassMs;
}
// End of Code Modification - GPU Blood Fluid

static float VK_DynResTargetMs( void ) {
	float target = r_vkDynResTargetMs.GetFloat();
	if ( target <= 0.0f ) {
		int hz = r_displayRefresh.GetInteger();
		target = 1000.0f / ( hz > 0 ? hz : 60 );
	}
	return target;
}

void VK_Graph_FrameSlotReused( int frameIndex ) {
	// Code Modification - Vulkan Renderer Dynamic Resolution Fix: the sum of the frame's timed spans
	const int used = vkg.spansUsed[frameIndex];
	const bool lost = vkg.spansLost[frameIndex];
	vkg.spansUsed[frameIndex] = 0;
	vkg.spansLost[frameIndex] = false;
	if ( used == 0 ) {
		return;
	}
	float ms = 0.0f;
	bool complete = !lost;
	float asyncMs = 0.0f, besideMs = 0.0f;	// Code Modification - Async BLAS Builds
	float spanMs[VK_MAX_TIMED_SPANS];	// Code Modification - Vulkan Renderer Pass Times
	// From the start of the frame's first pass to the end of its last one. What this is longer than the sum, the
	// graphics queue waited for async compute, or the card worked for another program. Ticks wrap around, hence
	// the differences to the first one
	bool anyTicks = false;
	uint32_t firstTick = 0, longestTicks = 0;
	int32_t startTick = 0, endTick = 0;
	float msPerTick = 0.0f;
	for ( int i = 0; i < used; i++ ) {
		nvrhi::ITimerQuery *timer = vkg.spanTimers[frameIndex][i];
		spanMs[i] = 0.0f;
		if ( vkr.device->pollTimerQuery( timer ) ) {
			spanMs[i] = vkr.device->getTimerQueryTime( timer ) * 1000.0f;
			uint32_t begin, end;
			nvrhi::vulkan::getTimerQueryTicks( timer, begin, end );
			if ( !anyTicks ) {
				anyTicks = true;
				firstTick = begin;
			}
			startTick = Min( startTick, (int32_t)( begin - firstTick ) );
			endTick = Max( endTick, (int32_t)( end - firstTick ) );
			if ( end - begin > longestTicks ) {
				longestTicks = end - begin;	// the most exact one to get the length of a tick from
				msPerTick = spanMs[i] / (float)longestTicks;
			}
			// Code Modification - Async BLAS Builds
			asyncMs += vkg.spanBeside[frameIndex][i] == 1 ? spanMs[i] : 0.0f;
			besideMs += vkg.spanBeside[frameIndex][i] == 2 ? spanMs[i] : 0.0f;
			// End of Code Modification - Async BLAS Builds
			// Code Modification - Benchmark: details are part of another span or of another queue
			if ( !vkg.spanDetail[frameIndex][i] ) {
				ms += spanMs[i];
			}
		} else if ( !vkg.spanDetail[frameIndex][i] ) {
			// End of Code Modification - Benchmark
			complete = false;	// lost (device lost, or never submitted)
		}
		vkr.device->resetTimerQuery( timer );
	}
	ms += Max( asyncMs - besideMs, 0.0f );	// Code Modification - Async BLAS Builds: what the graphics queue had to wait
	if ( !complete || ms <= 0.0f || ms > 1000.0f ) {
		return;		// not a whole frame, or a hitch (level load): not a sample
	}
	VK_Stats_AddFrame( frameIndex, used, spanMs, ms, ( (float)endTick - (float)startTick ) * msPerTick );	// Code Modification - Benchmark
	// Code Modification - Volumetric Gas
	vkGasPassMs = 0.0f;
	for ( int i = 0; i < used; i++ ) {
		if ( vkg.spanNames[frameIndex][i] && !idStr::Cmpn( vkg.spanNames[frameIndex][i], "gas", 3 ) ) {
			vkGasPassMs += spanMs[i];
		}
	}
	// End of Code Modification - Volumetric Gas
	// Code Modification - GPU Blood Fluid
	vkFluidPassMs = 0.0f;
	for ( int i = 0; i < used; i++ ) {
		if ( vkg.spanNames[frameIndex][i] && !idStr::Cmpn( vkg.spanNames[frameIndex][i], "blood", 5 ) ) {
			vkFluidPassMs += spanMs[i];
		}
	}
	// End of Code Modification - GPU Blood Fluid
	// Code Modification - Vulkan Renderer Pass Times: the average per pass name (a pass of several views
	// adds up) over r_vkPassTimes frames, sorted by cost
	{
		static std::unordered_map<std::string, double> totals;
		static int frames = 0;
		static double frameTotal = 0.0;
		const int every = r_vkPassTimes.GetInteger();
		if ( every <= 0 ) {
			totals.clear();
			frames = 0;
			frameTotal = 0.0;
		} else {
			for ( int i = 0; i < used; i++ ) {
				// Code Modification - Benchmark: details are marked, they don't add up to the total
				std::string spanName = vkg.spanNames[frameIndex][i] ? vkg.spanNames[frameIndex][i] : "?";
				if ( vkg.spanDetail[frameIndex][i] ) {
					spanName = "(" + spanName + ")";
				}
				totals[spanName] += spanMs[i];
				// End of Code Modification - Benchmark
			}
			frameTotal += ms;
			if ( ++frames >= every ) {
				std::vector<std::pair<double, std::string>> sorted;
				for ( const auto &t : totals ) {
					sorted.push_back( std::make_pair( t.second / frames, t.first ) );
				}
				std::sort( sorted.begin(), sorted.end(), []( const std::pair<double, std::string> &a, const std::pair<double, std::string> &b ) {
					return a.first > b.first;
				} );
				common->Printf( "GPU pass times, average of %d frames: %.2f ms per frame, render %dx%d (scale %.2f)\n", frames,
					frameTotal / frames, idMath::FtoiFast( vkr.width * vkr.renderScale ), idMath::FtoiFast( vkr.height * vkr.renderScale ), vkr.renderScale );
				for ( const auto &p : sorted ) {
					if ( p.first >= 0.005 ) {
						common->Printf( "  %7.3f ms  %s\n", p.first, p.second.c_str() );
					}
				}
				totals.clear();
				frames = 0;
				frameTotal = 0.0;
			}
		}
	}
	// End of Code Modification - Vulkan Renderer Pass Times
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	vkr.gpuFrameMs = ms;

	// Code Modification - Vulkan Renderer Dynamic Resolution Fix: frames recorded before the last scale
	// change are not samples of the new scale
	if ( vkg.settleFrames > 0 ) {
		vkg.settleFrames--;
		return;
	}
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix
	vkg.history[vkg.historyNext] = ms;
	vkg.historyNext = ( vkg.historyNext + 1 ) % VK_DYNRES_HISTORY;
	if ( vkg.historyCount < VK_DYNRES_HISTORY ) {
		vkg.historyCount++;
	}

	float minScale = r_vkDynResMin.GetFloat();
	float maxScale = Max( minScale, r_vkDynResMax.GetFloat() );
	// Code Modification - FSR Upscaling: its setting is where the resolution starts, and it still looks right at half
	const float fsrScale = VK_Fsr_Scale();
	if ( fsrScale > 0.0f ) {
		minScale = 0.5f;
		maxScale = fsrScale;
	}
	// a new, lower limit counts at once
	vkr.renderScale = Min( vkr.renderScale, maxScale );
	// End of Code Modification - FSR Upscaling
	if ( !r_vkDynamicResolution.GetBool() || vkHoldResolution ) {	// Code Modification - Benchmark
		vkr.renderScale = maxScale;
		return;
	}
	if ( vkg.historyCount < VK_DYNRES_HISTORY ) {
		return;
	}
	// Code Modification - Vulkan Renderer Dynamic Resolution Fix ///////////////////////////////////////
	// The old controller reacted to an average that still held the frames before its last change, so it
	// overshot down, crept back up and kept pulsing between sharp and blurry. Now: after a change it waits
	// for a full history measured at the new scale, it only acts outside a dead band around the target
	// (above 100% down, below 80% up) and one change moves the scale by at most 10% down or 5% up.
	float avg = 0.0f;
	for ( int i = 0; i < VK_DYNRES_HISTORY; i++ ) {
		avg += vkg.history[i];
	}
	avg /= VK_DYNRES_HISTORY;

	float target = VK_DynResTargetMs();
	float wanted = vkr.renderScale;
	if ( avg > target ) {
		wanted = Max( vkr.renderScale * idMath::Sqrt( target / avg ), vkr.renderScale * 0.9f );
	} else if ( avg < target * 0.8f ) {
		wanted = Min( vkr.renderScale * idMath::Sqrt( target * 0.9f / avg ), vkr.renderScale * 1.05f );
	}
	// steps of 1/64 keep render target sizes (and the upscaler's history) from changing every frame
	wanted = idMath::ClampFloat( minScale, maxScale, idMath::Floor( wanted * 64.0f + 0.5f ) / 64.0f );
	if ( wanted != vkr.renderScale ) {
		vkr.renderScale = wanted;
		// frames already in flight were recorded at the old scale
		vkg.historyCount = 0;
		vkg.settleFrames = VK_MAX_FRAMES;
	}
	// End of Code Modification - Vulkan Renderer Dynamic Resolution Fix ///////////////////////////////////
}

void VK_Graph_RenderSize( int outputWidth, int outputHeight, int *width, int *height ) {
	float scale = vkr.renderScale > 0.0f ? vkr.renderScale : 1.0f;
	*width = Max( 1, (int)( outputWidth * scale + 0.5f ) );
	*height = Max( 1, (int)( outputHeight * scale + 0.5f ) );
}

// End of Code Modification - Vulkan Renderer /////////////////////////////////////////////////////////
