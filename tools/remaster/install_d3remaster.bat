@echo off
rem Code Modification - Remaster Installer: one double-click builds the whole d3remaster mod from
rem the player's own copy of Doom 3 (base, and Resurrection of Evil when the d3xp folder is there):
rem   1. reads every texture from the game's pk4 archives
rem   2. upscales them 4x with the built-in AI upscaler (esrgan.py, onnxruntime-directml, any
rem      DirectX 12 GPU; without it the tool upscales without AI)
rem   3. makes the packed PBR (ORM) maps
rem   4. writes the materials that use them, with values from physicallybased.info
rem   5. compresses the textures and packs everything into pk4 archives
rem   6. makes the subtitles of the PDA audio logs and videos (make_subtitles.py, faster-whisper on
rem      the CPU; the Whisper model is downloaded on the first run)
rem The result is "DOOM 3\d3remaster" (and "DOOM 3\d3remaster_roe" for ROE), next to the base
rem folder. Start the mod with run_d3remaster.bat.
rem Options: --no-subtitles skips step 6, --no-roe skips Resurrection of Evil, --clean deletes the
rem earlier results first (also the work folders, so everything is made again); any other option
rem goes to d3remaster.py (see README.md).
rem Finds Python as the "py" launcher, as "python" on the PATH, or runs it through uv (which
rem downloads its own Python); without any of them it says how to install Python.
setlocal
cd /d "%~dp0"
set SUBS=1
set ROE=1
set TOOLARGS=
for %%a in (%*) do (
	if /i "%%~a"=="--no-subtitles" (set SUBS=0) else if /i "%%~a"=="--no-roe" (set ROE=0) else call set TOOLARGS=%%TOOLARGS%% %%a
)
if not exist "..\d3xp\pak000.pk4" set ROE=0
rem a release (release.txt) ships the upscaled textures: only the rest is made from the game
if exist "release.txt" set TOOLARGS=--install %TOOLARGS%
set ARGS=d3remaster.py --game "..\base" --mod-source "mods\d3remaster" %TOOLARGS%
set ROEARGS=d3remaster.py --game "..\base" --game "..\d3xp" --out "..\d3remaster_roe" --shared-mod "..\d3remaster" --mod-source "mods\d3remaster" %TOOLARGS%
set SUBARGS=make_subtitles.py --game "..\base"
set ROESUBARGS=make_subtitles.py --game "..\d3xp" --out "..\d3remaster_roe"
set PIPARGS=--quiet --disable-pip-version-check --no-warn-script-location

where py >nul 2>nul
if not errorlevel 1 (
	set PY=py -3
	goto pip
)
rem the Microsoft Store stub "python.exe" only opens the Store: check that it really runs
python -c "import sys" >nul 2>nul
if not errorlevel 1 (
	set PY=python
	goto pip
)
where uv >nul 2>nul
if not errorlevel 1 goto uv
echo Python 3 was not found. Install it with:
echo     winget install Python.Python.3.12
echo or from https://www.python.org/downloads/ (tick "Add python.exe to PATH"),
echo then double-click this file again.
goto done

:pip
rem leftovers of an interrupted pip run ("~ip-...", "~umpy" folders) make pip warn on every call: remove them
%PY% -c "import glob, os, shutil, sysconfig; [shutil.rmtree(p, ignore_errors=True) for p in glob.glob(os.path.join(sysconfig.get_paths()['purelib'], '~*'))]" >nul 2>nul
%PY% -m pip install %PIPARGS% numpy "pillow>=11.2" onnx
if "%SUBS%"=="1" %PY% -m pip install %PIPARGS% faster-whisper
rem faster-whisper brings the CPU-only "onnxruntime", which takes the place of the DirectML build
rem the AI upscaler needs (both install the same "onnxruntime" module, the last one wins). Remove
rem it and put the DirectML build back, after the subtitle packages so nothing replaces it again.
%PY% -m pip uninstall --yes --quiet onnxruntime >nul 2>nul
%PY% -m pip install %PIPARGS% --force-reinstall --no-deps onnxruntime-directml
%PY% %ARGS%
if errorlevel 1 goto failed
if "%ROE%"=="1" (
	%PY% %ROEARGS%
	if errorlevel 1 goto failed
)
if "%SUBS%"=="1" (
	%PY% %SUBARGS%
	if "%ROE%"=="1" %PY% %ROESUBARGS%
)
goto finished

:uv
rem uv gives each run its own environment, so the two onnxruntime builds never meet
set UVTOOL=uv run --python 3.12 --with numpy --with "pillow>=11.2" --with onnx --with onnxruntime-directml python
set UVSUB=uv run --python 3.12 --with faster-whisper python
%UVTOOL% %ARGS%
if errorlevel 1 goto failed
if "%ROE%"=="1" (
	%UVTOOL% %ROEARGS%
	if errorlevel 1 goto failed
)
if "%SUBS%"=="1" (
	%UVSUB% %SUBARGS%
	if "%ROE%"=="1" %UVSUB% %ROESUBARGS%
)
goto finished

:failed
echo.
echo The build stopped with an error (see above). Running this file again continues where it stopped.
goto done
:finished
echo.
echo Done. Start the remaster with run_d3remaster.bat (run_d3remaster.bat roe for Resurrection of Evil).
:done
echo.
pause
rem End of Code Modification - Remaster Installer
