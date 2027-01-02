# Lens flares, lens dirt and the picture setup

## Lens flares and dirt

Strong lamps leave marks of the camera lens in the picture: faint mirrored ghosts and a ring, a bluish
sideways streak, and dust and smudges on the glass that light up near the lamp.

Only what glows by itself counts as a strong lamp: lamp panels, strips, screens and the sky. In a Doom 3
level no lit wall ever gets brighter than white, so going by brightness alone would either never trigger
or light up the whole room. The dark parts of the picture stay as they are: the lens light is laid over
the finished, graded picture with a screen blend, which can only add light near a lamp.

| Cvar | Default | Meaning |
|---|---|---|
| `r_vkLensFlare` | 0.5 | ghosts and ring, 0 = off |
| `r_vkLensStreak` | 0.6 | sideways streak, 0 = off |
| `r_vkLensDirt` | 0.6 | dust and smudges, 0 = off |
| `r_vkLensThreshold` | 0.7 | how strong a lamp must be; higher = fewer lamps |

All three at 0 skips every lens pass. Cost with any of them on: six small compute passes at half
resolution, about 50 texture reads per half resolution pixel, 8 MB of textures at 1080p. Estimated at
0.15 ms on an RTX 2060 at 1080p; not measured on a real card yet. Off in VR.

The settings are in the F10 menu, Video Options, next to bloom.

Where it lives: `neo/renderer/Vulkan/vk_post.cpp` (cvars, the passes `PP_LENS_MASK`, `PP_LENS_DOWN`,
`PP_LENS`, the dirt texture in `VK_Post_MakeLensDirt`), shaders `post_lens_mask.comp` (what counts as a
strong lamp) and `post_lens.comp` (ghosts, ring, streak, dirt). `post_tonemap.comp` adds the result
after the contrast grade.

## Picture setup

Console command `hdrSetup`, or the button "Picture Setup..." in the F10 menu, Video Options. It pauses
a single player game and leads through four steps, each with a test picture:

1. **HDR**: turns `r_vkHDROutput` on or off and says whether the monitor really gets HDR
   (`r_vkHDRActive`: 0 = normal picture, 1 = HDR10, 2 = scRGB).
2. **Brightest Light** (HDR only): a square at the highest signal with a cross at `r_vkHDRPeak`. Raise
   the value until the cross is gone.
3. **White** (HDR only): a white box at `r_vkHDRPaperWhite`.
4. **Darkness**: four near black boxes (3, 6, 12 and 24 of 255) for `r_gamma` and `r_brightness`.

On a monitor without HDR only steps 1 and 4 are offered. `hdrSetup darkness` opens it at a step.

Where it lives: `neo/framework/HDRSetup.cpp`. The square of step 2 is brighter than white, so it is
drawn by the present shader (`present_hdr.frag`, switched by `r_vkHDRTest`); the other pictures are
drawn like the HUD.
