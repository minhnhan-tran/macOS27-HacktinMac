# golden-gate-amd-media-gl

Gives the macpro71 PC's AMD Polaris GPU (here an RX 580) hardware H.264/HEVC encode and decode through VideoToolbox,
and an accelerated OpenGL renderer, on Golden Gate 26B131. It installs Tahoe 25G342's AMD VA drivers and GL shader
compiler, cut out of Tahoe's x86_64h dyld cache, and the GL driver relabelled from x86_64h to x86_64.
Pack `macpro71` only (`requires.gpu` amd-polaris); never on an Ivy Bridge image (the code uses AVX2/BMI).

## Root cause

On the PC (2026-12-02, `README.md` Hardware Test Results), Metal works but:

- **Hardware video encode/decode fail.** VideoToolbox lists the `.gva` H.264/HEVC encoders and the accelerator
  publishes `IOGVACodec` `AMDU6V3` and `IOVARendererID`, but encoder creation returns `-12903` (VideoToolbox logs
  `-12908`, encoder not found) and decoder creation `-12913` (H.264) / `1` (HEVC). The extensions base layer's
  `AMDRadeonVADriver2.bundle` and `AMDRadeonVADriver.bundle` have an empty `Contents/MacOS/`: Tahoe keeps their code in
  its own shared cache, the same gap golden-gate-amd-metal-polaris fills for Metal.
- **OpenGL is software only.** The only renderer is the Apple Software Renderer; accelerated pixel formats return
  `kCGLBadPixelFormat` (10002). The extensions layer's `AMDRadeonX4000GLDriver` (the accelerator's `IOGLBundleName`)
  is an x86_64h-only image, and 27's dyld refuses it: `incompatible architecture (have 'x86_64h', need 'x86_64')`. With
  that relabelled, the driver crashes in `_glrATI_SI_SCInit`, because it links `ATIRadeonX4000SCLib.dylib` from its
  own `Contents/MacOS/`, which also exists only in Tahoe's cache.

## How it works

`make` builds row `amd_media_gl`:

| File on System | From | What |
|---|---|---|
| `System/Library/Extensions/AMDRadeonVADriver2.bundle/Contents/MacOS/AMDRadeonVADriver2` | cut from `tahoe_os_cache_x86_64h` | VideoToolbox (AppleGVA) H.264/HEVC encode and decode driver |
| `System/Library/Extensions/AMDRadeonVADriver.bundle/Contents/MacOS/AMDRadeonVADriver` | cut from `tahoe_os_cache_x86_64h` | AMD's first VA driver |
| `System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/AMDRadeonX4000GLDriver` | `tahoe_extensions_donors`, relabelled | the OpenGL driver; only the Mach-O header's CPU subtype changes (`x86_64h` -> `x86_64`) |
| `System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/ATIRadeonX4000SCLib.dylib` | cut from `tahoe_os_cache_x86_64h` | the GL driver's shader compiler |

The three cut images go through [tools/cache-dylib](../../tools/cache-dylib/README.md) r10 and `check.py --cpu
haswell`. The relabel is the convention golden-gate-amd-metal-polaris already relies on: the code needs a Haswell-class
CPU, which the macpro71 pack guarantees, so the header claim only has to stop dyld refusing it. Every file is signed ad
hoc.

The kc-hook refuses a System without the three bundles, then installs the files root:wheel 0755, restricted. It runs
after golden-gate-amd-metal-polaris and before golden-gate-native-metal-framebuffer.

## Build

    patches/golden-gate-amd-media-gl/make store/artifacts/amd-media-gl-25G342-r1

prints the row hash (without `build.json`); a remake from the same inputs matches.

## Verify

On the PC after install: the four files exist and are x86_64; a VideoToolbox session with
`RequireHardwareAcceleratedVideoEncoder` / `...Decoder` is created for H.264 and HEVC and reports hardware in use;
`CGLChoosePixelFormat` with `kCGLPFAAccelerated` succeeds and `GL_RENDERER` is `AMD Radeon RX 580 OpenGL Engine`.

## Validation

NEEDS VALIDATION: not booted. Proven per process only: on the PC (26B131) with the same four files loaded through
`DYLD_LIBRARY_PATH`, hardware H.264 / HEVC encode ran at 123 / 154 fps (1080p, hardware encoder in use), hardware
decode at 663 / 417 fps with the decoded image matching the source, and OpenGL gave `AMD Radeon RX 580 OpenGL
Engine` (4.1 ATI-7.1.8), with GLSL compile and draw correct. Whether the system-wide install loads them in
VTEncoderXPCService, WindowServer and apps only a boot shows.

## Revisions
- r1 2026-12-02 Initial (product, not validated): Tahoe 25G342's AMDRadeonVADriver2, AMDRadeonVADriver and ATIRadeonX4000SCLib from the x86_64h cache, and the extensions layer's AMDRadeonX4000GLDriver relabelled x86_64, from row amd_media_gl, macpro71 pack.
