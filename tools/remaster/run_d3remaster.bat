@echo off
rem Code Modification - Remaster Texture Tool: double-click launcher. Place this folder next to
rem the game's base folder (e.g. "DOOM 3\d3remaster_tool"); writes "DOOM 3\d3remaster".
cd /d "%~dp0"
py -3 -m pip install --quiet numpy pillow
py -3 d3remaster.py --game "..\base" --mod-source "mods\d3remaster" %*
echo.
pause
