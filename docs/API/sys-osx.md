# sys-osx

Made by tools/api/api.py, see [README](README.md).

## neo/sys/osx/DOOMController.mm

- function `bool OSX_GetCPUIdentification( int& cpuId, bool& oldArchitecture )`
- function `bool Sys_GetPath(sysPath_t type, idStr &path)`
- function `const char* Posix_GetExePath()`
- function `const char* Posix_GetSavePath()`
- function `int SDL_main( int argc, char *argv[] )` main
- function `int Sys_GetSystemRam( void )` returns in megabytes
- function `void OSX_GetVideoCard( int& outVendorId, int& outDeviceId )`
- function `void Sys_Shutdown( void )`

## neo/sys/osx/macosx_misc.mm

- function `const char* OSX_GetLocalizedString( const char* key )`
- function `void Sys_DoStartProcess( const char *exeName, bool dofork = true )`
- macro `#define GL_GLEXT_LEGACY` AppKit.h include pulls in gl.h already
- method `void idSysLocal::OpenURL( const char *url, bool doexit )`
