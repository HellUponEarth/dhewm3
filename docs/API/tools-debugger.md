# tools-debugger

Made by tools/api/api.py, see [README](README.md).

## neo/tools/debugger/DebuggerBreakpoint.cpp

- method `rvDebuggerBreakpoint::rvDebuggerBreakpoint( const char *filename, int linenumber, int id, bool onceOnly )`
- method `rvDebuggerBreakpoint::rvDebuggerBreakpoint( rvDebuggerBreakpoint &bp )`
- method `rvDebuggerBreakpoint::~rvDebuggerBreakpoint( void )`

## neo/tools/debugger/DebuggerBreakpoint.h

- class `class rvDebuggerBreakpoint`
- method `bool rvDebuggerBreakpoint::GetOnceOnly( void )`
- method `const char *rvDebuggerBreakpoint::GetFilename( void )`
- method `int rvDebuggerBreakpoint::GetID( void )`
- method `int rvDebuggerBreakpoint::GetLineNumber( void )`
- variable `static int rvDebuggerBreakpoint::mNextID`
- member `bool rvDebuggerBreakpoint::mEnabled`
- member `bool rvDebuggerBreakpoint::mOnceOnly`
- member `idStr rvDebuggerBreakpoint::mFilename`
- member `int rvDebuggerBreakpoint::mID`
- member `int rvDebuggerBreakpoint::mLineNumber`

## neo/tools/debugger/DebuggerMessages.h

- enum `enum EDebuggerMessage`
- constant `DBMSG_ADDBREAKPOINT = 4`
- constant `DBMSG_BREAK = 9`
- constant `DBMSG_CONNECT = 1`
- constant `DBMSG_CONNECTED = 2`
- constant `DBMSG_DISCONNECT = 3`
- constant `DBMSG_EXECCOMMAND = 17`
- constant `DBMSG_HITBREAKPOINT = 6`
- constant `DBMSG_INSPECTCALLSTACK = 12`
- constant `DBMSG_INSPECTSCRIPTS = 16`
- constant `DBMSG_INSPECTTHREADS = 13`
- constant `DBMSG_INSPECTVARIABLE = 11`
- constant `DBMSG_PRINT = 10`
- constant `DBMSG_REMOVEBREAKPOINT = 5`
- constant `DBMSG_RESUME = 7`
- constant `DBMSG_RESUMED = 8`
- constant `DBMSG_STEPINTO = 15`
- constant `DBMSG_STEPOVER = 14`
- constant `DBMSG_UNKNOWN = 0`

## neo/tools/debugger/DebuggerServer.cpp

- constant `const int MAX_MSGLEN` we need a lot to be able to list all threads in mars_city1
- macro `#define SDL_CondSignal`
- macro `#define SDL_CondWait`
- macro `#define SDL_CreateCond` compat with SDL2
- macro `#define SDL_DestroyCond`
- method `bool rvDebuggerServer::Initialize( void )` Initialize the debugger server. This function should be called before the debugger server is used.
- method `bool rvDebuggerServer::ProcessMessages( void )` Process all incoming network messages from the debugger client
- method `rvDebuggerServer::rvDebuggerServer( void )`
- method `rvDebuggerServer::~rvDebuggerServer( void )`
- method `void rvDebuggerServer::Break( idInterpreter *interpreter, idProgram *program, int instructionPointer )` Halt execution of the game threads and inform the debugger client that the game has been halted
- method `void rvDebuggerServer::CheckBreakpoints( idInterpreter *interpreter, idProgram *program, int instructionPointer )` Check to see if any breakpoints have been hit. This includes "break next", "step into", and "step over" break points
- method `void rvDebuggerServer::ClearBreakpoints( void )` Remove all known breakpoints
- method `void rvDebuggerServer::HandleAddBreakpoint( idBitMsg *msg )` Handle the DBMSG_ADDBREAKPOINT message being sent by the debugger client. This message is handled by first checking if it is valid and is added as a new breakpoint to the breakpoint list with the data supplied in the message.
- method `void rvDebuggerServer::HandleExecCommand( idBitMsg *msg )` Send the list of the current loaded scripts in the interpreter back to the debugger client
- method `void rvDebuggerServer::HandleInspectCallstack( idBitMsg *msg )` Handle an incoming inspect callstack message by sending a message back to the client with the callstack data.
- method `void rvDebuggerServer::HandleInspectScripts( idBitMsg *msg )` Send the list of the current loaded scripts in the interpreter back to the debugger client
- method `void rvDebuggerServer::HandleInspectThreads( idBitMsg *msg )` Send the list of the current threads in the interpreter back to the debugger client
- method `void rvDebuggerServer::HandleInspectVariable( idBitMsg *msg )` Respondes to a request from the debugger client to inspect the value of a given variable
- method `void rvDebuggerServer::HandleRemoveBreakpoint( idBitMsg *msg )` Handle the DBMSG_REMOVEBREAKPOINT message being sent by the debugger client. This message is handled by removing the breakpoint that matches the given id from the list.
- method `void rvDebuggerServer::HandleResume( idBitMsg *msg )` Resume the game thread.
- method `void rvDebuggerServer::OSPathToRelativePath( const char *osPath, idStr &qpath )`
- method `void rvDebuggerServer::Print( const char *text )` Sends a console print message over to the debugger client
- method `void rvDebuggerServer::Resume( void )` Resume execution of the game.
- method `void rvDebuggerServer::SendMessage( EDebuggerMessage dbmsg )` Send a message with no data to the debugger server.
- method `void rvDebuggerServer::Shutdown( void )` Shutdown the debugger server.

## neo/tools/debugger/DebuggerServer.h

- macro `#define SDL_cond`
- macro `#define SDL_mutex` backwards-compat with SDL &lt;= 2
- class `class rvDebuggerServer`
- method `bool rvDebuggerServer::GameSuspended( void )`
- method `bool rvDebuggerServer::IsConnected( void )`
- method `void rvDebuggerServer::SendPacket( void *data, int datasize )`
- member `SDL_cond *rvDebuggerServer::mGameThreadBreakCond`
- member `SDL_mutex *rvDebuggerServer::mCriticalSection`
- member `SDL_mutex *rvDebuggerServer::mGameThreadBreakLock`
- member `bool rvDebuggerServer::mBreak`
- member `bool rvDebuggerServer::mBreakNext`
- member `bool rvDebuggerServer::mBreakStepInto`
- member `bool rvDebuggerServer::mBreakStepOver`
- member `bool rvDebuggerServer::mConnected`
- member `const function_t *rvDebuggerServer::mBreakStepOverFunc1`
- member `const function_t *rvDebuggerServer::mBreakStepOverFunc2`
- member `idInterpreter *rvDebuggerServer::mBreakInterpreter`
- member `idList<rvDebuggerBreakpoint *> rvDebuggerServer::mBreakpoints`
- member `idPort rvDebuggerServer::mPort`
- member `idProgram *rvDebuggerServer::mBreakProgram`
- member `idStr rvDebuggerServer::mLastStatementFile`
- member `idStrList rvDebuggerServer::mScriptFileList`
- member `int rvDebuggerServer::mBreakInstructionPointer`
- member `int rvDebuggerServer::mBreakStepOverDepth`
- member `int rvDebuggerServer::mLastStatementLine`
- member `netadr_t rvDebuggerServer::mClientAdr`
- member `uintptr_t rvDebuggerServer::mGameDLLHandle`

## neo/tools/debugger/debugger.cpp

- function `bool DebuggerServerInit( void )` Starts up the debugger server
- function `static int DebuggerServerThread( void *param )` Thread proc for the debugger server
- function `void DebuggerServerCheckBreakpoint( idInterpreter *interpreter, idProgram *program, int instructionPointer )` Check to see if there is a breakpoint associtated with this statement
- function `void DebuggerServerPrint( const char *text )` Sends a print message to the debugger client
- function `void DebuggerServerShutdown( void )` Shuts down the debugger server
- variable `static SDL_Thread *gDebuggerServerThread`
- variable `static bool gDebuggerServerQuit`
- variable `static rvDebuggerServer *gDebuggerServer`
