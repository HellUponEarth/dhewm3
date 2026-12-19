# d3remaster

Upscales the textures of your own Doom 3 installation and generates PBR (AO / roughness /
metalness) maps plus material overrides for `r_pbr 1`, and rebuilds the glass materials
(refraction, Fresnel reflection, frosted edges; `--no-glass` to keep them) and the liquids
(wet PBR, refraction, flow and interactive ripples; `--no-liquids` to keep them). See [docs/Remaster.md](../../docs/Remaster.md).

Never commit or share the generated output: it is derived from copyrighted game data.

AI upscaling uses Real-ESRGAN (BSD-3-Clause, Xintao Wang et al., https://github.com/xinntao/Real-ESRGAN):
`esrgan.py` downloads the official weights into `tools/remaster/models/` on the first run and runs them
with onnxruntime-directml. The weights are not part of this repository.
