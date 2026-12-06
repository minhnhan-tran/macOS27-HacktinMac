# macOS27-HacktinMac

macOS27-HacktinMac builds disk images of **macOS 27.2.1 (Golden Gate, `26B131`)** for x86_64 hardware using macOS 26 (Tahoe, `25G342`) donor components, OpenCore, compatibility patches, and [`macos27tool-runtime`](tools/macos27tool-runtime/).

Current active development targets **Mac Pro 7,1 (`macpro71`)** — an Intel PC booted with the `MacPro7,1` SMBIOS (`pipeline/profiles/macpro71.json`, `pipeline/sets/macpro71.txt`, `pipeline/assemblies/macpro71-26B131.json`).

## Mac Pro 7,1 (`macpro71`) Development Progress

### Proof Hardware (`pipeline/targets/macpro71.json`)

- **Board & CPU:** MSI B460M PRO, Intel Core i5-10400 (Comet Lake, AVX2)
- **GPU:** AMD Radeon RX 580 (Polaris) + Intel UHD 630 iGPU (`platform-id` `0300c89b` via WhateverGreen 1.7.1)
- **Networking & Audio:** Realtek 8168 Ethernet (`RealtekRTL8111` 3.0.0), Intel AX210 Wi-Fi ([`AirportItlwm`](https://github.com/minhnhan-tran/AirportItlwm) `2.7.115-alpha`) & Bluetooth ([`IntelBluetoothFirmware`](https://github.com/minhnhan-tran/IntelBluetoothFirmware) `2.6.2`, `IntelBTPatcher`, [`BlueToolFixup`](https://github.com/minhnhan-tran/BlueToolFixup-FixA2DP-BLE) `2.7.7`), Realtek ALC892 (`AppleALC` 1.9.8, `layout-id` 1)
- **Firmware & Support Kexts:** `VirtualSMC` 1.3.8, `CryptexFixup` 1.0.5 (`-crypt_force_avx`), `Lilu` 1.7.2, 9-port `UTBMap` / `USBToolBox` 1.2.0, 7 SSDTs, and `ResizeAppleGpuBars = 0`

> **Note:** `patches/opencore-macpro71` is built for an Intel PC using `MacPro7,1` SMBIOS, not real Mac hardware (its `VirtualSMC` conflicts with a real Mac's SMC).

### What Works

- **OpenCore & Pre-boot (`patches/opencore-macpro71` r5):** Boots Recovery and macOS 27 on Comet Lake with BIOS Re-Size BAR enabled (`ResizeAppleGpuBars = 0`), XCPM power management (Ivy Bridge `AppleIntelCPUPowerManagement*` kexts removed), board quirks, and PC device kexts.
- **Userspace Boot (`tools/macos27tool-runtime`):** Fixed the boot hang at `Finished power state transition to sleep` (`boot-1907`) caused by `logd` deadlocking on `m27_diag_init` before `os_log_set_client_type`.
- **WindowServer & AMD Polaris Metal (`patches/golden-gate-amd-metal-polaris` r1, `tools/tahoe-donors/cache-dylib` r10):** Fixed the lit-black-screen boot (`Failed to create MetalDevice`) by extracting Tahoe `25G342`'s `AMDMTLBronzeDriver`, `AMDShared`, and AMD shader compilers (`libSC`, `libAMDIL902`, `libGCNASM`) with corrected `__DATA` section numbering.
- **IconServices & Finder (`tools/macos27tool-runtime` `src/narrowret_extra.inc`):** Fixed blank icons and the ~170% CPU Finder loop by clearing upper bits on `_ISProcessIsRoot`'s `bool` return value (`SessionGetInfo` attribute bits in `eax` previously made `iconservicesagent` treat itself as root).
- **Dock & App Icons on RX 580 (`patches/golden-gate-native-metal-framebuffer` r1, `patches/golden-gate-metal-framebuffer` r18):** Added per-program native preloading in `/usr/lib/m27/native/` (`iconservicesagent`) and updated `libmetal-framebuffer.dylib` for non-Apple GPUs (`BronzeMtlDevice` hook, disabling memoryless render targets, shader-readable render targets, AIR 2.8+ texture reads, stripped `framebuffer_fetch_enable`/`arg_unused` attributes, and compile-time fallback). Verified on the MSI B460M PC: Dock and app icons render on the RX 580.

### Hardware Test Results (PC, `26B131`: CPU 2026-12-02, GPU retested 2026-12-03 on `0.5.14`)

Each feature was exercised on the MSI B460M PC (native `x86_64`, plus translated `arm64e` via `m27` for GPU subsystems) and its output checked against a reference, not just read from CPUID or the driver.

| Area | Result |
|---|---|
| CPU instruction sets | **Pass (19/19):** SSE4.1/4.2, POPCNT, LZCNT, BMI1/2, ADX, MOVBE, AES-NI, PCLMULQDQ, AVX, AVX2, FMA3, F16C, RDRAND, RDSEED, RDTSCP, CLFLUSHOPT. AVX-512, SHA, VAES and GFNI are not present on Comet Lake. |
| VT-x (Hypervisor.framework) | **Pass:** a real-mode guest runs and exits on `HLT` with the expected register value; EPT and unrestricted guest available. |
| CPU power management | **Pass:** turbo 4.2 GHz on 1 thread, 4.0 GHz all-core at 57 W, 3.66 GHz on 12 threads; cores reach C6 at idle; no thermal limit. |
| CPU throughput | 766 GFLOPS fp32 (AVX2 FMA), AES-128 12 GB/s per thread, Hyper-Threading +39%, memory read 38 GB/s. |
| Metal (RX 580, Metal 2, `x86_64` & `arm64e`) | **Pass:** `Mac2` / `Common1–3`, 8 GB VRAM, runtime MSL compile, 1M-float `vec_fma` (`Shared`/`Managed`/`Private` + blit), 64K-uint threadgroup reduction, `MTLArgumentEncoder` (Tier 1), 4x MSAA `BGRA8Unorm` + `Depth32Float` render/resolve, `RGBA16Float` HDR + blend, ~3.0 TFLOPS fp32, 42 Gpixel/s fill. |
| Metal framebuffer fetch (`libmetal-framebuffer.dylib`) | **Pass:** `fb-check/probe` (`METAL_FRAMEBUFFER_PROBE=1`, `native 1`) passes **360/360** cases (`failures=0`), `llvmcheck` loads `libLLVM.dylib`, and `shader-check` live `Apple r18` / texture-read / constant-read checks pass. |
| Metal Performance Shaders / Core Image | **Pass:** SGEMM 2048 at 3.36 TFLOPS, 2048² Gaussian blur in 1.7 ms, and Metal-backed `CIContext` (`CIGaussianBlur` + `CILanczosScaleTransform`) rendering to `IOSurface`-backed `CVPixelBuffer` (`x86_64` & `arm64e`). |
| VRAM / PCIe / Clocks | **Pass:** PCIe x16, 195 GB/s VRAM, 14 GB/s upload/download, core clock scales `320 → 1202 MHz`, `GFX`/`Compute0`/`sDMA0`/`UVDDec`/`VCE` active, `recoveryCount = 0`, 0 `WindowServer`/kernel/MTLCompiler GPU errors. |
| Display & GPU audio | **Pass:** `T2721Q` 2560×1440 at 75 Hz, 30-bit colour (`ARGB2101010`), plus `AppleGFXHDA` HDMI 2ch 48 kHz default audio output. |
| Hardware video encode (`x86_64` & `arm64e`) | **Pass (VCE, `RequireHardwareAcceleratedVideoEncoder`):** H.264 720p `30/30` frames (`HW=1`, 226–257 fps) and HEVC 720p `30/30` frames (`HW=1`, 232–298 fps) with zero VCE IRQ stalls. |
| Hardware video decode (`x86_64` & `arm64e`) | **Pass (UVD, `RequireHardwareAcceleratedVideoDecoder`):** H.264 720p `30/30` frames (`HW=1`, 430–607 fps) and HEVC 720p `30/30` frames (`HW=1`, 332–667 fps). `VTIsHardwareDecodeSupported`: H.264/HEVC `YES`, VP9/AV1 `NO`. |
| OpenGL (`x86_64` & `arm64e`) | **Pass (`CGL` Core 4.1, `kCGLPFANoRecovery`):** `AMD Radeon RX 580 OpenGL Engine` (`4.1 ATI-7.0.1`), offscreen FBO + GLSL 410 render & `glReadPixels` exact. |
| OpenCL (`x86_64` & `arm64e`) | **Pass (`OpenCL 1.2`, `3425AMD`):** `AMD Radeon RX 580 Compute Engine` (`clBuildProgram` `err=0`) passes 64K int kernel (`x86_64` & `arm64e`), 1M float32 FMA + `native_sin`/`native_sqrt`, 64K `__local` workgroup reduction, and 2D `image2d_t` read/write (`Intel i5-10400` CPU OpenCL 1.2 also `err=0`). |

Note on `PerformanceStatistics` `"Total Power(W)"`: Apple's `AMDRadeonX4100HWLibs.kext` (`_PhwPolaris10_GetCurrentPower`) reads Polaris10's `PPSMC_MSG_GetCurrPkgPwr` (`0x282`) response in Q8.8 fixed-point Watts (`Watts × 256`), whereas `AMDRadeonX4000.kext` (`AMDRadeonX4000_AMDHardware::publishPMStatistics`) divides that raw value by `100` instead of `256`, inflating every reported reading by **`2.56×`** (e.g. `99–101 W` reported at idle ≈ `39 W` actual; `344–407 W` reported under load ≈ `134–159 W` actual). This is strictly a telemetry scaling bug — the RX 580 SMU's hardware power/thermal limits operate in real Watts.

### Remaining Work

- **Release promotion:** `pipeline/profiles/macpro71.json` is still marked `"release": false` while end-to-end validation continues.
- **Hardware validation on PC:** Full verification across fresh installs for `golden-gate-amd-metal-polaris`, `golden-gate-native-metal-framebuffer`, peripherals (Ethernet, AX210 Wi-Fi/`AirportItlwm`, Bluetooth, ALC892 audio, USB port map), and desktop/Metal apps beyond `iconservicesagent`.
- **Analog audio (Realtek ALC892):** recipe `golden-gate-applehda` (macpro71 pack) installs Apple's own AppleHDA.kext 600.2 (from the macOS 26.0 beta 1 Kernel Debug Kit, Apple-signed, not OCLP's copy) and relinks the System kernel collection with it, so AppleALC layout 1 brings back line out, headphones, line in and the microphone without OCLP root patching (issue #17).
- **RX 580 media, OpenGL, and OpenCL acceleration:** recipe `golden-gate-amd-media-gl` (macpro71 pack) gives hardware H.264/HEVC encode and decode, the accelerated OpenGL renderer, and (since r3) OpenCL GPU compute via Tahoe `25G342`'s `3425AMD` compiler stack, `CVMServer`, and LaunchAgents; booted on the PC on 2026-12-02/03 it works. The first hardware encode of each boot previously stalled about 3 minutes because AMDSupport skipped rewriting the VCE interrupt enable that is lost at boot; r2 fixes that in the System kernel collection, proven on the PC with the same edit made by hand. It is not validated from a built image yet (see its README).
- **Release provenance:** Record the source commit in `native_metal_framebuffer`'s `build.json` for `pipeline/release-cut`.

See [CHANGELOG.md](CHANGELOG.md) for the full revision history.

## Credits

Built on [OpenCore Legacy Patcher](https://github.com/dortania/OpenCore-Legacy-Patcher),
[OpenCore](https://github.com/acidanthera/OpenCorePkg),
[Lilu](https://github.com/acidanthera/Lilu),
[MacKernelSDK](https://github.com/acidanthera/MacKernelSDK),
[MetallibSupportPkg](https://github.com/dortania/MetallibSupportPkg),
[Apple's XNU sources](https://github.com/apple-oss-distributions/xnu) and
[QEMU](https://www.qemu.org/). Each tool's NOTICE.md lists the third-party source it carries.

This product includes software developed by Dortania and the OpenCore Legacy
Patcher contributors.

## License

Original code is available under the [MIT license](LICENSE). Third-party code and
Apple components keep their own terms; see [NOTICE.md](NOTICE.md).
