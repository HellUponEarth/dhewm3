@echo off
rem Code Modification - Remaster Texture Tool: double-click launcher. Place this folder next to
rem the game's base folder (e.g. "DOOM 3\d3remaster_tool"); writes "DOOM 3\d3remaster".
rem Finds Python as the "py" launcher, as "python" on the PATH, or runs it through uv (which
rem downloads its own Python); without any of them it says how to install Python.
setlocal
cd /d "%~dp0"
set ARGS=d3remaster.py --game "..\base" --mod-source "mods\d3remaster" %*

where py >nul 2>nul
if not errorlevel 1 (
	py -3 -m pip install --quiet numpy pillow
	py -3 %ARGS%
	goto done
)
rem the Microsoft Store stub "python.exe" only opens the Store: check that it really runs
python -c "import sys" >nul 2>nul
if not errorlevel 1 (
	python -m pip install --quiet numpy pillow
	python %ARGS%
	goto done
)
where uv >nul 2>nul
if not errorlevel 1 (
	uv run --python 3.12 --with numpy --with pillow python %ARGS%
	goto done
)
echo Python 3 was not found. Install it with:
echo     winget install Python.Python.3.12
echo or from https://www.python.org/downloads/ (tick "Add python.exe to PATH"),
echo then double-click this file again.
:done
echo.
pause
