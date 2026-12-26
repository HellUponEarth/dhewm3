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


// Remastered videos.
//
// A frame of these takes a few milliseconds to decode, too long for the main thread of a 60 FPS game, so one
// thread decodes for all videos. It works one frame ahead: while a video shows frame n, frame n + 1 is made,
// and ImageForTime() only swaps two pointers.
//
// Every video has two pictures. "front" belongs to the main thread and to the back end, which draws from it.
// "next" belongs to the decoder until it is filled and to the main thread after that. ImageForTime() swaps
// them, and it is only called while the back end is idle (R_RenderThread_Prepass()), so nobody ever sees a
// picture change under them.
//
// When the decoder falls behind, or a video returns to the screen after a minute, the last picture stays up
// until the right one is there. The file is cut into groups of frames that decode on their own, so that is never
// far away.
//
// Where to change things: the choice between RoQ and .d3v is in idCinematicLocal::InitFromFile(), the timing in
// ImageForTime(), the colours in ConvertFrame().

#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

// MPEG-1 video decoder, MIT license
#define PL_MPEG_IMPLEMENTATION
#define PLM_NO_STDIO
#include "libs/pl_mpeg/pl_mpeg.h"

#include "sys/platform.h"
#include "framework/FileSystem.h"
#include "renderer/tr_local.h"
#include "renderer/CinematicHD.h"

static idCVar r_hdVideos( "r_hdVideos", "1", CVAR_RENDERER | CVAR_BOOL | CVAR_ARCHIVE, "play the remastered version of a video (.d3v, made by tools/d3r/videos.py) where there is one; 0 = always the game's RoQ files. Counts for videos that load afterwards" );

static const int	HDV_HEADER_BYTES	= 16;
static const int	HDV_GROUP_BYTES		= 12;
static const int	HDV_MAX_SIZE		= 4096;			// pixels, width and height
static const int	HDV_MAX_GROUPS		= 1 << 20;
static const int	HDV_MAX_GROUP_BYTES	= 1 << 26;
static const int	HDV_FIRST_WAIT_MS	= 100;			// a video that starts waits this long at most for its first frame

typedef struct {
	int					firstFrame;
	int					offset;							// in the file
	int					size;
} hdvGroup_t;

typedef struct {
	std::vector<byte>	rgba;
	int					frame;							// -1 = nothing in it
} hdvPicture_t;

class idCinematicHD : public idCinematic {
public:
							idCinematicHD();
	virtual					~idCinematicHD();

	bool					Open( const char *name, bool looping, float frameRate );

	virtual cinData_t		ImageForTime( int milliseconds );
	virtual void			Close();
	virtual void			ResetTime( int time );
	virtual cinData_t		LatestImage( int milliseconds ) { return latest; }
	virtual idImage *		LatestTexture( void );

	// decoder thread only
	void					Decode( int frame );

	void					ForgetTexture( void ) { texture = NULL; }

	// under hdv.lock: what the thread shall do
	int						wanted;						// frame to put into next, -1 = nothing
	bool					filled;						// next holds a picture the main thread hasn't taken
	bool					damaged;					// the file can't be decoded
	hdvPicture_t			next;

private:
	idFile *				file;						// read by the decoder thread only once the video plays
	std::vector<hdvGroup_t>	groups;
	int						width, height, numFrames;
	bool					looping;
	float					frameRate;

	// main thread
	cinStatus_t				status;
	int						startTime;					// -1 = the next frame drawn is the first one
	hdvPicture_t			front;
	cinData_t				latest;

	// back end
	idImage *				texture;					// so that a frame is uploaded once, not for every draw
	int						textureSlot;
	int						textureFrame;				// what is in it

	// decoder thread
	plm_video_t *			decoder;					// at decodedFrame + 1 of group
	std::vector<byte>		groupData;
	int						group;
	int						decodedFrame;

	void					PrepareTexture( void );
	int						FrameForTime( int milliseconds );
	void					Request( int frame );
	void					Stop( void );
	bool					OpenGroup( int index );
	void					ConvertFrame( const plm_frame_t *frame, byte *rgba ) const;
};

static struct hdvDecoder_s {
	std::mutex						lock;
	std::condition_variable			wake;				// something is wanted, or quit
	std::condition_variable			done;				// a frame is ready, or a video is no longer in use
	std::thread						thread;
	bool							quit;
	std::vector<idCinematicHD *>	videos;				// the ones with a wanted frame, oldest request first
	idCinematicHD *					busy;				// the thread works on this one without the lock
	std::vector<idCinematicHD *>	textureOwners;		// main thread: who uses the image _hdVideo<index>, or NULL
} hdv;

/*
====================
HDV_DecoderThread
====================
*/
static void HDV_DecoderThread( void ) {
	std::unique_lock<std::mutex> guard( hdv.lock );
	while ( 1 ) {
		while ( !hdv.quit && hdv.videos.empty() ) {
			hdv.wake.wait( guard );
		}
		if ( hdv.quit ) {
			return;
		}
		idCinematicHD *video = hdv.videos.front();
		hdv.videos.erase( hdv.videos.begin() );
		const int frame = video->wanted;
		hdv.busy = video;

		guard.unlock();
		video->Decode( frame );
		guard.lock();

		hdv.busy = NULL;
		video->wanted = -1;
		video->filled = video->next.frame >= 0;
		video->damaged = !video->filled;
		hdv.done.notify_all();
	}
}

/*
====================
R_ShutdownHDCinematics
====================
*/
void R_ShutdownHDCinematics( void ) {
	{
		std::lock_guard<std::mutex> guard( hdv.lock );
		hdv.quit = true;
	}
	hdv.wake.notify_all();
	if ( hdv.thread.joinable() ) {
		hdv.thread.join();
	}
	for ( size_t i = 0; i < hdv.videos.size(); i++ ) {
		hdv.videos[i]->wanted = -1;
	}
	hdv.videos.clear();
	hdv.quit = false;
	// the images are deleted next, the materials that own the videos later
	for ( size_t i = 0; i < hdv.textureOwners.size(); i++ ) {
		if ( hdv.textureOwners[i] ) {
			hdv.textureOwners[i]->ForgetTexture();
		}
	}
	hdv.textureOwners.clear();
}

/*
====================
R_OpenHDCinematic
====================
*/
idCinematic *R_OpenHDCinematic( const char *roqName, bool looping, float frameRate ) {
	if ( !r_hdVideos.GetBool() ) {
		return NULL;
	}
	idStr name = roqName;
	name.SetFileExtension( ".d3v" );
	idCinematicHD *video = new idCinematicHD;
	if ( !video->Open( name, looping, frameRate ) ) {
		delete video;
		return NULL;
	}
	return video;
}

/*
====================
idCinematicHD::idCinematicHD
====================
*/
idCinematicHD::idCinematicHD() {
	wanted = -1;
	filled = false;
	damaged = false;
	next.frame = front.frame = -1;
	file = NULL;
	width = height = numFrames = 0;
	looping = false;
	frameRate = 30.0f;
	status = FMV_IDLE;
	startTime = -1;
	memset( &latest, 0, sizeof( latest ) );
	texture = NULL;
	textureSlot = -1;
	textureFrame = -1;
	decoder = NULL;
	group = -1;
	decodedFrame = -1;
}

idCinematicHD::~idCinematicHD() {
	Close();
}

/*
====================
idCinematicHD::Open

Reads the table of groups. Pictures and decoder are made when the video plays: a level loads the materials of
many videos that nobody looks at.
====================
*/
bool idCinematicHD::Open( const char *name, bool loop, float rate ) {
	file = fileSystem->OpenFileRead( name );
	if ( !file ) {
		return false;
	}

	const int length = file->Length();
	char magic[4];
	unsigned short size[2] = { 0, 0 };
	int numGroups = 0;
	file->Read( magic, 4 );
	file->ReadUnsignedShort( size[0] );
	file->ReadUnsignedShort( size[1] );
	file->ReadInt( numFrames );
	file->ReadInt( numGroups );
	width = size[0];
	height = size[1];

	bool valid = length > HDV_HEADER_BYTES && memcmp( magic, "D3V1", 4 ) == 0
		&& width >= 16 && width <= HDV_MAX_SIZE && ( width & 1 ) == 0
		&& height >= 16 && height <= HDV_MAX_SIZE && ( height & 1 ) == 0
		&& numGroups > 0 && numGroups <= HDV_MAX_GROUPS && numGroups <= ( length - HDV_HEADER_BYTES ) / HDV_GROUP_BYTES
		&& numFrames >= numGroups;
	if ( valid ) {
		groups.resize( numGroups );
		for ( int i = 0; i < numGroups; i++ ) {
			hdvGroup_t &g = groups[i];
			file->ReadInt( g.firstFrame );
			file->ReadInt( g.offset );
			file->ReadInt( g.size );
			valid = valid && g.size > 0 && g.size <= HDV_MAX_GROUP_BYTES
				&& g.offset >= HDV_HEADER_BYTES && g.offset <= length - g.size
				&& g.firstFrame < numFrames && ( i == 0 ? g.firstFrame == 0 : g.firstFrame > groups[i - 1].firstFrame );
		}
	}
	if ( !valid ) {
		common->Warning( "'%s' is no valid remastered video, playing the original", name );
		return false;
	}

	looping = loop;
	frameRate = rate;
	// like the RoQ player: only looping videos run by themselves, the others wait for ResetTime()
	status = looping ? FMV_PLAY : FMV_IDLE;
	return true;
}

/*
====================
idCinematicHD::Stop

The decoder thread lets go of this video. All that playing took is freed, the texture excepted.
====================
*/
void idCinematicHD::Stop( void ) {
	{
		std::unique_lock<std::mutex> guard( hdv.lock );
		for ( size_t i = 0; i < hdv.videos.size(); i++ ) {
			if ( hdv.videos[i] == this ) {
				hdv.videos.erase( hdv.videos.begin() + i );
				break;
			}
		}
		while ( hdv.busy == this ) {
			hdv.done.wait( guard );
		}
		wanted = -1;
		filled = false;
	}
	if ( decoder ) {
		plm_video_destroy( decoder );
		decoder = NULL;
	}
	group = -1;
	std::vector<byte>().swap( groupData );
	std::vector<byte>().swap( next.rgba );
	std::vector<byte>().swap( front.rgba );
	next.frame = front.frame = -1;
	memset( &latest, 0, sizeof( latest ) );
}

/*
====================
idCinematicHD::Close
====================
*/
void idCinematicHD::Close() {
	Stop();
	status = FMV_IDLE;
	if ( file ) {
		fileSystem->CloseFile( file );
		file = NULL;
	}
	if ( texture ) {
		// the image object stays, the next video that needs one takes it over
		texture->PurgeImage();
		texture = NULL;
		hdv.textureOwners[textureSlot] = NULL;
	}
}

/*
====================
idCinematicHD::ResetTime

Called from the game tics while the back end may draw the current picture, so that stays until the next
ImageForTime().
====================
*/
void idCinematicHD::ResetTime( int time ) {
	if ( file ) {
		startTime = -1;
		status = FMV_PLAY;
	}
}

/*
====================
idCinematicHD::FrameForTime

The frame to show, or -1 when the video is over. Counted like the RoQ player does, which shows the first frame
twice as long and never gets to the last one, so that everything timed to a video still fits.
====================
*/
int idCinematicHD::FrameForTime( int milliseconds ) {
	// the clock of a new level starts at 0 again; views that differ by a few milliseconds don't count
	if ( startTime == -1 || milliseconds < startTime - 1000 ) {
		startTime = milliseconds;
		front.frame = -1;		// a restart shows the first frame, not the last one of the previous run
	}
	const int count = (int)( ( milliseconds - startTime ) * frameRate / 1000.0f );
	if ( count < numFrames ) {
		return Max( count, 1 ) - 1;
	}
	if ( !looping ) {
		return -1;
	}
	startTime = milliseconds;
	return 0;
}

/*
====================
idCinematicHD::Request

hdv.lock is held. A frame that is being decoded is finished first.
====================
*/
void idCinematicHD::Request( int frame ) {
	if ( hdv.busy == this ) {
		return;
	}
	if ( wanted < 0 ) {
		hdv.videos.push_back( this );
	}
	wanted = frame;
	filled = false;
	if ( !hdv.thread.joinable() ) {
		hdv.thread = std::thread( HDV_DecoderThread );
	}
	hdv.wake.notify_one();
}

/*
====================
idCinematicHD::PrepareTexture

Images are made and loaded here on the main thread, the back end only fills them.
====================
*/
static void HDV_EmptyImage( idImage *image ) {
	byte data[16][16][4];
	memset( data, 0, sizeof( data ) );
	image->GenerateImage( (byte *)data, 16, 16, TF_LINEAR, false, TR_CLAMP, TD_HIGH_QUALITY );
}

void idCinematicHD::PrepareTexture( void ) {
	if ( !texture ) {
		for ( textureSlot = 0; textureSlot < (int)hdv.textureOwners.size() && hdv.textureOwners[textureSlot]; textureSlot++ ) {
		}
		if ( textureSlot == (int)hdv.textureOwners.size() ) {
			hdv.textureOwners.push_back( NULL );
		}
		hdv.textureOwners[textureSlot] = this;
		texture = globalImages->ImageFromFunction( va( "_hdVideo%d", textureSlot ), HDV_EmptyImage );
		textureFrame = -1;
	}
	if ( texture->texnum == idImage::TEXTURE_NOT_LOADED ) {
		texture->ActuallyLoadImage( true, false );
		textureFrame = -1;
	}
}

/*
====================
idCinematicHD::ImageForTime
====================
*/
cinData_t idCinematicHD::ImageForTime( int milliseconds ) {
	memset( &latest, 0, sizeof( latest ) );
	if ( r_skipROQ.GetBool() ) {
		return latest;
	}
	if ( status != FMV_PLAY || damaged ) {
		if ( !front.rgba.empty() ) {
			Stop();
		}
		return latest;
	}

	PrepareTexture();
	const int frame = FrameForTime( Max( milliseconds, 0 ) );
	if ( frame >= 0 && frame != front.frame ) {
		std::unique_lock<std::mutex> guard( hdv.lock );
		if ( front.frame < 0 && !( filled && next.frame == frame ) ) {
			// nothing to show yet: this once the picture is waited for, a flash of black would be seen
			const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::milliseconds( HDV_FIRST_WAIT_MS );
			while ( !damaged && !( filled && next.frame == frame ) ) {
				Request( frame );
				if ( hdv.done.wait_until( guard, end ) == std::cv_status::timeout ) {
					break;
				}
			}
		}
		if ( filled ) {
			// one ahead is early; a late one is still better than the one before it, except when the video started over
			const bool early = next.frame > frame;
			const bool better = next.frame == frame || front.frame < next.frame || front.frame > frame;
			if ( !early && better ) {
				std::swap( front, next );
				next.frame = -1;
				filled = false;
			}
		}
		const int ahead = front.frame == frame ? frame + 1 : frame;
		const int request = ahead < numFrames ? ahead : ( looping ? 0 : -1 );
		if ( request >= 0 && !damaged && !( filled && next.frame == request ) ) {
			Request( request );
		}
	}

	if ( frame < 0 ) {
		status = FMV_IDLE;		// the last picture stays for this frame, then the video is black
	}
	latest.imageWidth = width;
	latest.imageHeight = height;
	latest.status = status;
	latest.image = front.frame >= 0 ? front.rgba.data() : NULL;
	return latest;
}

/*
====================
idCinematicHD::LatestTexture

Back end: the picture as a texture of this video's own. Without it every screen in view would copy a few
megabytes to the graphics card per frame, also when the video hasn't moved on.
====================
*/
idImage *idCinematicHD::LatestTexture( void ) {
	if ( !latest.image || !texture ) {
		return NULL;
	}
	// the size differs after the images were reloaded
	if ( textureFrame != front.frame || texture->uploadWidth != width || texture->uploadHeight != height ) {
		texture->UploadScratch( latest.image, width, height );
		textureFrame = front.frame;
	}
	return texture;
}

/*
====================
idCinematicHD::OpenGroup
====================
*/
bool idCinematicHD::OpenGroup( int index ) {
	const hdvGroup_t &g = groups[index];
	if ( decoder ) {
		plm_video_destroy( decoder );
		decoder = NULL;
	}
	group = -1;
	// the decoder takes a picture for complete when it sees the start of the next one: one more for the last
	static const byte pictureStart[8] = { 0, 0, 1, 0, 0, 0, 0, 0 };
	groupData.assign( g.size + sizeof( pictureStart ), 0 );
	memcpy( &groupData[g.size], pictureStart, sizeof( pictureStart ) );
	// in a pk4 going back means reading from the start again, which only happens when a video starts over
	const int offset = g.offset - file->Tell();
	if ( file->Seek( offset >= 0 ? offset : g.offset, offset >= 0 ? FS_SEEK_CUR : FS_SEEK_SET ) != 0
		|| file->Read( groupData.data(), g.size ) != g.size ) {
		return false;
	}
	plm_buffer_t *buffer = plm_buffer_create_with_memory( groupData.data(), groupData.size(), FALSE );
	decoder = plm_video_create_with_buffer( buffer, TRUE );
	plm_video_set_no_delay( decoder, TRUE );
	group = index;
	decodedFrame = g.firstFrame - 1;
	return true;
}

/*
====================
idCinematicHD::Decode

Fills next with the frame, or leaves it empty when the file is damaged.
====================
*/
void idCinematicHD::Decode( int frame ) {
	next.frame = -1;

	int index = 0;
	for ( int low = 0, high = (int)groups.size() - 1; low <= high; ) {
		const int middle = ( low + high ) / 2;
		if ( groups[middle].firstFrame <= frame ) {
			index = middle;
			low = middle + 1;
		} else {
			high = middle - 1;
		}
	}
	if ( ( group != index || decodedFrame >= frame ) && !OpenGroup( index ) ) {
		return;
	}

	const plm_frame_t *picture = NULL;
	while ( decodedFrame < frame ) {
		picture = plm_video_decode( decoder );
		if ( !picture || (int)picture->width != width || (int)picture->height != height ) {
			group = -1;
			return;
		}
		decodedFrame++;
	}
	next.rgba.resize( (size_t)width * height * 4 );
	ConvertFrame( picture, next.rgba.data() );
	next.frame = frame;
}

/*
====================
idCinematicHD::ConvertFrame

Full range BT.601 to RGBA. The colour planes have half the size; colours in between are averaged, because the
red and blue lights of these videos show every step.
====================
*/
void idCinematicHD::ConvertFrame( const plm_frame_t *frame, byte *rgba ) const {
	const int half = width / 2;
	std::vector<int> cr( half + 1 ), cb( half + 1 );

	for ( int y = 0; y < height; y++ ) {
		// this row lies a quarter of a colour row away from the nearest one
		const int nearRow = y >> 1;
		const int farRow = idMath::ClampInt( 0, height / 2 - 1, ( y & 1 ) ? nearRow + 1 : nearRow - 1 );
		const byte *crNear = frame->cr.data + nearRow * frame->cr.width;
		const byte *crFar = frame->cr.data + farRow * frame->cr.width;
		const byte *cbNear = frame->cb.data + nearRow * frame->cb.width;
		const byte *cbFar = frame->cb.data + farRow * frame->cb.width;
		for ( int x = 0; x < half; x++ ) {
			cr[x] = 3 * crNear[x] + crFar[x] - 4 * 128;
			cb[x] = 3 * cbNear[x] + cbFar[x] - 4 * 128;
		}

		const byte *luma = frame->y.data + y * frame->y.width;
		byte *out = rgba + (size_t)y * width * 4;
		for ( int x = 0; x < width; x++, out += 4 ) {
			const int c = x >> 1;
			const int d = idMath::ClampInt( 0, half - 1, ( x & 1 ) ? c + 1 : c - 1 );
			const int r = 3 * cr[c] + cr[d];		// 16 times the value
			const int b = 3 * cb[c] + cb[d];
			const int l = ( luma[x] << 16 ) + 32768;
			out[0] = idMath::ClampInt( 0, 255, ( l + 5743 * r ) >> 16 );
			out[1] = idMath::ClampInt( 0, 255, ( l - 1410 * b - 2925 * r ) >> 16 );
			out[2] = idMath::ClampInt( 0, 255, ( l + 7258 * b ) >> 16 );
			out[3] = 255;
		}
	}
}
