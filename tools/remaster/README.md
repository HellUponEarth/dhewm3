# d3remaster

Upscales the textures of your own Doom 3 installation and generates PBR (AO / roughness /
metalness) maps plus material overrides for `r_pbr 1`, and rebuilds the glass materials
(refraction, Fresnel reflection, frosted edges; `--no-glass` to keep them) and the liquids
(wet PBR, refraction, flow and interactive ripples; `--no-liquids` to keep them). See [docs/Remaster.md](../../docs/Remaster.md).

Never commit the generated output, and never share the generated folder as it is: it holds copies of
the game's own files. To share the mod, `--release <zip>` packs only the remastered textures plus our
own files (the tool, `COPYING.txt` and `mods/d3remaster`), and players run `install_d3remaster.bat`
(`--install`) to build the rest from their own copy of Doom 3. The tool is GPL v3 (`COPYING.txt`); our
mod content is CC BY-NC-SA 4.0. See [docs/Licensing.md](../../docs/Licensing.md).

As the last step the tool packs the mod into `.pk4` files with a compressed image cache built by the
engine (`d3pack.py`, see docs/Remaster.md). `--engine <dhewm3.exe>` names the engine once if it isn't
next to the game, `--no-pack` keeps the mod loose and `--unpack` restores the loose files.

AI upscaling uses Real-ESRGAN (BSD-3-Clause, Xintao Wang et al., https://github.com/xinntao/Real-ESRGAN):
`esrgan.py` downloads the official weights into `tools/remaster/models/` on the first run and runs them
with onnxruntime-directml. The weights are not part of this repository.
