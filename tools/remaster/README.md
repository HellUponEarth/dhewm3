# d3remaster

`install_d3remaster.bat` builds the whole mod from your own Doom 3 (and Resurrection of Evil) into
`DOOM 3\d3remaster` and `DOOM 3\d3remaster_roe`; `run_d3remaster.bat` (`roe` for the expansion)
starts it, and only with our dhewm3 (`engine.txt` names its path). `--clean` rebuilds from nothing.
PBR values come from physicallybased.info (CC0 data, embedded in `d3remaster.py`).

Upscales the textures of your own Doom 3 installation and generates PBR (AO / roughness /
metalness) maps plus material overrides for `r_pbr 1`, and rebuilds the glass materials
(refraction, Fresnel reflection, frosted edges; `--no-glass` to keep them) and the liquids
(wet PBR, refraction, flow and interactive ripples; `--no-liquids` to keep them). See [docs/Remaster.md](../../docs/Remaster.md).

Never commit the generated output, and never share the generated folder as it is: it holds copies of
the game's own files. To share the mod, `--release <zip>` packs only the remastered textures plus our
own files (the tool, `COPYING.txt` and `mods/d3remaster`), and players run `install_d3remaster.bat`
(`--install`) to build the rest from their own copy of Doom 3. The tool is GPL v3 (`COPYING.txt`); our
mod content is CC BY-NC-SA 4.0. See [docs/Licensing.md](../../docs/Licensing.md).

As the last step the tool compresses the textures into the engine's image cache itself (`d3cache.py`,
no game launch) and packs the mod into `.pk4` files (`d3pack.py`, see docs/Remaster.md). `--no-pack`
keeps the mod loose and `--unpack` restores the loose files.

AI upscaling uses Real-ESRGAN (BSD-3-Clause, Xintao Wang et al., https://github.com/xinntao/Real-ESRGAN):
`esrgan.py` downloads the official weights into `tools/remaster/models/` on the first run and runs them
with onnxruntime-directml. The weights are not part of this repository.
