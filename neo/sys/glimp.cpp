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

#include "sys/sys_sdl.h"

#if SDL_VERSION_ATLEAST(3, 0, 0)
  // backwards-compat with SDL2
  #define SDL_WINDOW_ALLOW_HIGHDPI SDL_WINDOW_HIGH_PIXEL_DENSITY
  typedef SDL_WindowFlags My_SDL_WindowFlags;
#else // SDL1.2 or SDL2
  // for compat with SDL3 - unfortunately SDL2 also has a SDL_WindowFlags type, but it's an enum
  typedef Uint32 My_SDL_WindowFlags;
#endif

#include "sys/platform.h"
#include "framework/Licensee.h"

#include "renderer/tr_local.h"

#include "sys/sys_imgui.h"

// Code Modification - Vulkan Renderer: the window is created for the Vulkan renderer, without a GL
// context (renderer/Vulkan/vk_public.h).
#include "renderer/Vulkan/vk_public.h"
#if SDL_VERSION_ATLEAST(3, 0, 0)
  #include <SDL3/SDL_vulkan.h>
#else
  #include <SDL_vulkan.h>
#endif
// true while the window was created for the Vulkan renderer
static bool vkWindow = false;
// End of Code Modification - Vulkan Renderer


// Code Modification - Vulkan Renderer Stage 12: the Vulkan renderer needs SDL2 or SDL3
#if ! SDL_VERSION_ATLEAST(2, 0, 0)
  #error "the Vulkan renderer needs SDL2 or SDL3"
#endif
static SDL_Window *window = NULL;
// End of Code Modification - Vulkan Renderer Stage 12

#if SDL_VERSION_ATLEAST(3, 0, 0)

extern idCVar in_grabKeyboard;

static void SetSDLIcon()
{
	#include "doom_icon.h" // contains the struct d3_icon

	SDL_Surface* icon = SDL_CreateSurfaceFrom(d3_icon.width, d3_icon.height,
	                                          SDL_PIXELFORMAT_RGBA32, (void*)d3_icon.pixel_data,
	                                          d3_icon.bytes_per_pixel*d3_icon.width);

	SDL_SetWindowIcon(window, icon);
	SDL_DestroySurface(icon);
}

#else // SDL2 and SDL1.2

static void SetSDLIcon()
{
	Uint32 rmask, gmask, bmask, amask;

	// ok, the following is pretty stupid.. SDL_CreateRGBSurfaceFrom() pretends to use a void* for the data,
	// but it's really treated as endian-specific Uint32* ...
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
	rmask = 0xff000000;
	gmask = 0x00ff0000;
	bmask = 0x0000ff00;
	amask = 0x000000ff;
#else
	rmask = 0x000000ff;
	gmask = 0x0000ff00;
	bmask = 0x00ff0000;
	amask = 0xff000000;
#endif

	#include "doom_icon.h" // contains the struct d3_icon

	SDL_Surface* icon = SDL_CreateRGBSurfaceFrom((void*)d3_icon.pixel_data, d3_icon.width, d3_icon.height,
			d3_icon.bytes_per_pixel*8, d3_icon.bytes_per_pixel*d3_icon.width,
			rmask, gmask, bmask, amask);

#if SDL_VERSION_ATLEAST(2, 0, 0)
	SDL_SetWindowIcon(window, icon);
#else
	SDL_WM_SetIcon(icon, NULL);
#endif

	SDL_FreeSurface(icon);
}
#endif // SDL2 and SDL1.2

/*
===================
GLimp_Init
===================
*/
// Code Modification - Vulkan Renderer Stage 12: the OpenGL renderer was removed, so the window is always
// created for Vulkan (SDL2 or SDL3) and has no GL context. A system that can't run the Vulkan renderer
// (no driver, or a GPU without hardware ray tracing / mesh shaders) can't start the game.
bool GLimp_Init(glimpParms_t parms) {
	common->Printf("Initializing the Vulkan window\n");

	assert(SDL_WasInit(SDL_INIT_VIDEO));

	vkWindow = true;
	My_SDL_WindowFlags flags = (My_SDL_WindowFlags)VK_SDLWindowFlag();

	if (parms.fullScreen == 1)
	{
#if SDL_VERSION_ATLEAST(3, 0, 0)
		// in SDL3 windows with SDL_WINDOW_FULLSCREEN set are fullscreen-desktop by default
		// and for exclusive fullscreen SDL_SetWindowFullscreenMode() must be called
		// after creating the window, so only set the flag if we want fullscreen-desktop mode
		if(parms.fullScreen && parms.fullScreenDesktop) {
			flags |= SDL_WINDOW_FULLSCREEN;
		}
#else // SDL2
		flags |= parms.fullScreenDesktop ? SDL_WINDOW_FULLSCREEN_DESKTOP : SDL_WINDOW_FULLSCREEN;
#endif
	}

	r_windowResizable.ClearModified();
	flags |= SDL_WINDOW_ALLOW_HIGHDPI;

	if ( r_windowResizable.GetBool() ) {
		flags |= SDL_WINDOW_RESIZABLE;
	}

	// the renderer resolves MSAA itself (temporal anti-aliasing), the swapchain is never multisampled
	parms.multiSamples = 0;
	r_multiSamples.SetInteger( 0 );

	{
		if ( parms.fullScreen && parms.fullScreenDesktop ) {
			common->Printf( "Will create a pseudo-fullscreen window at the current desktop resolution\n" );
		} else {
			const char* windowMode = parms.fullScreen ? "fullscreen-" : "";
			common->Printf("Will create a %swindow with resolution %dx%d (r_mode = %d)\n",
						   windowMode, parms.width, parms.height, r_mode.GetInteger());
		}

		Uint32 selectedDisplay = 0;
	#if SDL_VERSION_ATLEAST(2, 0, 4)
		// try to put the window on the display the mousecursor currently is on
		{
		#if SDL_VERSION_ATLEAST(3, 0, 0)
			float x, y;
			int numDisplays = 0;
			SDL_DisplayID* displayIDs = SDL_GetDisplays(&numDisplays);
		#else // SDL2
			int numDisplays = SDL_GetNumVideoDisplays();
			int x, y;
		#endif

			SDL_GetGlobalMouseState(&x, &y);

			common->Printf("SDL detected %d displays: \n", numDisplays);
			bool found = false;
			for ( int j=0; j<numDisplays; ++j ) {
				SDL_Rect rect;
		#if SDL_VERSION_ATLEAST(3, 0, 0)
				SDL_DisplayID displayId_x = displayIDs[j];
				int numModes = 0;
				SDL_DisplayMode** modes = SDL_GetFullscreenDisplayModes(displayId_x, &numModes);
				common->Printf( " Display %d (ID %u) has the following modes:\n", j, displayId_x );
				for ( int dmIdx=0; dmIdx < numModes; ++dmIdx ) {
					SDL_DisplayMode* mode = modes[dmIdx];
					common->Printf( " - %d x %d @ %g Hz, density %g \n", mode->w, mode->h, mode->refresh_rate, mode->pixel_density );
				}
				SDL_free( modes );
				if ( SDL_GetDisplayBounds(displayId_x, &rect) ) {
					common->Printf("  Currently: %dx%d at (%d, %d) to (%d, %d)\n", rect.w, rect.h,
					               rect.x, rect.y, rect.x+rect.w, rect.y+rect.h);
		#else // SDL2
				int displayId_x = j;
				if (SDL_GetDisplayBounds(displayId_x, &rect) == 0) {
					common->Printf(" %d: %dx%d at (%d, %d) to (%d, %d)\n", j, rect.w, rect.h,
					               rect.x, rect.y, rect.x+rect.w, rect.y+rect.h);
		#endif
					if ( !found && x >= rect.x && x < rect.x + rect.w
						&& y >= rect.y && y < rect.y + rect.h )
					{
						selectedDisplay = j;
						found = true;
					}
				}
			}
		#if SDL_VERSION_ATLEAST(3, 0, 0)
			if(displayIDs != NULL) {
				SDL_DisplayID displayID = displayIDs[selectedDisplay];
				common->Printf("Will use display %u (%u) because mouse cursor is at (%g, %g).\n",
				               selectedDisplay, displayID, x, y);
				selectedDisplay = displayID;
				SDL_free(displayIDs);
			}
		#else // SDL2
			common->Printf("Will use display %u because mouse cursor is at (%d, %d).\n",
			               selectedDisplay, x, y);
		#endif
		}
	#endif // SDL_VERSION_ATLEAST(2, 0, 4)

	#if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_PropertiesID props = SDL_CreateProperties();
		SDL_SetStringProperty(props, SDL_PROP_WINDOW_CREATE_TITLE_STRING, ENGINE_VERSION);
		SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_UNDEFINED_DISPLAY(selectedDisplay));
		SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_UNDEFINED_DISPLAY(selectedDisplay));
		SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, parms.width);
		SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, parms.height);
		SDL_SetNumberProperty(props, SDL_PROP_WINDOW_CREATE_FLAGS_NUMBER, flags);

		// Code Modification - Vulkan Renderer Stage 12: r_fillWindowAlphaChan (the GL Wayland alpha channel
		// workaround) went with the GL back end; the Vulkan swapchain is created opaque

		window = SDL_CreateWindowWithProperties(props);
		SDL_DestroyProperties(props);
		if (window == NULL) {
			common->Warning( "Couldn't create the window: %s", SDL_GetError() );
			return false;
		}

		// handle exclusive fullscreen mode (windowed mode and fullscreen
		//  desktop were set when creating the window)
		// TODO: just call GLimp_SetScreenParms() ?
		if (parms.fullScreen && !parms.fullScreenDesktop) {
			SDL_DisplayID displayID = SDL_GetDisplayForWindow( window );
			SDL_DisplayMode mode = {};
			if ( SDL_GetClosestFullscreenDisplayMode(displayID, parms.width, parms.height,
			                                         parms.displayHz, true, &mode) )
			{
				if ( ! SDL_SetWindowFullscreenMode(window, &mode) ) {
					common->Warning("Can't set window fullscreen mode: %s\n", SDL_GetError());
					SDL_DestroyWindow(window);
					window = NULL;
					return false; // trying other color depth etc is unlikely to help with this issue
				}

				if ( ! SDL_SetWindowFullscreen(window, true) ) {
					common->Warning("Can't switch window to fullscreen mode: %s\n", SDL_GetError());
					SDL_DestroyWindow(window);
					window = NULL;
					return false; // trying other color depth etc is unlikely to help with this issue
				}
			} else {
				common->Warning("Can't get display mode: %s\n", SDL_GetError());
				SDL_DestroyWindow(window);
				window = NULL;
				return false; // trying other color depth etc is unlikely to help with this issue
			}
		}

		if ( ! SDL_SyncWindow(window) ) {
			common->Warning("SDL_SyncWindow() failed: %s\n", SDL_GetError());
			SDL_DestroyWindow(window);
			window = NULL;
			return false; // trying other color depth etc is unlikely to help with this issue
		}

	#else // SDL2
		window = SDL_CreateWindow(ENGINE_VERSION,
									SDL_WINDOWPOS_UNDEFINED_DISPLAY(selectedDisplay),
									SDL_WINDOWPOS_UNDEFINED_DISPLAY(selectedDisplay),
									parms.width, parms.height, flags);

		if (!window) {
			common->Warning( "Couldn't create the window: %s", SDL_GetError() );
			return false;
		}

		/* Check if we're really in the requested display mode. There is
		   (or was) an SDL bug were SDL switched into the wrong mode
		   without giving an error code. See the bug report for details:
		   https://bugzilla.libsdl.org/show_bug.cgi?id=4700 */
		if ((flags & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP)) == SDL_WINDOW_FULLSCREEN)
		{
			SDL_DisplayMode real_mode;
			if (SDL_GetWindowDisplayMode(window, &real_mode) != 0)
			{
				SDL_DestroyWindow(window);
				window = NULL;
				common->Warning("Can't get display mode: %s\n", SDL_GetError());
				return false; // trying other color depth etc is unlikely to help with this issue
			}
			if ((real_mode.w != parms.width) || (real_mode.h != parms.height))
			{
				common->Warning("Current display mode isn't requested display mode\n");
				common->Warning("Likely SDL bug #4700, trying to work around it..\n");
				int dIdx = SDL_GetWindowDisplayIndex(window);
				if(dIdx != selectedDisplay) {
					common->Warning("Window's display index is %d, but we wanted %d!\n", dIdx, selectedDisplay);
				}

				/* Mkay, try to hack around that. */
				SDL_DisplayMode wanted_mode = {};

				wanted_mode.w = parms.width;
				wanted_mode.h = parms.height;

				if (SDL_SetWindowDisplayMode(window, &wanted_mode) != 0)
				{
					SDL_DestroyWindow(window);
					window = NULL;

					common->Warning("Can't force resolution to %ix%i: %s\n", parms.width, parms.height, SDL_GetError());

					return false; // trying other color depth etc is unlikely to help with this issue
				}

				/* The SDL doku says, that SDL_SetWindowSize() shouldn't be
				   used on fullscreen windows. But at least in my test with
				   SDL 2.0.9 the subsequent SDL_GetWindowDisplayMode() fails
				   if I don't call it. */
				SDL_SetWindowSize(window, wanted_mode.w, wanted_mode.h);

				if (SDL_GetWindowDisplayMode(window, &real_mode) != 0)
				{
					SDL_DestroyWindow(window);
					window = NULL;

					common->Warning("Can't get display mode: %s\n", SDL_GetError());

					return false; // trying other color depth etc is unlikely to help with this issue
				}

				if ((real_mode.w != parms.width) || (real_mode.h != parms.height))
				{
					SDL_DestroyWindow(window);
					window = NULL;

					common->Warning("Still in wrong display mode: %ix%i instead of %ix%i\n",
					                real_mode.w, real_mode.h, parms.width, parms.height);

					return false; // trying other color depth etc is unlikely to help with this issue
				}
				common->Warning("Now we have the requested resolution (%d x %d)\n", parms.width, parms.height);
			}
		}
	#endif // SDL2


		if ( !VK_Init( window ) ) {
			SDL_DestroyWindow( window );
			window = NULL;
			common->FatalError( "The Vulkan renderer can't run on this system. It needs a Vulkan 1.3 driver and a GPU "
				"with hardware ray tracing and mesh shaders (NVIDIA RTX 20 series, AMD RX 6000 series, Intel Arc or newer)." );
			return false;
		}

		GLimp_SetSwapInterval( r_swapInterval.GetInteger() );
		r_swapInterval.ClearModified();

		// for HighDPI, window size and drawable size can differ
		GLimp_UpdateWindowSize();

		SetSDLIcon(); // for SDL2  this must be done after creating the window

		// TODO: also check for fullscreen-desktop?
		glConfig.isFullscreen = (SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN) != 0;
		const char* fsStr = glConfig.isFullscreen ? "fullscreen " : "";
		if ( (int)glConfig.winWidth != glConfig.vidWidth ) {
			common->Printf( "Got a HighDPI %swindow with physical resolution %d x %d and virtual resolution %g x %g\n",
							fsStr, glConfig.vidWidth, glConfig.vidHeight, glConfig.winWidth, glConfig.winHeight );
		} else {
			common->Printf( "Got a %swindow with resolution %g x %g\n", fsStr, glConfig.winWidth, glConfig.winHeight );
		}

		// the swapchain images have no alpha, depth or stencil; the renderer keeps its own targets
		glConfig.colorBits = 24;
		glConfig.alphabits = 8;
		glConfig.depthBits = 24;
		glConfig.stencilBits = 8;
		glConfig.displayFrequency = 0;
		glConfig.shouldFillWindowAlpha = false;
		glConfig.isWayland = idStr::Icmp( SDL_GetCurrentVideoDriver(), "wayland" ) == 0;
		glConfig.haveDebugContext = false;
	}

	D3::ImGuiHooks::Init(window, NULL);

	return true;
}
// End of Code Modification - Vulkan Renderer Stage 12

/*
===================
GLimp_SetScreenParms
===================
*/
bool GLimp_SetScreenParms(glimpParms_t parms) {
#if SDL_VERSION_ATLEAST(2, 0, 0)
	glimpParms_t curState = GLimp_GetCurState();

	if( parms.multiSamples != -1 && parms.multiSamples != curState.multiSamples ) {
		// if MSAA settings have changed, we really need a vid_restart
		return false;
	}

	bool wantFullscreenDesktop = parms.fullScreen && parms.fullScreenDesktop;

	// TODO: parms.displayHz ?

	if ( curState.fullScreenDesktop && wantFullscreenDesktop ) {
		return true; // nothing to do (resolution is not configurable in that mode)
	}

	if ( !parms.fullScreen ) { // we want windowed mode
		if ( curState.fullScreen &&
	#if SDL_VERSION_ATLEAST(3, 0, 0)
			SDL_SetWindowFullscreen( window, 0 ) == false
	#else
			SDL_SetWindowFullscreen( window, 0 ) != 0
	#endif
		) {
			common->Warning( "GLimp_SetScreenParms(): Couldn't switch to windowed mode, SDL error: %s\n", SDL_GetError() );
			return false;
		}
		SDL_RestoreWindow( window ); // make sure we're not maximized, then setting the size wouldn't work
		SDL_SetWindowSize( window, parms.width, parms.height );
  #if SDL_VERSION_ATLEAST(3, 0, 0)
		SDL_SyncWindow( window );
  #endif
	} else { // we want some kind of fullscreen mode

		// it's probably safest to first switch to windowed mode
		if ( curState.fullScreen ) {
			SDL_SetWindowFullscreen( window, 0 );
		}

	#if SDL_VERSION_ATLEAST(3, 0, 0)
		if ( wantFullscreenDesktop ) {
			SDL_SetWindowFullscreenMode( window, NULL ); // setting it to NULL enables fullscreen desktop mode
			SDL_SetWindowFullscreen( window, true );
			// TODO: check return values

			if ( ! SDL_SyncWindow( window ) ) {
				common->Warning( "SDL_SyncWindow() failed: %s\n", SDL_GetError() );
				//TODO: probably not SDL_DestroyWindow( window );
				//window = NULL;
				return false;
			}
		} else { // want real fullscreen
			SDL_DisplayID displayID = SDL_GetDisplayForWindow( window );
			SDL_DisplayMode mode = {};
			if ( SDL_GetClosestFullscreenDisplayMode( displayID, parms.width, parms.height,
			                                         parms.displayHz, true, &mode ) )
			{
				if ( ! SDL_SetWindowFullscreenMode( window, &mode ) ) {
					common->Warning( "Can't set window fullscreen mode: %s\n", SDL_GetError() );
					//TODO: probably not SDL_DestroyWindow( window );
					//window = NULL;
					return false;
				}

				if ( ! SDL_SetWindowFullscreen( window, true ) ) {
					common->Warning( "Can't switch window to fullscreen mode: %s\n", SDL_GetError() );
					//TODO: probably not SDL_DestroyWindow( window );
					//window = NULL;
					return false;
				}

				if ( ! SDL_SyncWindow( window ) ) {
					common->Warning( "SDL_SyncWindow() failed: %s\n", SDL_GetError() );
					//TODO: probably not SDL_DestroyWindow( window );
					//window = NULL;
					return false;
				}

			} else {
				if ( parms.displayHz != 0 ) {
					common->Warning( "Can't get display mode for %d x %d @ %dHz: %s\n", parms.width,
					                 parms.height, parms.displayHz, SDL_GetError() );
				} else {
					common->Warning( "Can't get display mode for %d x %d: %s\n", parms.width,
					                 parms.height, SDL_GetError() );
				}
				//TODO: probably not SDL_DestroyWindow( window );
				//window = NULL;
				return false;
			}
		}

	#else // SDL2
		if ( wantFullscreenDesktop ) {
			if ( SDL_SetWindowFullscreen( window, SDL_WINDOW_FULLSCREEN_DESKTOP ) != 0 ) {
				common->Warning( "GLimp_SetScreenParms(): Couldn't switch to fullscreen desktop mode, SDL error: %s\n", SDL_GetError() );
				return false;
			}
		} else { // want real fullscreen
			SDL_DisplayMode wanted_mode = {};

			wanted_mode.w = parms.width;
			wanted_mode.h = parms.height;

			// TODO: refresh rate? parms.displayHz should probably try to get most similar mode before trying to set it?

			if ( SDL_SetWindowDisplayMode( window, &wanted_mode ) != 0 )
			{
				common->Warning("GLimp_SetScreenParms(): Can't set fullscreen resolution to %ix%i: %s\n", wanted_mode.w, wanted_mode.h, SDL_GetError());
				return false;
			}

			SDL_SetWindowFullscreen( window, SDL_WINDOW_FULLSCREEN );

			/* The SDL doku says, that SDL_SetWindowSize() shouldn't be
			   used on fullscreen windows. But at least in my test with
			   SDL 2.0.9 the subsequent SDL_GetWindowDisplayMode() fails
			   if I don't call it. */
			SDL_SetWindowSize( window, wanted_mode.w, wanted_mode.h );

			SDL_DisplayMode real_mode = {};
			if ( SDL_GetWindowDisplayMode( window, &real_mode ) != 0 )
			{
				common->Warning( "GLimp_SetScreenParms(): Can't get display mode: %s\n", SDL_GetError() );
				return false; // trying other color depth etc is unlikely to help with this issue
			}

			if ( (real_mode.w != wanted_mode.w) || (real_mode.h != wanted_mode.h) )
			{
				common->Warning( "GLimp_SetScreenParms(): Still in wrong display mode: %ix%i instead of %ix%i\n",
				                 real_mode.w, real_mode.h, wanted_mode.w, wanted_mode.h );

				return false;
			}
		}
	#endif // SDL2
	}

	glConfig.isFullscreen = (SDL_GetWindowFlags( window ) & SDL_WINDOW_FULLSCREEN) != 0;

	return true;

#else // SDL1.2 - I don't feel like implementing this for old SDL, just do a full vid_restart, like before
	return false;
#endif
}

float GLimp_GetDisplayRefresh()
{
	if ( window == NULL ) {
		return -1.0f; // TODO: or 0? this is special though and ideally shouldn't happen
	}
#if SDL_VERSION_ATLEAST(3, 0, 0)
	My_SDL_WindowFlags winFlags = SDL_GetWindowFlags( window );
	bool isFullscreen = (winFlags & SDL_WINDOW_FULLSCREEN) != 0;
	if ( isFullscreen ) {
		const SDL_DisplayMode* fullscreenMode = SDL_GetWindowFullscreenMode( window );
		if (fullscreenMode != NULL) {
			return fullscreenMode->refresh_rate;
		}
	}
	// if we get here, it's windowed mode or fullscreen desktop
	int curdisplay = SDL_GetDisplayForWindow( window );
	if ( curdisplay == 0 ) {
		common->Warning( "GLimp_GetDisplayRefresh(): Can't get display for window, falling back to primary display: %s\n", SDL_GetError() );
		/* There are some obscure setups were SDL is
		   unable to get the current display,one X11
		   server with several screen is one of these,
		   so add a fallback to the first display. */
		curdisplay = SDL_GetPrimaryDisplay();
	}
	const SDL_DisplayMode *mode = SDL_GetCurrentDisplayMode( curdisplay );
	if ( mode == NULL ) {
		common->Warning( "GLimp_GetDisplayRefresh(): Can't get display mode for window: %s\n", SDL_GetError() );
		return 0.0f;
	}
	return mode->refresh_rate;
#elif SDL_VERSION_ATLEAST(2, 0, 0)
	My_SDL_WindowFlags winFlags = SDL_GetWindowFlags( window );
	bool isFullScreen = (winFlags & SDL_WINDOW_FULLSCREEN) != 0;
	bool isFullScreenDesktop = (winFlags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
	if ( isFullScreen && !isFullScreenDesktop ) { // I think SDL_GetWindowDisplayMode() is only for "real" fullscreen?
		SDL_DisplayMode real_mode = {};
		if ( SDL_GetWindowDisplayMode( window, &real_mode ) == 0 ) {
			return real_mode.refresh_rate;
		} else {
			common->Warning( "GLimp_GetDisplayRefresh(): Can't get display mode: %s\n", SDL_GetError() );
		}
	}
	// if we get here, it's windowed mode or fullscreen desktop
	SDL_DisplayMode real_mode = {};
	int displayIndex = SDL_GetWindowDisplayIndex( window );
	if ( displayIndex < 0 ) {
		common->Warning( "GLimp_GetDisplayRefresh(): Can't get display index for window, falling back to first one: %s\n", SDL_GetError() );
		displayIndex = 0;
	}
	if ( SDL_GetDesktopDisplayMode(displayIndex, &real_mode) == 0 ) {
		return real_mode.refresh_rate;
	}
#endif
	// NOTE: SDL1.2 doesn't support querying (nor setting) this, as far as I can tell
	return 0.0f;
}

// sets a glimpParms_t based on the current true state (according to SDL)
// Note: here, ret.fullScreenDesktop is only true if currently in fullscreen desktop mode
//       (and ret.fullScreen is true as well)
glimpParms_t GLimp_GetCurState()
{
	glimpParms_t ret = {};

#if SDL_VERSION_ATLEAST(2, 0, 0)
	My_SDL_WindowFlags winFlags = SDL_GetWindowFlags( window );
	ret.fullScreen = (winFlags & SDL_WINDOW_FULLSCREEN) != 0;
	int curMultiSamples = 0;	// Code Modification - Vulkan Renderer Stage 12: the swapchain is never multisampled

  #if SDL_VERSION_ATLEAST(3, 0, 0)
	if (ret.fullScreen) {
		const SDL_DisplayMode* fullscreenMode = SDL_GetWindowFullscreenMode( window );
		if (fullscreenMode != NULL) {
			ret.width = fullscreenMode->w;
			ret.height = fullscreenMode->h;
			ret.displayHz = roundf(fullscreenMode->refresh_rate);
		} else {
			// SDL_WINDOW_FULLSCREEN is set, but SDL_GetWindowFullscreenMode() returns NULL
			// => fullscreen desktop mode
			ret.fullScreenDesktop = true;
		}
	}
  #else // SDL2
	ret.fullScreenDesktop = (winFlags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN_DESKTOP;
	if ( ret.fullScreen && !ret.fullScreenDesktop ) { // I think SDL_GetWindowDisplayMode() is only for "real" fullscreen?
		SDL_DisplayMode real_mode = {};
		if ( SDL_GetWindowDisplayMode( window, &real_mode ) == 0 ) {
			ret.width = real_mode.w;
			ret.height = real_mode.h;
			ret.displayHz = real_mode.refresh_rate;
		} else {
			common->Warning( "GLimp_GetCurState(): Can't get display mode: %s\n", SDL_GetError() );
		}
	}
  #endif

	ret.multiSamples = curMultiSamples;

	if ( ret.width == 0 && ret.height == 0 ) { // windowed mode, fullscreen-desktop mode or SDL_GetWindowDisplayMode() failed
		SDL_GetWindowSize( window, &ret.width, &ret.height );
	}

	if ( ret.displayHz == 0 ) {
		ret.displayHz = roundf(GLimp_GetDisplayRefresh());
	}

	assert( ret.width == glConfig.winWidth && ret.height == glConfig.winHeight );
	assert( ret.fullScreen == glConfig.isFullscreen );

#else
	assert( 0 && "Don't use GLimp_GetCurState() with SDL1.2 !" );
#endif

	return ret;
}

/*
===================
GLimp_Shutdown
===================
*/
void GLimp_Shutdown() {

	D3::ImGuiHooks::Shutdown();

	common->Printf("Shutting down the Vulkan window\n");

	// Code Modification - Vulkan Renderer Stage 12: the device and swapchain go before their window
	VK_Shutdown();
	vkWindow = false;

	if (window) {
		SDL_DestroyWindow(window);
		window = NULL;
	}
	// End of Code Modification - Vulkan Renderer Stage 12
}

/*
===================
GLimp_SwapBuffers
===================
*/
void GLimp_SwapBuffers() {
	// Code Modification - Vulkan Renderer Stage 12: the renderer presents in RC_SWAP_BUFFERS itself
	D3P_NAMED_FRAMEMARK("Render Frame");
	// End of Code Modification - Vulkan Renderer Stage 12
}

/*
=================
GLimp_SetGamma
=================
*/
void GLimp_SetGamma(unsigned short red[256], unsigned short green[256], unsigned short blue[256]) {
	// Code Modification - Vulkan Renderer Stage 12: gamma and brightness are applied when presenting,
	// the hardware gamma ramp is never changed
	// End of Code Modification - Vulkan Renderer Stage 12
}

/*
=================
GLimp_ResetGamma
=================
*/
void GLimp_ResetGamma() {
}


/*
=================
GLimp_ActivateContext
=================
*/
void GLimp_ActivateContext() {
	common->DPrintf("TODO: GLimp_ActivateContext\n");
}

/*
=================
GLimp_DeactivateContext
=================
*/
void GLimp_DeactivateContext() {
	common->DPrintf("TODO: GLimp_DeactivateContext\n");
}

/*
===================
GLimp_ExtensionPointer
===================
*/
GLExtension_t GLimp_ExtensionPointer(const char *name) {
	// Code Modification - Vulkan Renderer Stage 12: there is no GL context and no GL entry point
	return NULL;
	// End of Code Modification - Vulkan Renderer Stage 12
}

void GLimp_GrabInput(int flags) {
	if (!window) {
		common->Warning("GLimp_GrabInput called without window");
		return;
	}
#if SDL_VERSION_ATLEAST(3, 0, 0)
	if (flags & GRAB_HIDECURSOR) {
		SDL_HideCursor();
	} else {
		SDL_ShowCursor();
	}
	SDL_SetWindowRelativeMouseMode( window, (flags & GRAB_RELATIVEMOUSE) != 0 );
	if (flags & GRAB_GRABMOUSE) {
		SDL_SetWindowMouseGrab( window, true );
		SDL_SetWindowKeyboardGrab( window, in_grabKeyboard.GetBool() );
	} else {
		SDL_SetWindowMouseGrab( window, false );
		SDL_SetWindowKeyboardGrab( window, false );
	}
	if (flags & GRAB_ENABLETEXTINPUT) {
		SDL_StartTextInput( window );
	} else {
		SDL_StopTextInput( window );
	}
#elif SDL_VERSION_ATLEAST(2, 0, 0)
	SDL_ShowCursor( (flags & GRAB_HIDECURSOR) ? SDL_DISABLE : SDL_ENABLE );
	SDL_SetRelativeMouseMode( (flags & GRAB_RELATIVEMOUSE) ? SDL_TRUE : SDL_FALSE );
	SDL_SetWindowGrab( window, (flags & GRAB_GRABMOUSE) ? SDL_TRUE : SDL_FALSE );
	if (flags & GRAB_ENABLETEXTINPUT) {
		SDL_StartTextInput();
	} else {
		SDL_StopTextInput();
	}
#else
	SDL_ShowCursor( (flags & GRAB_HIDECURSOR) ? SDL_DISABLE : SDL_ENABLE );
	// ignore GRAB_GRABMOUSE, SDL1.2 doesn't support grabbing without relative mode
	// so only grab if we want relative mode
	SDL_WM_GrabInput( (flags & GRAB_RELATIVEMOUSE) ? SDL_GRAB_ON : SDL_GRAB_OFF );
#endif
}

static int cur_swapInterval = 0;
bool GLimp_SetSwapInterval( int swapInterval )
{
	// Code Modification - Vulkan Renderer Stage 12: the swapchain's present mode follows r_swapInterval
	VK_SetSwapInterval( swapInterval );
	cur_swapInterval = swapInterval;
	return true;
	// End of Code Modification - Vulkan Renderer Stage 12
}

int GLimp_GetSwapInterval()
{
	return cur_swapInterval;
}

bool GLimp_SetWindowResizable( bool enableResizable )
{
#if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_SetWindowResizable( window, enableResizable );
	return true;
#elif SDL_VERSION_ATLEAST(2, 0, 5)
	SDL_SetWindowResizable( window, (SDL_bool)enableResizable );
	return true;
#else
	common->Warning( "dhewm3 must be built with SDL 2.0.5 or newer to change resizability of existing windows!" );
	return false;
#endif
}

void GLimp_UpdateWindowSize()
{
#if SDL_VERSION_ATLEAST(2, 0, 0)
	My_SDL_WindowFlags winFlags = SDL_GetWindowFlags( window );

  #if SDL_VERSION_ATLEAST(3, 0, 0)
	SDL_GetWindowSizeInPixels( window, &glConfig.vidWidth, &glConfig.vidHeight );

	const SDL_DisplayMode* fullscreenMode = SDL_GetWindowFullscreenMode( window );
	if ( (winFlags & SDL_WINDOW_FULLSCREEN) != 0 && fullscreenMode != NULL) {
		glConfig.winWidth = fullscreenMode->w;
		glConfig.winHeight = fullscreenMode->h;
	}
  #else // SDL2
	SDL_Vulkan_GetDrawableSize( window, &glConfig.vidWidth, &glConfig.vidHeight );	// Code Modification - Vulkan Renderer Stage 12: no GL drawable
	if ( (winFlags & SDL_WINDOW_FULLSCREEN_DESKTOP) == SDL_WINDOW_FULLSCREEN ) {
		// real fullscreen mode => must use SDL_GetWindowDisplayMode()
		// TODO: well, theoretically SDL_GetWindowSize() should work for fullscreen mode as well,
		//       but not in all SDL versions, I think?
		//  And in fact it seems like with "real" fullscreen windows on XWayland SDL_GetWindowSize()
		//  returns the correct values and SDL_GetWindowDisplayMode() doesn't, when the fullscreen
		//  resolution is lower than the desktop resolution.. it's kind of messy.
		SDL_DisplayMode dm = {};
		if ( SDL_GetWindowDisplayMode( window, &dm ) == 0 ) {
			glConfig.winWidth = dm.w;
			glConfig.winHeight = dm.h;
			int ww=0, wh=0;
			SDL_GetWindowSize( window, &ww, &wh );
		} else {
			common->Warning( "GLimp_UpdateWindowSize(): SDL_GetWindowDisplayMode() failed: %s\n", SDL_GetError() );
		}
	}
  #endif // SDL2
	  else {
		int ww=0, wh=0;
		SDL_GetWindowSize( window, &ww, &wh );
		glConfig.winWidth = ww;
		glConfig.winHeight = wh;
	}
#endif
}
