# macOS27-HacktinMac

macOS27-HacktinMac builds disk images of **macOS 27.2.1 (Golden Gate, `26B131`)** for x86_64 hardware using macOS 26 (Tahoe, `25G342`) donor components, OpenCore, compatibility patches, and [`macos27tool-runtime`](tools/macos27tool-runtime/).

Current active development targets **Mac Pro 7,1 (`macpro71`)** — an Intel PC booted with the `MacPro7,1` SMBIOS (`pipeline/profiles/macpro71.json`, `pipeline/sets/macpro71.txt`, `pipeline/assemblies/macpro71-26B131.json`).

## Screenshots (PC, 2026-12-08 to 12-10, `26B131`)

Serial numbers, MAC addresses and device names are blacked out in the System Report screenshots; macOS itself hides the Wi-Fi network names.

| About This Mac | System Report → Wi-Fi | System Report → Bluetooth |
|---|---|---|
| <img src="docs/images/m27pc/about.png" alt="About This Mac: Mac Pro, 2.9 GHz 6-core Intel Core i5, 16 GB 2667 MHz DDR4, macOS Golden Gate 27.2.1" width="200"> | <img src="docs/images/m27pc/sysreport-wifi.png" alt="System Report Wi-Fi: Intel 0x8086 0x24, itlwm 2.7.115, connected 802.11ac on channel 36" width="320"> | <img src="docs/images/m27pc/sysreport-bluetooth.png" alt="System Report Bluetooth: State On, THIRD_PARTY_DONGLE, firmware v13719, AirPods 4 paired" width="320"> |

**System Report → Graphics/Displays** (2026-12-10): AMD Radeon RX 580, 8 GB, Metal 2, 2560 × 1440 at 60 Hz with 30-bit colour:

<img src="docs/images/m27pc/sysreport-graphics.png" alt="System Report Graphics/Displays: AMD Radeon RX 580, PCIe x16, 8 GB VRAM, vendor 0x1002, device 0x67df, Metal 2; display T2721Q at 2560 x 1440 @ 60 Hz, 30-bit colour (ARGB2101010), main display" width="640">

**[HackinMac Tool](https://github.com/minhnhan-tran/HackinMac-Tool)** (1.39.3, home page on the PC):

<img src="docs/images/m27pc/hackinmac-tool.png" alt="HackinMac Tool home page: macOS 27.2.1 (26B131) on MacPro7,1, i5-10400, 16 GB DDR4, RX 580 8 GB, NVMe/SATA storage, OpenCore REL-108-2026-09-27, 13 non-Apple kexts" width="450">

**AirDrop** (on the PC, 2026-12-09):

<img src="docs/images/m27pc/airdrop.png" alt="AirDrop on the PC (macOS 27.2.1, 26B131)" width="300">

## Mac Pro 7,1 (`macpro71`) Development Progress

### Proof Hardware (`pipeline/targets/macpro71.json`)

- **Board & CPU:** MSI B460M PRO, Intel Core i5-10400 (Comet Lake, AVX2)
- **GPU:** AMD Radeon RX 580 (Polaris) + Intel UHD 630 iGPU (`platform-id` `0300c89b` via WhateverGreen 1.7.1)
- **Networking & Audio:** Realtek 8168 Ethernet (`RealtekRTL8111` 3.0.0), Intel AX210 Wi-Fi ([`AirportItlwm`](https://github.com/minhnhan-tran/AirportItlwm) `2.7.115-alpha`) & Bluetooth ([`IntelBluetoothFirmware`](https://github.com/minhnhan-tran/IntelBluetoothFirmware) with `IntelBTPatcher` `2.6.4` on the PC (the image still pins `2.4.0`), [`BlueToolFixup`](https://github.com/minhnhan-tran/BlueToolFixup-FixA2DP-BLE) `2.7.7`), Realtek ALC892 (`AppleALC` 1.9.8, `layout-id` 1)
- **Firmware & Support Kexts:** `VirtualSMC` 1.3.8, `CryptexFixup` 1.0.5 (`-crypt_force_avx`), `Lilu` 1.7.2, 9-port `UTBMap` / `USBToolBox` 1.2.0, 7 SSDTs, and `ResizeAppleGpuBars = 0`

> **Note:** `patches/opencore-macpro71` is built for an Intel PC using `MacPro7,1` SMBIOS, not real Mac hardware (its `VirtualSMC` conflicts with a real Mac's SMC).

### What Works

- **OpenCore & Pre-boot (`patches/opencore-macpro71` r5):** Boots Recovery and macOS 27 on Comet Lake with BIOS Re-Size BAR enabled (`ResizeAppleGpuBars = 0`), XCPM power management (Ivy Bridge `AppleIntelCPUPowerManagement*` kexts removed), board quirks, and PC device kexts.
- **Userspace Boot (`tools/macos27tool-runtime`):** Fixed the boot hang at `Finished power state transition to sleep` (`boot-1907`) caused by `logd` deadlocking on `m27_diag_init` before `os_log_set_client_type`.
- **WindowServer & AMD Polaris Metal (`patches/golden-gate-amd-metal-polaris` r1, `tools/tahoe-donors/cache-dylib` r10):** Fixed the lit-black-screen boot (`Failed to create MetalDevice`) by extracting Tahoe `25G342`'s `AMDMTLBronzeDriver`, `AMDShared`, and AMD shader compilers (`libSC`, `libAMDIL902`, `libGCNASM`) with corrected `__DATA` section numbering.
- **IconServices & Finder (`tools/macos27tool-runtime` `src/narrowret_extra.inc`):** Fixed blank icons and the ~170% CPU Finder loop by clearing upper bits on `_ISProcessIsRoot`'s `bool` return value (`SessionGetInfo` attribute bits in `eax` previously made `iconservicesagent` treat itself as root).
- **Dock & App Icons on RX 580 (`patches/golden-gate-native-metal-framebuffer` r1, `patches/golden-gate-metal-framebuffer` r18):** Added per-program native preloading in `/usr/lib/m27/native/` (`iconservicesagent`) and updated `libmetal-framebuffer.dylib` for non-Apple GPUs (`BronzeMtlDevice` hook, disabling memoryless render targets, shader-readable render targets, AIR 2.8+ texture reads, stripped `framebuffer_fetch_enable`/`arg_unused` attributes, and compile-time fallback). Verified on the MSI B460M PC: Dock and app icons render on the RX 580.

### Hardware Test Results (PC, `26B131`: CPU 2026-12-02, GPU retested 2026-12-03 on `0.5.14`; full system retest 2026-12-07 on a fresh `0.6.10` install)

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
| CPU sustained load (2026-12-07) | **Pass:** 12 threads × 20 s SHA-256 at 4.0 GHz all-core, 35 W package, no thermal limit, every worker finished; all-thread rate 5.4× one thread (6 cores + Hyper-Threading). No panic or machine-check reports. |
| GPU stress (2026-12-07) | **Pass:** 180 s Metal compute at 99% busy: 961 passes, every result bit-identical to the first (0 mismatches, 0 command-buffer errors), steady 1.48–1.49 TFLOPS from start to finish; 512 MB VRAM copy 195 GB/s. 43 → 77 °C, fan 0 → 1705 RPM (40%), core 1316–1336 MHz. `WindowServer` stayed up, no GPU kernel messages or crash reports. The `Memory Clock` statistic reads 300 MHz throughout (195 GB/s needs full clock, so the statistic is wrong); `Total Power` reads 123 → 408 W, i.e. about 48 → 159 W (see the note below). |
| Disks (2026-12-07) | **Pass:** SMART Verified on all disks; raw sequential read (read-only) WD SN500G NVMe 2349 MB/s (1 GB file write 1802 MB/s with `fsync`), DM F5 SATA SSD 248 MB/s, WD5000LPCX HDD 92 MB/s, USB stick 95 MB/s; only the usual boot-time APFS volume-group messages. |
| Ethernet (2026-12-07) | **Pass:** 1000baseT full duplex, 0% loss, 0.44 ms to the gateway, 22 ms to the internet; 105 Mbit/s down, 71 Mbit/s up. |
| Wi-Fi (AX210, `AirportItlwm` 2.7.115, 2026-12-07) | **Partial:** connects and gets DHCP, 0% loss over 20 pings, upload 97.5 Mbit/s; **large downloads stall** (15 MB in 40 s, or 0 bytes, while the same file over Ethernet runs at 105 Mbit/s). Not root-caused yet. |
| Bluetooth (Intel `8087:0032`, 2026-12-07) | **Pass after the first boot:** On, `THIRD_PARTY_DONGLE`, firmware v13719, `bluetoothExternalDongleFailed` `%00`, no controller set-up errors. On the first boot after Setup Assistant it stayed off: one unanswered HCI command (`Read Stored Keys failed STATUS 701`) sets the dongle-failed flag and bluetoothd falls back to a non-existent internal module until the next reboot (issue #21; workaround in the issue). AirPods 4 pairing and audio tested 2026-12-08. |
| Continuity (2026-12-09) | **AirDrop: Pass, both directions** (the earlier `sharingd` receive crashes are issue #22). **Universal Clipboard: Pass, both directions.** **Continuity Camera: Pass, wireless and wired, on the PC only** (not in the image yet), after two fixes: (1) the Intel USB controller reports LE advertisements without a channel, so `bluetoothd` tags them channel 40 and `nearbyd` drops them, and the iPhone never counts as nearby; the `com.zxystd.ibtchanfix` boot daemon patches both daemons, with IntelBTPatcher 2.6.4. (2) A Mac with no built-in camera shows Continuity Camera only after onboarding completes; connecting the iPhone over USB once completes it, and wireless then works. **Handoff: Pass.** Not tested yet: Universal Control, Sidecar, iPhone Mirroring. |
| iServices (2026-12-09) | **Pass:** iMessage, FaceTime and iCloud work on the PC with the `MacPro7,1` identity. **App Store: Pass** (2026-12-10, runtime 0.6.28): signs in and opens app pages (Xcode, Keynote) without crashing; installing an app is not tested yet. The crash on opening an app's page (`swift_retain(0x2)`) was the runtime not converting a native `(String?, String?)?` result. |
| Location services (2026-12-10, runtime 0.6.39) | **Pass:** `LocationServicesEnabled = 1`; `locationd` (up since boot) gets Wi-Fi fixes at about 52 m accuracy (25 fixes delivered in 80 min), and Weather and the country lookup are authorized. No crash reports for any location process. Find My's crowd-sourced sightings are not forwarded yet (see Remaining Work). |
| Find My agents (2026-12-10, runtime 0.6.39) | **Pass (crashes fixed):** `searchpartyuseragent` and `findmylocateagent` no longer crash at boot. Over 30 min with Find My open, `searchpartyuseragent` kept one pid and no crash reports were written. `findmylocateagent` is still killed by jetsam (see Remaining Work). |
| Built-in apps (2026-12-10, runtime 0.6.28) | **55 of 65 pass, 2 crash, 8 skipped:** every app in `/System/Applications` and Utilities opened and driven like a user (menus, sidebar clicks, arrow keys, Cmd-1/2/3, one content click). **Freeform** and **Reminders** crashed (both fixed since: 0.6.33/0.6.35 and 0.6.37), and the background agent `findmylocateagent` crashed 9 times (fixed in 0.6.39, see below). Full table: [docs/app-sweep-2026-12-10.md](docs/app-sweep-2026-12-10.md). |

Note on `PerformanceStatistics` `"Total Power(W)"`: Apple's `AMDRadeonX4100HWLibs.kext` (`_PhwPolaris10_GetCurrentPower`) reads Polaris10's `PPSMC_MSG_GetCurrPkgPwr` (`0x282`) response in Q8.8 fixed-point Watts (`Watts × 256`), whereas `AMDRadeonX4000.kext` (`AMDRadeonX4000_AMDHardware::publishPMStatistics`) divides that raw value by `100` instead of `256`, inflating every reported reading by **`2.56×`** (e.g. `99–101 W` reported at idle ≈ `39 W` actual; `344–407 W` reported under load ≈ `134–159 W` actual). This is strictly a telemetry scaling bug — the RX 580 SMU's hardware power/thermal limits operate in real Watts.

### Remaining Work

- **Release promotion (#7):** `pipeline/profiles/macpro71.json` is still `"release": false` until the items below pass end to end from a built image (#3). The 22 recipes that need validation or an owner waiver are listed in [docs/release-waivers-macpro71.md](docs/release-waivers-macpro71.md).
- **Hardware validation on PC (#3):** CPU, GPU, disks and Ethernet passed on the 2026-12-07 fresh install, and Continuity (AirDrop, Universal Clipboard, Continuity Camera, Handoff) and iServices (iMessage, FaceTime, iCloud, App Store) on 2026-12-09/10. The crashes found by the [built-in app sweep](docs/app-sweep-2026-12-10.md) (Freeform, Reminders, and the `findmylocateagent` / `searchpartyuseragent` agents) are fixed; the agents' jetsam kills are listed under Find My below. Still open: the Wi-Fi download stall, Bluetooth on the first boot (#21), the USB port map (#16), desktop/Metal apps beyond `iconservicesagent`, and Universal Control, Sidecar and iPhone Mirroring (#14).
- **First boot (#20):** Setup Assistant can stop at the Language pane with Next disabled after a fresh install.
- **Continuity Camera in the build (#13):** Continuity Camera works on the PC with Bluetooth kexts built from the forks [`minhnhan-tran/IntelBluetoothFirmware`](https://github.com/minhnhan-tran/IntelBluetoothFirmware) (IntelBTPatcher 2.6.4 and IntelBluetoothFirmware 2.5.0; `75cfdc1e`) and [`minhnhan-tran/BlueToolFixup-FixA2DP-BLE`](https://github.com/minhnhan-tran/BlueToolFixup-FixA2DP-BLE) (BlueToolFixup 2.7.7; `79a7d6f4`), plus the boot daemon `/usr/local/libexec/ibt-chanfix` (`com.zxystd.ibtchanfix`). The image pins upstream builds instead: IntelBluetoothFirmware/IntelBTPatcher 2.4.0 (`pipeline/inputs/common/intelbt_release`) and BlueToolFixup 2.7.2 from acidanthera BrcmPatchRAM (`pipeline/inputs/common/bluetoolfixup_release`), so a rebuilt image or EFI drops the fixes. IntelBTPatcher 2.6.3+ patches the LE advertising channel 40→37 in `bluetoothd`/`nearbyd` itself (Lilu `UserPatcher`, opt-out `-ibtnochanfix`). `ibt-chanfix` does the same at run time, but its source is in neither fork or this repo; whether 2.6.4 alone is enough is untested. Left: build the forks from those commits (neither has a release or tag yet), pin them in the EFI target, settle `ibt-chanfix` (retire it or check in its source), and document the one-time USB onboarding.
- **Analog audio (Realtek ALC892):** recipe `golden-gate-applehda` (macpro71 pack, #17) installs Apple's own AppleHDA.kext 600.2 (from the macOS 26.0 beta 1 Kernel Debug Kit, Apple-signed, not OCLP's copy) and relinks the System kernel collection with it, so AppleALC layout 1 brings back line out, headphones, line in and the microphone without OCLP root patching. Works on the PC (AppleHDA 600.2; built-in output, line output, input and line input are all present). Left: set the recipe's `validated` flag (its README).
- **RX 580 media, OpenGL and OpenCL (#2):** recipe `golden-gate-amd-media-gl` (macpro71 pack) gives hardware H.264/HEVC encode and decode, the accelerated OpenGL renderer and (since r3) OpenCL GPU compute, and works on the PC (2026-12-02/03). r2 fixes the 3-minute stall on the first hardware encode of each boot in the System kernel collection, proven on the PC with the same edit made by hand. All of it works on the PC (see Proof Hardware). Left: set the recipe's `validated` flag (its README).
- **Find My background agents:** `findmylocateagent` uses 19–29 MB under m27 but its jetsam limit is 15 MB, so it is killed and restarted repeatedly (not a crash). `locationd` also logs about 2,950 `saveBeaconPayloads` warnings per 80 min because `searchpartyd` returns `AdvertisementCacheServiceError Code=2`: Find My devices seen nearby are not forwarded. The Mac's own location is not affected. Neither is root-caused yet.
- **Background crashes on the PC (2026-12-09/10):** found in the 12-10 release check (the 12-10 counts are from runtime 0.6.39, the 12-09 ones from earlier builds). `mediaanalysisd` is fixed; the others are not root-caused yet.
  - `parsec-fbf` (Spotlight suggestions): 11 crash reports on 12-10, 13 on 12-09, 6 on 12-11 before the guard below. Mitigated in 0.6.49 (2026-12-11); confirm on the next fresh install:
    - **What faulted:** `run_loop` (via `m27_callback_entry`) jumped into a block in m27's code cache that held no valid translation, and the first instruction faulted. Some blocks were all zeros; others held a copy of libm27's own `m27_probe_read8`. The crashes came in bursts, each relaunch crashing about 5 minutes after it started.
    - **Cause (most likely):** the block came from a lazily installed AOT block (`aot_lazy_take`, `tools/macos27tool-runtime/src/jit.c`). Two hits (12-11, 75 and 105 minutes after boot) showed that, when the block was copied, m27's mapping of the AOT file already held zeros at that block. The `.aot` file itself was whole (none of its 69,087 blocks is empty). So the mapping had been unmapped or replaced while the process ran. The lazy installs keep their AOT file mapped for the life of the process, but unlike the code cache and sealed images it wasn't protected from guest `munmap`/`mprotect`/fixed `mmap`/`vm_deallocate`/`mach_vm_*`. Guest code holding a stale pointer into memory the kernel later gave to m27 could unmap it or map over it.
    - **Fix (0.6.49):** `m27_guest_vm_guarded` (`src/interpose.c`) now refuses guest mapping and protection changes on any lazy install's mapped AOT file (`m27_aot_lazy_covers`), and logs `guest … refused: a mapped AOT cache file of m27's`. The block-entry guard stays: before a cache block runs, m27 checks it is inside the used cache, not all zeros and not a copy of `m27_probe_read8`. A bad block is logged (`jit: suspect block …`, with which path made it, the bytes through the write mapping, and the page's VM state) and interpreted instead of run. `aot_lazy_take` also compares each lazily copied block with the file (`jit: lazy AOT block … differs from the file`).
    - **Verified:** on the PC from 19:34 to 21:40 (2h08m of uptime, past both earlier hits), no `refused`, `suspect block` or `differs` line and no parsec-fbf crash report. A clean run doesn't prove the mapping guard is what fixed it (it would log `refused` if it fired), so this stays a watch item until a fresh install from a built image runs clean too.
    - `make jitlocktest` covers lazy install (the `aot` sub-test) but doesn't reproduce the zero block.
  - `mediaanalysisd`: fixed in recipe `golden-gate-amd-metal-polaris` r4 (2026-12-11). It aborted (11 reports on 12-10, 12 on 12-09) in `-[MTLHeapDescriptorInternal validateWithDevice:]` because the RX 580 driver refused Shared-storage heaps, which macOS 27's MPSGraph always uses; r4 makes the driver allow them. Live on the PC; not yet in a built image.
  - `searchpartyd` / `searchpartyuseragent` (re-checked 2026-12-11 against the PC's 52 crash reports from 12-07 to 12-11: 25 `searchpartyd`, 27 `searchpartyuseragent`):
    - `searchpartyuseragent`: 27 crashes from 12-07 to 12-10 (16 of them `swift_unknownObjectRetain` in `URLRequest.httpMethod`, the rest aborts and similar). The last one was 12-10 17:40, before the 0.6.39 island fix (12-10 19:10); none since. Fixed.
    - `searchpartyd`: 24 crashes on 12-08/09 (21 in `swift_cvw_arrayDestroy` → `objc_release`, the rest in `m27_native_call`); none after 12-09 07:xx, so presumably fixed by a later runtime. One new crash on 12-11 09:47, 2 s after launch at boot: a NULL dereference in `libsandbox`'s `Eval_Cycle` while `sandbox_init_with_parameters` compiles its profile. Not seen on the 14:14 or 17:12 boots. Watch item: re-check on a fresh install.
    - Keychain `-25308` (`Cryptor.swift:164: Random key could not be generated`) is still logged at boot (35 lines on the 17:12 boot), but `searchpartyd` stays up. Not a crash.
  - `amsengagementd`: 1 crash, a null pointer in JavaScriptCore's `ParserArena::~ParserArena`. Watch item (2026-12-11): no `amsengagementd` report is left on the PC and none has appeared since 12-10, but the old reports may have been cleared, so this does not show it is fixed. Re-check on the next fresh install.
  - Kernel panic (2026-12-09 20:22, once): divide error in `tcp_prr_update` ← `tcp_input` ← `ip6_input`. No third-party kext is in the backtrace, and there has been no panic since. Watch item (2026-12-11): no panic report is left on the PC (only `shutdown_stall` reports), across the 12-10 and 12-11 reboots. Re-check on the next fresh install.
- **Liquid Glass in Safari (#19):** the Downloads popover background is clear; Safari runs natively, outside m27.
- **Release provenance (#5):** Record the source commit in `native_metal_framebuffer`'s `build.json` for `pipeline/release-cut`.

See [CHANGELOG.md](CHANGELOG.md) for the full revision history.

## Credits

Built on [OpenCore Legacy Patcher](https://github.com/dortania/OpenCore-Legacy-Patcher),
[OpenCore](https://github.com/acidanthera/OpenCorePkg),
[Lilu](https://github.com/acidanthera/Lilu),
[MacKernelSDK](https://github.com/acidanthera/MacKernelSDK),
[MetallibSupportPkg](https://github.com/dortania/MetallibSupportPkg),
[Apple's XNU sources](https://github.com/apple-oss-distributions/xnu) and
[QEMU](https://www.qemu.org/). The OpenCore configuration app in the screenshot above is
[HackinMac Tool](https://github.com/minhnhan-tran/HackinMac-Tool). Each tool's NOTICE.md lists the third-party source it carries.

This product includes software developed by Dortania and the OpenCore Legacy
Patcher contributors.

## License

Original code is available under the [MIT license](LICENSE). Third-party code and
Apple components keep their own terms; see [NOTICE.md](NOTICE.md).
