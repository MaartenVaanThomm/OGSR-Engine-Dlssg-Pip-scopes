# HDR10 output

*Written by Claude Opus 5.6.*

Branch `cop-ee-look`. Off by default; without it the engine draws straight to an 8-bit back buffer as before. HDR has to be turned on in Windows for the display, otherwise the picture stays SDR and the log says so. Tools that turn SDR into HDR (AutoHDR in ReShade, RTX HDR) must be off.

| Command | Default | Values |
|---|---|---|
| `r_hdr` | `0` | 1 = HDR10 output, after `vid_restart` or a restart of the game |
| `r_hdr_white` | `225` | white of the scene in nits. Everything that SDR can show keeps its place relative to it |
| `r_hdr_peak` | `1000` | the brightest point in nits, the one the display can show in a small window |
| `r_hdr_ui` | `200` | white of the interface, menus and videos in nits |
| `r_hdr_highlights` | `1` | strength of everything above white. 1 continues the curve without a bend, 0 = cut off as in SDR |
| `r_hdr_sky` | `1` | strength of the sun and of the bright sky around it, which have no brightness of their own in the textures |

## How it works

With HDR `rt_base` is a texture in 16-bit floats instead of the back buffer. The scene, the interface, menus, loading screens and videos are drawn to it with the same blending as in SDR, so 1 is white of the interface and the gamma is 2.2. At the end of the frame `CRenderTarget::phase_hdr_output` converts it to HDR10 (`hdr_output.ps`).

The lights are already brighter than white in the 16-bit scene, up to 9 times in values of the screen for lamps. The shaders of OGSR cut them off after the tone curve. A shader pack that wants to show them gets two constants:

- `hdr_setup`: `x` is the brightest point compared to white and 0 without HDR, `y` and `z` are `r_hdr_highlights` and `r_hdr_sky`, `w` is the bend of a logarithm that ends at the brightest point.
- `hdr_screen`: `x` is what the last pass of the scene (`postprocess.ps`) has to multiply its result by, because 1 is white of the interface there.

Without such shaders `r_hdr 1` shows the SDR scene at the brightness of the interface.

Screenshots and pictures of saved games are written in SDR. The ReShade addon of the engine does not run effects before the interface with HDR, ReShade applies them to the finished frame.
