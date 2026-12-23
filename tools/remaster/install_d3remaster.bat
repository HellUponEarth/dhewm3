@echo off
rem Code Modification - Remaster Release: player install step. Builds the parts of the d3remaster
rem mod that come from your own copy of Doom 3 (materials, settings, map reworks, PDA map button,
rem subtitles); keeps the shipped textures and skips the AI upscaler.
call "%~dp0run_d3remaster.bat" --install %*
rem End of Code Modification - Remaster Release
