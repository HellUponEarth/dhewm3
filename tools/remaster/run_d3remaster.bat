@echo off
rem Code Modification - Remaster Launcher: starts the d3remaster mod with our dhewm3, and only with
rem it: the mod's data (Vulkan PBR materials, displacement, the compressed image cache, the
rem remaster cvars and menus) needs this engine, other builds would show it broken.
rem   run_d3remaster.bat          Doom 3
rem   run_d3remaster.bat roe      Resurrection of Evil
rem Any other option goes to the game (for example +map game/mars_city1).
rem The engine is looked for in this order:
rem   1. the file named in engine.txt next to this file (one line, the full path of dhewm3.exe)
rem   2. dhewm3.exe in the Doom 3 folder (the one that holds base)
rem   3. dhewm3.exe next to this file
rem It counts as ours when it has the Vulkan renderer's r_vkTessellation in it.
rem Build the mod first with install_d3remaster.bat.
setlocal
cd /d "%~dp0"
for %%I in ("%~dp0..") do set "D3DIR=%%~fI"
set "MOD=d3remaster"
set "GAMEBASE="
set "GAMEARGS="
for %%a in (%*) do (
	if /i "%%~a"=="roe" (set "MOD=d3remaster_roe" & set "GAMEBASE=+set fs_game_base d3xp") else call set GAMEARGS=%%GAMEARGS%% %%a
)

set "ENGINE="
if exist "engine.txt" set /p ENGINE=<"engine.txt"
if defined ENGINE set "ENGINE=%ENGINE:"=%"
if defined ENGINE if not exist "%ENGINE%" (
	echo engine.txt names "%ENGINE%", which does not exist.
	set "ENGINE="
)
if not defined ENGINE if exist "%D3DIR%\dhewm3.exe" set "ENGINE=%D3DIR%\dhewm3.exe"
if not defined ENGINE if exist "%~dp0dhewm3.exe" set "ENGINE=%~dp0dhewm3.exe"
if not defined ENGINE (
	echo Our dhewm3 was not found. Put dhewm3.exe in "%D3DIR%",
	echo or write the full path of dhewm3.exe into "%~dp0engine.txt".
	goto fail
)
set "OURS=0"
findstr /m /c:"r_vkTessellation" "%ENGINE%" >nul 2>nul && set "OURS=1"
rem findstr reads binary files, but a second look with PowerShell costs nothing
if "%OURS%"=="0" powershell -NoProfile -Command "if (Select-String -LiteralPath $env:ENGINE -SimpleMatch -Pattern r_vkTessellation -Quiet) { exit 0 } else { exit 1 }" >nul 2>nul && set "OURS=1"
if "%OURS%"=="0" (
	echo "%ENGINE%" is not our dhewm3 ^(it has no Vulkan renderer^).
	echo The remaster only runs with our dhewm3: write the full path of it into "%~dp0engine.txt".
	goto fail
)
if not exist "%D3DIR%\%MOD%\remaster.cfg" (
	echo "%D3DIR%\%MOD%" is missing or not finished. Build it with install_d3remaster.bat first.
	goto fail
)
for %%I in ("%ENGINE%") do set "ENGINEDIR=%%~dpI"
echo Starting %MOD% with %ENGINE%
start "" /D "%ENGINEDIR%" "%ENGINE%" +set fs_basepath "%D3DIR%" %GAMEBASE% +set fs_game %MOD% %GAMEARGS%
exit /b 0
:fail
echo.
pause
exit /b 1
rem End of Code Modification - Remaster Launcher
