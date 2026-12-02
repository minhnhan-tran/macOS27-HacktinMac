# macOS27-HacktinMac

macOS27-HacktinMac builds disk images of **macOS 27.2.1 (Golden Gate, `26B131`)** for x86_64 hardware using macOS 26 (Tahoe, `25G342`) donor components, OpenCore, compatibility patches, and [`macos27tool-runtime`](tools/macos27tool-runtime/).

Current active development targets **Mac Pro 7,1 (`macpro71`)** — an Intel PC booted with the `MacPro7,1` SMBIOS (`pipeline/profiles/macpro71.json`, `pipeline/sets/macpro71.txt`, `pipeline/assemblies/macpro71-26B131.json`).

## Mac Pro 7,1 (`macpro71`) Development Progress

### Proof Hardware (`pipeline/targets/macpro71.json`)

- **Board & CPU:** MSI B460M PRO, Intel Core i5-10400 (Comet Lake, AVX2)
- **GPU:** AMD Radeon RX 580 (Polaris) + Intel UHD 630 iGPU (`platform-id` `0300c89b` via WhateverGreen 1.7.1)
- **Networking & Audio:** Realtek 8168 Ethernet (`RealtekRTL8111` 3.0.0), Intel AX210 Wi-Fi (`itlwm` 2.3.0 via HeliPort) & Bluetooth (`IntelBluetoothFirmware` 2.4.0, `IntelBTPatcher`, `BlueToolFixup`), Realtek ALC892 (`AppleALC` 1.9.8, `layout-id` 1)
- **Firmware & Support Kexts:** `VirtualSMC` 1.3.8, `CryptexFixup` 1.0.5 (`-crypt_force_avx`), `Lilu` 1.7.2, 9-port `UTBMap` / `USBToolBox` 1.2.0, 7 SSDTs, and `ResizeAppleGpuBars = 0`

> **Note:** `patches/opencore-macpro71` is built for an Intel PC using `MacPro7,1` SMBIOS, not real Mac hardware (its `VirtualSMC` conflicts with a real Mac's SMC).

### What Works

- **OpenCore & Pre-boot (`patches/opencore-macpro71` r5):** Boots Recovery and macOS 27 on Comet Lake with BIOS Re-Size BAR enabled (`ResizeAppleGpuBars = 0`), XCPM power management (Ivy Bridge `AppleIntelCPUPowerManagement*` kexts removed), board quirks, and PC device kexts.
- **Userspace Boot (`tools/macos27tool-runtime`):** Fixed the boot hang at `Finished power state transition to sleep` (`boot-1907`) caused by `logd` deadlocking on `m27_diag_init` before `os_log_set_client_type`.
- **WindowServer & AMD Polaris Metal (`patches/golden-gate-amd-metal-polaris` r1, `tools/tahoe-donors/cache-dylib` r10):** Fixed the lit-black-screen boot (`Failed to create MetalDevice`) by extracting Tahoe `25G342`'s `AMDMTLBronzeDriver`, `AMDShared`, and AMD shader compilers (`libSC`, `libAMDIL902`, `libGCNASM`) with corrected `__DATA` section numbering.
- **IconServices & Finder (`tools/macos27tool-runtime` `src/narrowret_extra.inc`):** Fixed blank icons and the ~170% CPU Finder loop by clearing upper bits on `_ISProcessIsRoot`'s `bool` return value (`SessionGetInfo` attribute bits in `eax` previously made `iconservicesagent` treat itself as root).
- **Dock & App Icons on RX 580 (`patches/golden-gate-native-metal-framebuffer` r1, `patches/golden-gate-metal-framebuffer` r18):** Added per-program native preloading in `/usr/lib/m27/native/` (`iconservicesagent`) and updated `libmetal-framebuffer.dylib` for non-Apple GPUs (`BronzeMtlDevice` hook, disabling memoryless render targets, shader-readable render targets, AIR 2.8+ texture reads, stripped `framebuffer_fetch_enable`/`arg_unused` attributes, and compile-time fallback). Verified on the MSI B460M PC: Dock and app icons render on the RX 580.

### Hardware Test Results (PC, 2026-12-02, `26B131`)

Each feature was exercised by a native x86_64 test and its result checked against a CPU reference, not just read from CPUID or the driver.

| Area | Result |
|---|---|
| CPU instruction sets | **Pass (19/19):** SSE4.1/4.2, POPCNT, LZCNT, BMI1/2, ADX, MOVBE, AES-NI, PCLMULQDQ, AVX, AVX2, FMA3, F16C, RDRAND, RDSEED, RDTSCP, CLFLUSHOPT. AVX-512, SHA, VAES and GFNI are not present on Comet Lake. |
| VT-x (Hypervisor.framework) | **Pass:** a real-mode guest runs and exits on `HLT` with the expected register value; EPT and unrestricted guest available. |
| CPU power management | **Pass:** turbo 4.2 GHz on 1 thread, 4.0 GHz all-core at 57 W, 3.66 GHz on 12 threads; cores reach C6 at idle; no thermal limit. |
| CPU throughput | 766 GFLOPS fp32 (AVX2 FMA), AES-128 12 GB/s per thread, Hyper-Threading +39%, memory read 38 GB/s. |
| Metal (RX 580, Metal 2) | **Pass:** runtime MSL compile, compute (exact results), ~3.0 TFLOPS fp32, triangle + 4x MSAA rendering, texture sampling, 42 Gpixel/s fill. |
| Metal Performance Shaders / Core Image | **Pass:** SGEMM 2048 at 3.36 TFLOPS (matches a CPU double reference), 2048² Gaussian blur in 1.7 ms. |
| VRAM / PCIe | **Pass:** 195 GB/s VRAM, 14 GB/s upload and download with correct readback. |
| Display | 2560×1440 at 75 Hz, 30-bit colour on the RX 580. |
| Hardware video encode | **Fail:** the H.264/HEVC `.gva` encoders are listed, but creating either returns `-12903`/`-12908` (no encoder found); encoding falls back to software. |
| Hardware video decode | **Fail:** H.264/HEVC report hardware support, but requiring hardware returns `-12913` (H.264) / `1` (HEVC); software decode is used (811 fps H.264, 2168 fps HEVC at 1080p). |
| OpenGL | **Fail (software only):** the only renderer is the Apple Software Renderer (GL 4.1); accelerated pixel formats return `kCGLBadPixelFormat` (10002). |

The driver's `PerformanceStatistics` reports an implausible "Total Power" (344–407 W) for the RX 580.

### Remaining Work

- **Release promotion:** `pipeline/profiles/macpro71.json` is still marked `"release": false` while end-to-end validation continues.
- **Hardware validation on PC:** Full verification across fresh installs for `golden-gate-amd-metal-polaris`, `golden-gate-native-metal-framebuffer`, peripherals (Ethernet, AX210 Wi-Fi/HeliPort, Bluetooth, ALC892 audio, USB port map), and desktop/Metal apps beyond `iconservicesagent`.
- **RX 580 media and OpenGL acceleration:** recipe `golden-gate-amd-media-gl` (macpro71 pack) gives hardware H.264/HEVC encode and decode, and the accelerated OpenGL renderer; booted on the PC on 2026-12-02 it works. The first hardware encode of each boot stalled about 3 minutes because AMDSupport skipped rewriting the VCE interrupt enable that is lost at boot; r2 fixes that in the System kernel collection, proven on the PC with the same edit made by hand. It is not validated from a built image yet (see its README).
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
