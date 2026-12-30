# sys-win32

Made by tools/api/api.py, see [README](README.md).

## neo/sys/win32/SDL_win32_main.c

- function `int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPWSTR szCmdLine, int sw)` This is where execution begins [windowed apps]
- function `int console_main(int argc, char *argv[])` This is where execution begins [console apps]
- function `static BOOL OutOfMemory(void)` Pop up an out of memory message, returns to Windows
- function `static int ParseCommandLine(char *cmdline, char **argv)` Parse a command line buffer into arguments
- function `static void ShowError(const char *title, const char *message)` Show an error message
- function `static void UnEscapeQuotes( char *arg )`
- function `static void cleanup(void)` SDL_Quit() shouldn't be used with atexit() directly because calling conventions may differ...
- macro `#define DIR_SEPERATOR`
- macro `#define STDERR_FILE` The standard output files
- macro `#define STDOUT_FILE` The standard output files
- macro `#define _getcwd(str,len)`
- macro `#define console_main` The VC++ compiler needs main defined
- macro `#define fopen`
- macro `#define freopen`
- macro `#define isspace(a)` seems to be undefined in Win CE although in online help
- macro `#define remove(x)`

## neo/sys/win32/win_crash.cpp (ours)

- function `bool Sys_CrashWatcherMain( void )`
- function `crashShared_t * Sys_CrashShared( void )`
- function `crashThread_t * Sys_CrashInitThread( const char *name )`
- function `static BOOL CALLBACK Dump_Callback( PVOID param, const PMINIDUMP_CALLBACK_INPUT input, PMINIDUMP_CALLBACK_OUTPUT output )`
- function `static HMODULE LoadSystemLibrary( const wchar_t *name )`
- function `static LONG WINAPI Crash_ExceptionFilter( EXCEPTION_POINTERS *pointers )`
- function `static LONG WINAPI Crash_VectoredHandler( EXCEPTION_POINTERS *pointers )`
- function `static apps_t Apps_Average( unsigned int seconds )` Use of the other apps, averaged over the last seconds before the report
- function `static bool ReadException( unsigned long long address, EXCEPTION_RECORD &record, CONTEXT &context )`
- function `static bool ReadGame( unsigned long long address, void *out, size_t size )`
- function `static bool Report_FindRoot( void )`
- function `static bool Report_IsOurName( const wchar_t *name )` "2026-12-25_07-12-33_crash"
- function `static bool WriteWholeFile( const std::wstring &path, const void *data, size_t size )`
- function `static const char * ExceptionName( DWORD code )`
- function `static double App_Cpu( const appUse_t &a )`
- function `static double App_Disk( const appUse_t &a )`
- function `static double App_Gpu( const appUse_t &a )`
- function `static double App_GpuMemory( const appUse_t &a )`
- function `static double App_Weight( const appUse_t &a )`
- function `static double Perf_Value( PDH_HCOUNTER counter )`
- function `static int Report_Shots( const std::wstring &dir, std::string &out )`
- function `static int Watch_Run( HANDLE request, HANDLE done )`
- function `static std::string Apps_List( const std::vector< ranked_t > &list, const char *format )`
- function `static std::string ClockTime( unsigned int tick )`
- function `static std::string DescribeAddress( unsigned long long address )`
- function `static std::string Format( const char *fmt, ... )`
- function `static std::string Html( const std::string &text )`
- function `static std::string Lower( std::string s )`
- function `static std::string ModuleOffset( unsigned long long address )`
- function `static std::string Notes_Text( const reportThread_t &t )`
- function `static std::string Percent( double v )`
- function `static std::string ReadWholeFile( const std::wstring &path, DWORD limit )`
- function `static std::string ReadableTypeName( const std::string &message )` "C++ exception nobody caught: .?AVDeviceLostError@vk@@ text": the compiler's spelling of vk::DeviceLostError
- function `static std::string Registers_Text( const CONTEXT &context )` The registers, and the memory they point to: often enough to recognize the object a crash was about
- function `static std::string RegistryText( const wchar_t *key, const wchar_t *value )`
- function `static std::string Report_Log( void )`
- function `static std::string Report_Settings( void )` The settings file without anything that looks like a password
- function `static std::string Shared( const char *text, size_t size )` A string of the shared memory, which a crash may have left without its end
- function `static std::string Throttle_Text( unsigned long long bits )`
- function `static std::string Utf8( const wchar_t *text )`
- function `static std::string WalkStack( HANDLE thread, const CONTEXT &start, int maxFrames )`
- function `static std::string XmlValue( const std::string &xml, const char *before, char end )`
- function `static std::vector< ranked_t > Apps_Rank( const apps_t &apps, double (*key)`
- function `static std::vector< std::string > Foreign_Modules( void )` DLLs that other programs put into the game: overlays, recorders, injected tools. A frequent cause of crashes.
- function `static std::vector< std::string > Windows_Events( unsigned int seconds )` Driver resets, hardware errors, memory shortage and drives that don't answer; and, for a game that vanished, what Windows itself noted
- function `static std::wstring Wide( const char *text, UINT codepage = CP_UTF8 )`
- function `static unsigned long long FileTime64( const FILETIME &t )`
- function `static void Crash_DescribeCppException( const EXCEPTION_RECORD *record, char *out, int size )`
- function `static void Crash_FinalRequest( crashKind_t kind, EXCEPTION_POINTERS *pointers, const char *message )`
- function `static void Crash_Request( crashKind_t kind, EXCEPTION_POINTERS *pointers, const char *message )` Runs in crashed threads: no heap, no C library locks, little stack
- function `static void Crash_RequestHere( crashKind_t kind, DWORD code, const char *message )` For the reports that no exception started: the caller's registers, so that the dump and the stack start there
- function `static void Dbg_Init( void )`
- function `static void Dump_AddThread( dumpMemory_t &memory, const CONTEXT &context )`
- function `static void Nv_Init( const std::string &wanted )`
- function `static void Perf_Init( void )`
- function `static void Perf_PerProcess( PDH_HCOUNTER counter, std::map< DWORD, double > &out, bool drawingOnly )` Sums a per process counter; instances are named "pid_1234_luid_..._engtype_3D"
- function `static void PngWrite( void *context, void *data, int size )`
- function `static void Report_Apps( std::string &out, const apps_t &apps )`
- function `static void Report_Computer( std::string &out )`
- function `static void Report_DeleteOld( int keep )` Keeps the newest reports; only folders with our name pattern, and in them only our own files, are deleted
- function `static void Report_Dialog( void )`
- function `static void Report_Findings( std::string &out, const std::vector< std::string > &events, const apps_t &apps )`
- function `static void Report_Game( std::string &out )`
- function `static void Report_Recent( std::string &out, const char *title, const char list[][128], int count )`
- function `static void Report_Timeline( std::string &out )`
- function `static void Report_Write( crashKind_t kind, DWORD exitCode, unsigned int frozenSeconds )`
- function `static void Watch_Modules( void )`
- function `static void Watch_Sample( void )`
- function `static void __cdecl Crash_Abort( int )`
- function `static void __cdecl Crash_InvalidParameter( const wchar_t *, const wchar_t *, const wchar_t *, unsigned int, uintptr_t )`
- function `static void __cdecl Crash_PureCall( void )`
- function `template< class T > static bool Load( HMODULE module, T &function, const char *name )`
- function `unsigned int Sys_CrashTime( void )`
- function `void Sys_CrashCleanExit( void )`
- function `void Sys_CrashInit( void )`
- function `void Sys_CrashReport( crashKind_t kind, const char *message )`
- macro `#define SHARED( field )`
- macro `#define WATCHER_ARGUMENT`
- macro `#define WINVER`
- macro `#define _WIN32_WINNT`

## neo/sys/win32/win_input.cpp

- function `const unsigned char * Win_GetScanTable( void )`
- function `int Win_MapKey(int key)` Map from windows to Doom keynums
- function `void Sys_InitScanTable( void )`

## neo/sys/win32/win_local.h

- macro `#define WINDOW_STYLE`

## neo/sys/win32/win_main.cpp

- function `ID_TIME_T Sys_FileTimeStamp( FILE *fp )`
- function `To be used with Sys_GetPath(PATH_SAVE)`
- function `bool Sys_GetPath(sysPath_t type, idStr &path)`
- function `bool Sys_IsWindowVisible( void )`
- function `char * Sys_GetClipboardData( void )`
- function `const char * Sys_Cwd( void )`
- function `double Sys_MillisecondsPrecise()`
- function `int SDL_main(int argc, char *argv[])` The pseudo-main function called from real main (either in SDL_win32_main.c or WinMain() below) NOTE: Currently argv[] are ANSI strings, not UTF-8 strings as usual in SDL2 and SDL3!
- function `int Sys_ListFiles( const char *directory, const char *extension, idStrList &list )`
- function `int WINAPI WinMain(HINSTANCE hInst, HINSTANCE hPrev, LPSTR szCmdLine, int sw)`
- function `static BOOL OutOfMemory(void)` Pop up an out of memory message, returns to Windows
- function `static int GetRegistryPath(char *dst, size_t size, const WCHAR *subkey, const WCHAR *name)`
- function `static int WPath2A(char *dst, size_t size, const WCHAR *src)`
- function `static void Win_InitTime()`
- function `static void cleanup_output(void)` Remove the output files if there was no output written
- function `static void redirect_output(void)` Redirect the output (stdout and stderr) to a file
- function `static void setHighDPIMode(void)`
- function `uintptr_t Sys_DLL_Load( const char *dllName )`
- function `void * Sys_DLL_GetProcAddress( uintptr_t dllHandle, const char *procName )`
- function `void Sys_DLL_Unload( uintptr_t dllHandle )`
- function `void Sys_DebugPrintf( const char *fmt, ... )`
- function `void Sys_DebugVPrintf( const char *fmt, va_list arg )`
- function `void Sys_Error( const char *error, ... )` Show the early console as an error dialog
- function `void Sys_FreeClipboardData( char* data )`
- function `void Sys_Init( void )` The cvar system must already be setup
- function `void Sys_Mkdir( const char *path )`
- function `void Sys_Printf( const char *fmt, ... )`
- function `void Sys_Quit( void )`
- function `void Sys_SetClipboardData( const char *string )`
- function `void Sys_ShowWindow( bool show )`
- function `void Sys_Shutdown( void )`
- function `void Sys_SleepUntilPrecise( double targetTimeMS )`
- function `void Win_Frame( void )`
- macro `#define D3_CpuPause()`
- macro `#define DIR_SEPERATOR`
- macro `#define MAXPRINTMSG` Sys_DebugPrintf
- macro `#define SDL_MAIN_HANDLED` dhewm3 implements WinMain() itself
- macro `#define STDERR_FILE` The standard output files
- macro `#define STDOUT_FILE` The standard output files
- method `void idSysLocal::OpenURL( const char *url, bool doexit )`
- method `void idSysLocal::StartProcess( const char *exePath, bool doexit )`

## neo/sys/win32/win_net.cpp

- function `bool Net_GetUDPPacket( int netSocket, netadr_t &net_from, char *data, int &size, int maxSize )`
- function `bool Net_WaitForUDPPacket( int netSocket, int timeout )`
- function `bool Sys_CompareNetAdrBase( const netadr_t a, const netadr_t b )` Compares without the port
- function `bool Sys_IsLANAddress( const netadr_t adr )`
- function `bool Sys_StringToNetAdr( const char *s, netadr_t *a, bool doDNSResolve )`
- function `const char * NET_ErrorString( void )`
- function `const char * Sys_NetAdrToString( const netadr_t a )`
- function `int NET_IPSocket( const char *net_interface, int port, netadr_t *bound_to )`
- function `static bool Net_ExtractPort( const char *src, char *buf, int bufsize, int *port )`
- function `static bool Net_StringToSockaddr( const char *s, struct sockaddr *sadr, bool doDNSResolve )`
- function `void Net_NetadrToSockadr( const netadr_t *a, struct sockaddr *s )`
- function `void Net_SendUDPPacket( int netSocket, int length, const void *data, const netadr_t to )`
- function `void Net_SockadrToNetadr( struct sockaddr *s, netadr_t *a )`
- function `void Sys_InitNetworking( void )`
- function `void Sys_ShutdownNetworking( void )`
- macro `#define MAX_INTERFACES`
- macro `#define MAX_UDP_MSG_SIZE`
- method `bool idPort::GetPacket( netadr_t &from, void *data, int &size, int maxSize )`
- method `bool idPort::GetPacketBlocking( netadr_t &from, void *data, int &size, int maxSize, int timeout )`
- method `bool idPort::InitForPort( int portNumber )`
- method `void idPort::Close()`
- method `void idPort::SendPacket( const netadr_t to, const void *data, int size )`
- method `bool idTCP::Init( const char *host, short port )`
- method `int idTCP::Read( void *data, int size )`
- method `int idTCP::Write( void *data, int size )`
- method `void idTCP::Close()`

## neo/sys/win32/win_shared.cpp

- function `bool Sys_LockMemory( void *ptr, int bytes )`
- function `bool Sys_UnlockMemory( void *ptr, int bytes )`
- function `int Sys_GetDriveFreeSpace( const char *path )` returns in megabytes
- function `int Sys_GetSystemRam( void )` returns amount of physical memory in MB
- function `void Sys_SetPhysicalWorkMemory( int minBytes, int maxBytes )`

## neo/sys/win32/win_syscon.cpp

- function `LONG WINAPI InputLineWndProc( HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)`
- function `char * Sys_ConsoleInput( void )`
- function `static LRESULT CALLBACK ConWndProc( HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam)`
- function `void Conbuf_AppendText( const char *pMsg )`
- function `void Sys_CreateConsole( void )`
- function `void Sys_DestroyConsole( void )`
- function `void Sys_ShowConsole( int visLevel, bool quitOnClose )`
- function `void Win_SetErrorText( const char *buf )`
- macro `#define CLEAR_ID`
- macro `#define COMMAND_HISTORY`
- macro `#define CONSOLE_BUFFER_SIZE`
- macro `#define COPY_ID`
- macro `#define EDIT_ID`
- macro `#define ERRORBOX_ID`
- macro `#define ERRORTEXT_ID`
- macro `#define INPUT_ID`
- macro `#define QUIT_ID`
