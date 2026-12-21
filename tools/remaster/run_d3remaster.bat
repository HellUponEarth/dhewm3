@echo off
rem Code Modification - Remaster Texture Tool: double-click launcher. Place this folder next to
rem the game's base folder (e.g. "DOOM 3\d3remaster_tool"); writes "DOOM 3\d3remaster".
rem Finds Python as the "py" launcher, as "python" on the PATH, or runs it through uv (which
rem downloads its own Python); without any of them it says how to install Python.
rem Also installs onnx + onnxruntime-directml for the built-in AI upscaler (esrgan.py, runs on any
rem DirectX 12 GPU); if they can't be installed the tool upscales without AI.
rem Then makes the PDA subtitles (make_subtitles.py, faster-whisper speech recognition on the CPU;
rem the Whisper model is downloaded on the first run). Add --no-subtitles to skip that step.
setlocal
cd /d "%~dp0"
set SUBS=1
rem Code Modification - Remaster Release: --install keeps the shipped textures, so the AI
rem upscaler packages are not needed for it.
set AIPKG=onnx onnxruntime-directml
set UVAI=--with onnx --with onnxruntime-directml
for %%a in (%*) do if /i "%%~a"=="--install" (set AIPKG=& set UVAI=)
rem End of Code Modification - Remaster Release
for %%a in (%*) do if /i "%%~a"=="--no-subtitles" set SUBS=0
set TOOLARGS=%*
if "%SUBS%"=="0" set TOOLARGS=%TOOLARGS:--no-subtitles=%
set ARGS=d3remaster.py --game "..\base" --mod-source "mods\d3remaster" %TOOLARGS%
set SUBARGS=make_subtitles.py --game "..\base"

where py >nul 2>nul
if not errorlevel 1 (
	py -3 -m pip install --quiet --disable-pip-version-check --no-warn-script-location numpy "pillow>=11.2"
	if defined AIPKG py -3 -m pip install --quiet --disable-pip-version-check --no-warn-script-location %AIPKG%
	py -3 %ARGS%
	if "%SUBS%"=="1" (
		py -3 -m pip install --quiet --disable-pip-version-check --no-warn-script-location faster-whisper
		py -3 %SUBARGS%
	)
	goto done
)
rem the Microsoft Store stub "python.exe" only opens the Store: check that it really runs
python -c "import sys" >nul 2>nul
if not errorlevel 1 (
	python -m pip install --quiet --disable-pip-version-check --no-warn-script-location numpy "pillow>=11.2"
	if defined AIPKG python -m pip install --quiet --disable-pip-version-check --no-warn-script-location %AIPKG%
	python %ARGS%
	if "%SUBS%"=="1" (
		python -m pip install --quiet --disable-pip-version-check --no-warn-script-location faster-whisper
		python %SUBARGS%
	)
	goto done
)
where uv >nul 2>nul
if not errorlevel 1 (
	uv run --python 3.12 --with numpy --with "pillow>=11.2" %UVAI% python %ARGS%
	if "%SUBS%"=="1" uv run --python 3.12 --with faster-whisper python %SUBARGS%
	goto done
)
echo Python 3 was not found. Install it with:
echo     winget install Python.Python.3.12
echo or from https://www.python.org/downloads/ (tick "Add python.exe to PATH"),
echo then double-click this file again.
:done
echo.
pause
