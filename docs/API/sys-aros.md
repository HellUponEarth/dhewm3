# sys-aros

Made by tools/api/api.py, see [README](README.md).

## neo/sys/aros/aros_dedicated.cpp

- function `int Sys_GetVideoRam( void )`

## neo/sys/aros/aros_dos.cpp

- function `bool AROS_GetSavePath(char *buf, const size_t max)`
- function `bool Sys_GetPath(sysPath_t type, idStr &path)`
- function `bool Sys_LockMemory( void *ptr, int bytes )`
- function `bool Sys_UnlockMemory( void *ptr, int bytes )`
- function `char * Sys_GetClipboardData(void)`
- function `int Sys_GetDriveFreeSpace( const char *path )` return in MegaBytes
- function `int Sys_GetSystemRam( void )` returns in megabytes rounded to the nearest 16Mb
- function `int Sys_ListFiles( const char *directory, const char *extension, idStrList &list )`
- function `void AROS_InitLibs( void )`
- function `void AROS_OpenURL( const char *url )` Sys_OpenURL
- function `void Sys_FreeClipboardData( char* data )`
- function `void Sys_Mkdir( const char *path )`
- function `void Sys_SetClipboardData( const char *string )`
- macro `#define ID_CHRS`
- macro `#define ID_FTXT`

## neo/sys/aros/aros_dynmodcommon.cpp

- function `int DYNMODULE_Init(void *slotbase, unsigned long int size, stdexitfunc_t exitfunc)`
- function `void DYNMODULE_Exit(int exitcode)`

## neo/sys/aros/aros_dynmodule.cpp

- function `int DYNMODULE_Setup(void *dmifport)`
- function `void DYNMODULE_Cleanup(void)`

## neo/sys/aros/aros_dynmodule.h

- macro `#define EntryPoint_Str`
- macro `#define FindResource_Str`
- macro `#define FreeResource_Str`
- macro `#define LoadResource_Str`

## neo/sys/aros/aros_local.h

- macro `#define KEY_MASK`
- macro `#define MOUSE_MASK`
- macro `#define X_MASK`

## neo/sys/aros/aros_main.cpp

- function `ID_TIME_T Sys_FileTimeStamp(FILE * fp)`
- function `bool Sys_FPU_StackIsEmpty( void )`
- function `bool Sys_IsOnHardDisk( const char * )` Parallel File Reads
- function `char * Sys_ConsoleInput( void )` Checks for a complete line of text typed in at the console. Return NULL if a complete line is not ready.
- function `const char * Sys_FPU_GetState( void )`
- function `double Sys_MillisecondsPrecise()`
- function `int dhewm3game_entry(int argc, char **argv)`
- function `int dhewm3game_tramp(int argc, char **argv)`
- function `static void AROS_InitLog()`
- function `static void AROS_InitTime()`
- function `uintptr_t Sys_DLL_Load( const char *path )`
- function `void AROS_EarlyInit( void )`
- function `void AROS_Exit(int ret)`
- function `void AROS_InitConsoleInput( void )`
- function `void AROS_SetExit(int ret)`
- function `void AROS_SetExitSpawn( const char *exeName )` set the process to be spawned when we quit
- function `void AROS_Shutdown( void )`
- function `void Sys_DLL_Unload( uintptr_t handle )`
- function `void Sys_DebugPrintf( const char *fmt, ... )`
- function `void Sys_DebugVPrintf( const char *fmt, va_list arg )`
- function `void Sys_DoStartProcess( const char *exeName, bool dofork )` if we don't fork, this function never returns the no-fork lets you keep the terminal when you're about to spawn an installer if the command contains spaces, system() is used. Otherwise the more straightforward execl ( system() blows though )
- function `void Sys_Error(const char *error, ...)`
- function `void Sys_FPE_handler( int signum, siginfo_t *info, void *context )`
- function `void Sys_FPU_EnableExceptions( int exceptions )`
- function `void Sys_FPU_SetPrecision( int precision )`
- function `void Sys_Init( void )`
- function `void Sys_Printf(const char *msg, ...)`
- function `void Sys_Quit(void)`
- function `void Sys_SetPhysicalWorkMemory( int minBytes, int maxBytes )`
- function `void Sys_ShowConsole( int visLevel, bool quitOnClose )`
- function `void Sys_Shutdown( void )`
- function `void Sys_SleepUntilPrecise( double targetTimeMS )`
- function `void Sys_VPrintf(const char *msg, va_list arg)` low level output
- function `void tty_Del()` terminal support utilities
- function `void tty_FlushIn()`
- function `void tty_Hide()` clear the display of the line currently edited bring cursor back to beginning of line
- function `void tty_Left()`
- function `void tty_Right()`
- function `void tty_Show()` show the current line
- function `void* Sys_DLL_GetProcAddress( uintptr_t handle, const char *sym )`
- macro `#define COMMAND_HISTORY`
- macro `#define DOOM3STACKSIZE` Use 1MB stack - c++ & software rasterizer can be greedy.
- method `void idSysLocal::OpenURL( const char *url, bool quit )` Sys_OpenURL
- method `void idSysLocal::StartProcess( const char *exeName, bool quit )` if !quit, start the process asap otherwise, push it for execution at exit (i.e. let complete shutdown of the game and freeing of resources happen) NOTE: might even want to add a small delay?

## neo/sys/aros/aros_net.cpp

- function `bool Sys_CompareNetAdrBase( const netadr_t a, const netadr_t b )` Compares without the port
- function `bool Sys_IsLANAddress( const netadr_t adr )`
- function `bool Sys_StringToNetAdr( const char *s, netadr_t * a, bool doDNSResolve )` Sys_StringToAdr
- function `const char * Sys_NetAdrToString( const netadr_t a )`
- function `static bool ExtractPort( const char *src, char *buf, int bufsize, int *port )`
- function `static bool StringToSockaddr( const char *s, struct sockaddr_in *sadr, bool doDNSResolve )`
- function `static int IPSocket( const char *net_interface, int port, netadr_t *bound_to = NULL )`
- function `static void NetadrToSockadr( const netadr_t * a, struct sockaddr_in *s )`
- function `static void SockadrToNetadr(struct sockaddr_in *s, netadr_t * a)`
- function `static void got_SIGPIPE( int signum )` idTCP::Write
- function `void Sys_InitNetworking(void)`
- macro `#define INADDR_LOOPBACK`
- macro `#define MAX_INTERFACES`
- method `bool idPort::GetPacket( netadr_t &net_from, void *data, int &size, int maxSize )`
- method `bool idPort::GetPacketBlocking( netadr_t &net_from, void *data, int &size, int maxSize, int timeout )`
- method `bool idPort::InitForPort( int portNumber )`
- method `void idPort::Close()`
- method `void idPort::SendPacket( const netadr_t to, const void *data, int size )`
- method `bool idTCP::Init( const char *host, short port )`
- method `int idTCP::Read(void *data, int size)`
- method `int idTCP::Write(void *data, int size)`
- method `void idTCP::Close()`

## neo/sys/aros/aros_signal.cpp

- function `static void sig_handler( int signum, siginfo_t *info, void *context )`
- function `void AROS_ClearSigs( )`
- function `void AROS_InitSigs( )`
- function `void Sys_SetFatalError( const char *error )`
- macro `#define strsignal(x)`
