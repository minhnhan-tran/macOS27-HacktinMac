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

### Remaining Work

- **Release promotion:** `pipeline/profiles/macpro71.json` is still marked `"release": false` while end-to-end validation continues.
- **Hardware validation on PC:** Full verification across fresh installs for `golden-gate-amd-metal-polaris`, `golden-gate-native-metal-framebuffer`, peripherals (Ethernet, AX210 Wi-Fi/HeliPort, Bluetooth, ALC892 audio, USB port map), and desktop/Metal apps beyond `iconservicesagent`.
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
