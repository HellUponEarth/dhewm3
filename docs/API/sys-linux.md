# sys-linux

Made by tools/api/api.py, see [README](README.md).

## neo/sys/linux/main.cpp

- function `bool Sys_GetPath( sysPath_t type, idStr &path )`
- function `const char *Posix_GetExePath( void )`
- function `const char *Posix_GetSavePath( void )`
- function `int Sys_GetSystemRam( void )` returns amount of system ram
- function `int main( int argc, char **argv )`
- function `static void SetExecutablePath( char *exePath )`
- function `static void SetSavePath( void )`
- function `void Sys_DoStartProcess( const char *exeName, bool dofork )` if we don't fork, this function never returns the no-fork lets you keep the terminal when you're about to spawn an installer if the command contains spaces, system() is used. Otherwise the more straightforward execl ( system() blows though )
- function `void Sys_Shutdown( void )`
- variable `static char[4096] path_argv`
- variable `static char[4096] path_exe`
- variable `static char[4096] save_path`
- macro `#define PATH_MAX` this is mostly for windows. windows has a MAX_PATH = 260 #define, but allows longer paths anyway.. this might not be the maximum allowed length, but is hopefully good enough for realistic usecases
- method `virtual void idSysLocal::OpenURL( const char *url, bool quit )` Sys_OpenURL
