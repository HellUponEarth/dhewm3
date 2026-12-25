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

// Code Modification - Texture Streaming: Whole file is new.
//
// Texture streaming for images loaded from the image cache (imagecache/*.dds, Image_load.cpp). The
// remaster mod's upscaled textures need about 12 GB of video memory when every level is resident; most of
// that is the largest level of textures that are never seen close enough to need it.
//
//  - Level load: a cached image is loaded with its levels from image_streamMinSize down only (one read at
//    the end of its cache file), so loads read and upload a fraction of the data.
//  - MIP feedback: the material pass (deferred texturing, vk_stream.cpp) samples one pixel in 64 per frame,
//    rotating, and writes per bindless texture the largest texture size any of its samples wanted (the
//    size at which one texel covers one pixel, from the sample's UV gradients). It reaches this file a
//    frame or two later.
//  - Residency: each streamed image gets a target level from that feedback (held for image_streamHoldFrames,
//    because a texture is only sampled in some frames). Reads of the levels it lacks go to the streaming I/O
//    thread, largest gap first; finished reads are uploaded here as a new texture with more levels (the old
//    one stays until the frames that use it finished). The total stays under image_streamLimitMB: images not
//    drawn for image_streamKeepFrames frames go back to their small levels first, then the least wanted.
//  - By default (image_streamMode 2) only cards where the textures are likely not to fit start small. Others
//    load everything as before and give levels back only when video memory runs out, which is what keeps a
//    full card from moving textures over PCI Express in the middle of a frame.
//  - Missing data is never an error: until its levels arrive an image draws with the ones it has (blurrier).
//    Images that are drawn but get no feedback (drawn by the forward pass, GUIs, translucent surfaces) stream
//    to full size, with the lowest priority.
//
// Everything here runs on the main thread while the back end is idle (BeginFrame, image loads, purges).
// Cost: one atomic per sampled texture in 1 of 64 pixels in the material pass (GPU), a pass over the
// streamed images once a frame (CPU, a few microseconds per thousand images), and the reads and uploads of
// the levels that are needed, at most image_streamUploadMB per frame.

#include <climits>

#include "sys/platform.h"
#include "framework/Common.h"
#include "framework/CVarSystem.h"
#include "framework/CmdSystem.h"
#include "framework/FileSystem.h"
#include "framework/File.h"
#include "framework/MemorySystem.h"
#include "framework/StreamingIO.h"
#include "renderer/tr_local.h"
#include "renderer/Image.h"
#include "renderer/RenderStats.h"
#include "renderer/Vulkan/vk_public.h"

// a new name: configs have the old image_streaming 0 archived
idCVar image_streamMode( "image_streamMode", "2", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"texture streaming: 0 = every level is loaded and stays (original). 1 = images from the image cache load their "
	"small levels and stream the larger ones in as they are seen up close. 2 = like 1 on graphics cards with less than "
	"image_streamSmallCardMB; other cards load everything and only give levels back when video memory runs out. "
	"Takes effect for images loaded after the change (vid_restart or a level load).", 0, 2 );
idCVar image_streamSmallCardMB( "image_streamSmallCardMB", "9000", CVAR_RENDERER | CVAR_INTEGER,
	"texture streaming: graphics memory below which image_streamMode 2 starts images small" );
idCVar image_streamMinSize( "image_streamMinSize", "256", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"texture streaming: levels at or below this size (pixels, larger side) are always resident", 16, 4096 );
idCVar image_streamLimitMB( "image_streamLimitMB", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"texture streaming: video memory for streamed images (megabytes); their small levels always stay. 0 = what the "
	"graphics card has left after everything else, less image_streamReserveMB" );
idCVar image_streamReserveMB( "image_streamReserveMB", "512", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"texture streaming: video memory kept free when image_streamLimitMB is 0", 0, 8192 );
idCVar image_streamUploadMB( "image_streamUploadMB", "48", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"texture streaming: megabytes of levels read and uploaded per frame at most", 1, 4096 );
idCVar image_streamBias( "image_streamBias", "0", CVAR_RENDERER | CVAR_ARCHIVE | CVAR_INTEGER,
	"texture streaming: levels sharper (positive) or blurrier (negative) than the MIP feedback asks for", -4, 4 );
idCVar image_streamHoldFrames( "image_streamHoldFrames", "120", CVAR_RENDERER | CVAR_INTEGER,
	"texture streaming: frames a feedback request is kept (the feedback samples each pixel once in 64 frames)", 8, 10000 );
idCVar image_streamKeepFrames( "image_streamKeepFrames", "600", CVAR_RENDERER | CVAR_INTEGER,
	"texture streaming: frames without being drawn after which an image may go back to its small levels", 1, 100000 );
idCVar image_showStreaming( "image_showStreaming", "0", CVAR_RENDERER | CVAR_BOOL,
	"prints once a second how many images are streamed, their resident megabytes and the reads in flight" );

struct imageStream_t {
	idImage *	image;
	idStr		cacheFile;
	int			width, height;		// level 0
	int			levels;
	int			blockBytes;
	int			internalFormat;
	int			sizeLog2;			// log2 of the larger side of level 0, rounded up
	int			floorLevel;			// R_ImageStreaming_FloorLevel(): always resident
	int			residentLevel;		// largest resident level
	int			residentBytes;

	int			wantLevel;			// from the feedback, held; -1 = no feedback yet
	int			wantFrame;			// tr.frameCount of the request that set wantLevel
	int			lastFeedbackFrame;	// -1 = never
	int			ignoreFeedbackUntil;// after a new texture: the feedback in flight names the old bindless slot
	bool		failed;				// a read failed: stays at what it has

	int			request;			// StreamIO handle, 0 = none
	int			requestLevel;
	byte *		requestBuffer;
	int			requestBytes;

	int			order;				// sort key, scratch
};

static struct {
	bool					initialized;
	idList<imageStream_t *>	images;
	long long				residentBytes;	// of all streamed images
	long long				inflightBytes;	// read buffers
	uint64_t				feedbackSequence;
	int						lastReport;
	long long				budget;			// bytes, see UpdateBudget()
	int						budgetTime;
	bool					tight;			// the budget was reached: levels follow the feedback from here on

	// statistics since the last report
	int						upgrades, downgrades;
	double					uploadedMB;
} streaming;

/*
================================================================================================

	Level sizes

================================================================================================
*/

static int LevelBytes( const imageStream_t &s, int level ) {
	const int w = Max( s.width >> level, 1 ), h = Max( s.height >> level, 1 );
	return ( ( w + 3 ) / 4 ) * ( ( h + 3 ) / 4 ) * s.blockBytes;
}

// bytes of the levels from level down to 1x1, which is what a texture starting at level holds
static int BytesFrom( const imageStream_t &s, int level ) {
	int bytes = 0;
	for ( int l = level; l < s.levels; l++ ) {
		bytes += LevelBytes( s, l );
	}
	return bytes;
}

// file offset of a level: magic, header, then the levels largest first
static int FileOffset( const imageStream_t &s, int level ) {
	int offset = 4 + (int)sizeof( ddsFileHeader_t );
	for ( int l = 0; l < level; l++ ) {
		offset += LevelBytes( s, l );
	}
	return offset;
}

static int CeilLog2( int v ) {
	int l = 0;
	while ( ( 1 << l ) < v ) {
		l++;
	}
	return l;
}

int R_ImageStreaming_FloorLevel( int w, int h, int levels ) {
	const int minSize = Max( 1, image_streamMinSize.GetInteger() );
	int level = 0;
	while ( level < levels - 1 && Max( w >> level, h >> level ) > minSize ) {
		level++;
	}
	return level;
}

// true when images start with their small levels
bool R_ImageStreaming_StartSmall( void ) {
	const int mode = image_streamMode.GetInteger();
	if ( mode != 2 ) {
		return mode == 1;
	}
	static int card;	// asked for every image of a level: one call is enough
	if ( !card ) {
		int used, budget;
		R_Stats_VideoMemory( &used, &budget, &card );
	}
	return card > 0 && card < image_streamSmallCardMB.GetInteger();
}

bool R_ImageStreaming_Wanted( const idImage *image ) {
	// images that must stay sharp (GUIs, "nopicmip" and highquality materials) are never streamed
	return image_streamMode.GetInteger() != 0 && image->allowDownSize && !image->generatorFunction && image->cubeFiles == CF_2D
		&& VK_IsActive();
}

/*
================================================================================================

	Uploads

================================================================================================
*/

void R_ImageStreaming_UploadLevels( idImage *image, const byte *blocks, int w, int h, int firstLevel, int levels,
									int blockBytes, int internalFormat ) {
	// Bind() counts as drawing the image; residency decisions read frameUsed
	const int frameUsed = image->frameUsed;
	image->Bind();
	int lw = Max( w >> firstLevel, 1 ), lh = Max( h >> firstLevel, 1 );
	for ( int level = firstLevel; level < levels; level++ ) {
		const int size = ( ( lw + 3 ) / 4 ) * ( ( lh + 3 ) / 4 ) * blockBytes;
		// level firstLevel becomes level 0 of a smaller texture: shaders sample normalized coordinates, so a
		// texture with fewer levels is the same image at a lower resolution
		qglCompressedTexImage2DARB( GL_TEXTURE_2D, level - firstLevel, internalFormat, lw, lh, 0, size, blocks );
		blocks += size;
		lw = Max( lw >> 1, 1 );
		lh = Max( lh >> 1, 1 );
	}
	image->SetImageFilterAndRepeat();
	image->frameUsed = frameUsed;
}

/*
================================================================================================

	Registration

================================================================================================
*/

static void CancelRequest( imageStream_t &s ) {
	if ( s.request ) {
		StreamIO_Release( s.request );	// waits for a read in progress, closes the file
		s.request = 0;
	}
	if ( s.requestBuffer ) {
		Mem_FreeTagged( s.requestBuffer );
		streaming.inflightBytes -= s.requestBytes;
		s.requestBuffer = NULL;
		s.requestBytes = 0;
	}
}

void R_ImageStreaming_Register( idImage *image, const char *cacheFile, int w, int h, int levels, int blockBytes,
								int internalFormat, int residentLevel ) {
	if ( image->stream ) {
		R_ImageStreaming_Forget( image );
	}
	imageStream_t *s = new imageStream_t;
	s->image = image;
	s->cacheFile = cacheFile;
	s->width = w;
	s->height = h;
	s->levels = levels;
	s->blockBytes = blockBytes;
	s->internalFormat = internalFormat;
	s->sizeLog2 = CeilLog2( Max( w, h ) );
	s->floorLevel = R_ImageStreaming_FloorLevel( w, h, levels );
	s->residentLevel = residentLevel;
	s->residentBytes = BytesFrom( *s, residentLevel );
	s->wantLevel = -1;
	s->wantFrame = 0;
	s->lastFeedbackFrame = -1;
	s->ignoreFeedbackUntil = 0;
	s->failed = false;
	s->request = 0;
	s->requestLevel = 0;
	s->requestBuffer = NULL;
	s->requestBytes = 0;
	s->order = 0;
	image->stream = s;
	streaming.images.Append( s );
	streaming.residentBytes += s->residentBytes;
	Mem_TagAdd( MEMTAG_GPU_TEXTURES, s->residentBytes );
}

void R_ImageStreaming_Forget( idImage *image ) {
	imageStream_t *s = image->stream;
	if ( !s ) {
		return;
	}
	CancelRequest( *s );
	streaming.residentBytes -= s->residentBytes;
	Mem_TagAdd( MEMTAG_GPU_TEXTURES, -s->residentBytes );
	streaming.images.Remove( s );
	image->stream = NULL;
	delete s;
}

/*
================================================================================================

	Feedback

================================================================================================
*/

static void ApplyFeedback( void ) {
	int count = 0;
	uint64_t sequence = 0;
	const uint32_t *wanted = VK_Stream_Feedback( &count, &sequence );
	if ( !wanted || sequence == streaming.feedbackSequence ) {
		return;
	}
	streaming.feedbackSequence = sequence;
	const int now = tr.frameCount;
	const int hold = image_streamHoldFrames.GetInteger();
	for ( int i = 0; i < streaming.images.Num(); i++ ) {
		imageStream_t &s = *streaming.images[i];
		if ( now < s.ignoreFeedbackUntil || s.image->texnum == idImage::TEXTURE_NOT_LOADED ) {
			continue;
		}
		const int slot = VK_GLEmu_TextureSlot( s.image->texnum );
		if ( slot < 0 || slot >= count || !wanted[slot] ) {
			continue;
		}
		// the feedback holds 1 + log2 of the texture size at which a texel covers a pixel
		const int wantLog2 = (int)wanted[slot] - 1;
		const int level = idMath::ClampInt( 0, s.floorLevel, s.sizeLog2 - wantLog2 - image_streamBias.GetInteger() );
		// a texture is only sampled in some frames: keep the sharpest recent request
		if ( s.wantLevel < 0 || level <= s.wantLevel || now - s.wantFrame > hold ) {
			s.wantLevel = level;
			s.wantFrame = now;
		}
		s.lastFeedbackFrame = now;
	}
}

/*
================================================================================================

	Residency

================================================================================================
*/

// frames since an image was drawn; one that was only loaded so far counts as unused for ever
static int UnusedFrames( const imageStream_t &s ) {
	return s.image->frameUsed <= 0 ? 1 << 20 : Min( backEnd.frameCount - s.image->frameUsed, 1 << 20 );
}

// true while the screen asks for an image
static bool OnScreen( const imageStream_t &s ) {
	return s.lastFeedbackFrame >= 0 && tr.frameCount - s.lastFeedbackFrame <= image_streamHoldFrames.GetInteger();
}

// the level an image should have resident, ignoring the budget
static int TargetLevel( const imageStream_t &s ) {
	if ( s.failed ) {
		return s.residentLevel;
	}
	if ( image_streamMode.GetInteger() == 0 ) {
		return 0;	// streaming turned off: everything goes back to full size
	}
	if ( !streaming.tight ) {
		return 0;	// everything fits
	}
	if ( UnusedFrames( s ) > image_streamKeepFrames.GetInteger() ) {
		return s.floorLevel;
	}
	const int hold = image_streamHoldFrames.GetInteger();
	if ( s.lastFeedbackFrame < 0 || tr.frameCount - s.lastFeedbackFrame > 2 * hold ) {
		// drawn, but not by the material pass (or too small to be sampled): full size, lowest priority
		return 0;
	}
	if ( tr.frameCount - s.wantFrame > 2 * hold ) {
		return s.floorLevel;
	}
	return s.wantLevel;
}

// starts the read of the levels from level down; false if the read can't start now
static bool StartRead( imageStream_t &s, int level, int priority ) {
	const int bytes = BytesFrom( s, level );
	byte *buffer = (byte *)Mem_AllocTagged( bytes, MEMTAG_STREAMING, 16 );
	if ( !buffer ) {
		return false;
	}
	idFile *f = fileSystem->OpenFileRead( s.cacheFile.c_str() );
	if ( !f ) {
		Mem_FreeTagged( buffer );
		s.failed = true;	// the cache file went away: keep what is resident
		return false;
	}
	const int handle = StreamIO_Read( f, FileOffset( s, level ), bytes, buffer, priority );
	if ( !handle ) {
		fileSystem->CloseFile( f );
		Mem_FreeTagged( buffer );
		return false;
	}
	s.request = handle;
	s.requestLevel = level;
	s.requestBuffer = buffer;
	s.requestBytes = bytes;
	streaming.inflightBytes += bytes;
	return true;
}

// uploads finished reads, at most uploadBudget bytes
static void FinishReads( long long &uploadBudget ) {
	for ( int i = 0; i < streaming.images.Num(); i++ ) {
		imageStream_t &s = *streaming.images[i];
		if ( !s.request ) {
			continue;
		}
		const streamIOStatus_t status = StreamIO_Status( s.request );
		if ( status == STREAMIO_QUEUED || status == STREAMIO_READING ) {
			continue;
		}
		if ( status != STREAMIO_DONE ) {
			common->Warning( "texture streaming: couldn't read %s", s.cacheFile.c_str() );
			s.failed = true;
			CancelRequest( s );
			continue;
		}
		if ( uploadBudget <= 0 ) {
			continue;	// next frame
		}
		uploadBudget -= s.requestBytes;
		R_ImageStreaming_UploadLevels( s.image, s.requestBuffer, s.width, s.height, s.requestLevel, s.levels,
			s.blockBytes, s.internalFormat );
		if ( s.requestLevel < s.residentLevel ) {
			streaming.upgrades++;
		} else {
			streaming.downgrades++;
		}
		streaming.uploadedMB += s.requestBytes / ( 1024.0 * 1024.0 );
		const int newBytes = BytesFrom( s, s.requestLevel );
		streaming.residentBytes += newBytes - s.residentBytes;
		Mem_TagAdd( MEMTAG_GPU_TEXTURES, newBytes - s.residentBytes );
		s.residentBytes = newBytes;
		s.residentLevel = s.requestLevel;
		// the new texture has a new bindless slot; feedback in flight still names the old one
		s.ignoreFeedbackUntil = tr.frameCount + 4;
		CancelRequest( s );
	}
}

/*
====================
UpdateBudget

Two times a second: the driver call is not free. Windows lowers what a game may use when other programs want
memory, so the limit follows it at once on the way down; on the way up only in steps, or a texture would be
dropped and read again over and over.
====================
*/
static void UpdateBudget( void ) {
	if ( image_streamLimitMB.GetInteger() > 0 ) {
		streaming.budget = (long long)image_streamLimitMB.GetInteger() * 1024 * 1024;
		return;
	}
	const int now = Sys_Milliseconds();
	if ( streaming.budget && now - streaming.budgetTime < 500 ) {
		return;
	}
	streaming.budgetTime = now;
	int used, allowed, card;
	const bool known = R_Stats_VideoMemory( &used, &allowed, &card );
	long long budget;
	if ( known ) {
		const long long others = (long long)used * 1024 * 1024 - streaming.residentBytes;
		budget = (long long)( allowed - image_streamReserveMB.GetInteger() ) * 1024 * 1024 - Max( others, 0LL );
	} else {
		budget = (long long)card * 1024 * 1024 / 2;		// no word from the driver: half of the card
	}
	budget = Max( budget, 256LL * 1024 * 1024 );
	if ( !streaming.budget || budget < streaming.budget || budget > streaming.budget + 256LL * 1024 * 1024 ) {
		streaming.budget = budget;
	}
}

static int SortByOrder( imageStream_t * const *a, imageStream_t * const *b ) {
	return ( *b )->order - ( *a )->order;
}

void R_ImageStreaming_Update( void ) {
	// the material passes write MIP feedback only while there is something to stream
	const bool enabled = image_streamMode.GetInteger() != 0;
	VK_Stream_Enable( streaming.initialized && streaming.images.Num() > 0 && enabled && streaming.tight );
	if ( !streaming.initialized || !streaming.images.Num() ) {
		return;
	}
	long long uploadBudget = (long long)image_streamUploadMB.GetInteger() * 1024 * 1024;
	FinishReads( uploadBudget );
	ApplyFeedback();

	UpdateBudget();
	const long long budget = enabled ? streaming.budget : LLONG_MAX / 4;
	if ( enabled && !streaming.tight ) {
		// a small card starts with the feedback; others when the textures don't fit any more
		streaming.tight = streaming.residentBytes > budget || R_ImageStreaming_StartSmall();
		if ( !streaming.tight ) {
			bool complete = true;
			for ( int i = 0; i < streaming.images.Num() && complete; i++ ) {
				complete = streaming.images[i]->residentLevel == 0 || streaming.images[i]->failed;
			}
			if ( complete ) {
				return;		// everything is there and fits
			}
		}
	}
	// reads in flight count as resident at their new size, so their memory is planned already
	long long planned = streaming.residentBytes;
	idList<imageStream_t *> upgrades, downgrades;
	for ( int i = 0; i < streaming.images.Num(); i++ ) {
		imageStream_t &s = *streaming.images[i];
		if ( s.request ) {
			planned += BytesFrom( s, s.requestLevel ) - s.residentBytes;
			continue;
		}
		const int target = TargetLevel( s );
		const int unused = UnusedFrames( s );
		if ( target < s.residentLevel ) {
			// largest gap first; drawn without feedback last
			s.order = ( s.residentLevel - target ) * 1024 - Min( unused, 1023 );
			if ( s.lastFeedbackFrame < 0 ) {
				s.order -= 1 << 20;
			}
			upgrades.Append( &s );
		} else if ( s.residentLevel < s.floorLevel ) {
			// can give memory back: unused images first, then those that want less than they have
			s.order = unused + ( target - s.residentLevel ) * 1024;
			downgrades.Append( &s );
		}
	}
	upgrades.Sort( SortByOrder );
	downgrades.Sort( SortByOrder );

	// over budget (budget lowered, or a new area): free memory, least needed first
	int nextDowngrade = 0;
	const long long readBudget = (long long)image_streamUploadMB.GetInteger() * 1024 * 1024 * 2;
	while ( planned > budget && nextDowngrade < downgrades.Num() && streaming.inflightBytes < readBudget ) {
		imageStream_t &s = *downgrades[nextDowngrade++];
		const int target = Max( TargetLevel( s ), s.residentLevel + 1 );
		const int level = Min( target, s.floorLevel );
		if ( StartRead( s, level, 0 ) ) {
			planned += BytesFrom( s, level ) - s.residentBytes;
		}
	}

	// upgrades in priority order while the budget allows, taking memory from unused images if needed
	for ( int i = 0; i < upgrades.Num() && streaming.inflightBytes < readBudget; i++ ) {
		imageStream_t &s = *upgrades[i];
		int level = TargetLevel( s );
		// the largest step that fits
		while ( level < s.residentLevel && planned + BytesFrom( s, level ) - s.residentBytes > budget ) {
			// make room from an image that hasn't been drawn for a while
			bool freed = false;
			while ( nextDowngrade < downgrades.Num() ) {
				imageStream_t &d = *downgrades[nextDowngrade];
				// an image on the screen comes before those that have more than they need or that nobody has seen
				// for a moment: they may have filled the memory while the level was loading
				const int spare = TargetLevel( d );
				const bool canGive = UnusedFrames( d ) > image_streamKeepFrames.GetInteger()
					|| ( OnScreen( s ) && ( spare > d.residentLevel || UnusedFrames( d ) > image_streamHoldFrames.GetInteger() ) );
				if ( !canGive ) {
					break;	// the rest is in use
				}
				nextDowngrade++;
				const int less = spare > d.residentLevel ? Min( spare, d.floorLevel ) : d.floorLevel;
				if ( StartRead( d, less, 0 ) ) {
					planned += BytesFrom( d, less ) - d.residentBytes;
					freed = true;
					break;
				}
			}
			if ( !freed ) {
				level++;
			}
		}
		if ( level >= s.residentLevel ) {
			continue;
		}
		const int priority = s.residentLevel - level;
		if ( StartRead( s, level, priority ) ) {
			planned += BytesFrom( s, level ) - s.residentBytes;
		}
	}

	if ( image_showStreaming.GetBool() && Sys_Milliseconds() - streaming.lastReport >= 1000 ) {
		streaming.lastReport = Sys_Milliseconds();
		int seen = 0, blurry = 0;	// images the screen asked for lately, and those with less than it asked for
		for ( int i = 0; i < streaming.images.Num(); i++ ) {
			const imageStream_t &s = *streaming.images[i];
			if ( OnScreen( s ) ) {
				seen++;
				blurry += s.wantLevel < s.residentLevel ? 1 : 0;
			}
		}
		common->Printf( "texture streaming: %d images, %d on the screen (%d not sharp yet), %.0f MB resident (budget %d MB), %.1f MB reading, %d up / %d down, %.1f MB uploaded\n",
			streaming.images.Num(), seen, blurry, streaming.residentBytes / ( 1024.0 * 1024.0 ), (int)( streaming.budget >> 20 ),
			streaming.inflightBytes / ( 1024.0 * 1024.0 ), streaming.upgrades, streaming.downgrades, streaming.uploadedMB );
		streaming.upgrades = streaming.downgrades = 0;
		streaming.uploadedMB = 0.0;
	}
}

/*
================================================================================================

	Console

================================================================================================
*/

static void ImageStreamingInfo_f( const idCmdArgs &args ) {
	int levelsShort = 0, full = 0, reading = 0, failed = 0, noFeedback = 0;
	long long fullBytes = 0;
	for ( int i = 0; i < streaming.images.Num(); i++ ) {
		const imageStream_t &s = *streaming.images[i];
		fullBytes += BytesFrom( s, 0 );
		if ( s.residentLevel == 0 ) {
			full++;
		} else {
			levelsShort++;
		}
		reading += s.request ? 1 : 0;
		failed += s.failed ? 1 : 0;
		noFeedback += s.lastFeedbackFrame < 0 ? 1 : 0;
	}
	int reads = 0;
	double readMB = 0.0, readMsec = 0.0;
	StreamIO_GetStats( reads, readMB, readMsec );
	common->Printf( "texture streaming %s: %d images (%d full size, %d with fewer levels, %d reading, %d failed, %d without feedback)\n",
		image_streamMode.GetInteger() != 0 ? "on" : "off", streaming.images.Num(), full, levelsShort, reading, failed, noFeedback );
	common->Printf( "  resident %.1f MB of %.1f MB at full size, budget %d MB, %.1f MB reading\n",
		streaming.residentBytes / ( 1024.0 * 1024.0 ), fullBytes / ( 1024.0 * 1024.0 ), (int)( streaming.budget >> 20 ),
		streaming.inflightBytes / ( 1024.0 * 1024.0 ) );
	common->Printf( "  I/O thread: %d reads, %.1f MB, %.0f ms reading\n", reads, readMB, readMsec );
	if ( args.Argc() > 1 ) {
		for ( int i = 0; i < streaming.images.Num(); i++ ) {
			const imageStream_t &s = *streaming.images[i];
			common->Printf( "  %4d x %-4d level %d (floor %d, want %d)%s %s\n", Max( s.width >> s.residentLevel, 1 ),
				Max( s.height >> s.residentLevel, 1 ), s.residentLevel, s.floorLevel, s.wantLevel, s.request ? " reading" : "",
				s.image->imgName.c_str() );
		}
	}
}

void R_ImageStreaming_Init( void ) {
	if ( streaming.initialized ) {
		return;
	}
	streaming.residentBytes = 0;
	streaming.inflightBytes = 0;
	streaming.feedbackSequence = 0;
	streaming.lastReport = 0;
	streaming.upgrades = streaming.downgrades = 0;
	streaming.uploadedMB = 0.0;
	cmdSystem->AddCommand( "imageStreamingInfo", ImageStreamingInfo_f, CMD_FL_RENDERER,
		"prints the texture streaming state; any argument lists every streamed image" );
	streaming.budget = 0;
	streaming.budgetTime = 0;
	streaming.tight = false;
	streaming.initialized = true;
}

void R_ImageStreaming_Shutdown( void ) {
	if ( !streaming.initialized ) {
		return;
	}
	while ( streaming.images.Num() ) {
		R_ImageStreaming_Forget( streaming.images[streaming.images.Num() - 1]->image );
	}
	streaming.images.Clear();
	cmdSystem->RemoveCommand( "imageStreamingInfo" );
	streaming.initialized = false;
}
