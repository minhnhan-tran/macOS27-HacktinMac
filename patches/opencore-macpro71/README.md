# opencore-macpro71

The macpro71 model's part of the image's OpenCore (pack `macpro71`): an **Intel PC started as a MacPro7,1** (first proof: MSI B460M PRO,
Core i5-10400, Radeon RX 580). Tahoe supports MacPro7,1 and Polaris natively, so it needs no GPU or model kexts and no OCLP patch
sets. **It is not for Mac hardware:** its VirtualSMC conflicts with a real Mac's SMC. A Mac uses its own model pack
(MacBookPro9,2: `mbp92`). The PC's own devices are carried: Realtek 8168 Ethernet (RealtekRTL8111), Intel AX210 Wi-Fi (itlwm, joined with HeliPort) and Bluetooth (IntelBluetoothFirmware, IntelBTPatcher, BlueToolFixup) and Realtek ALC892 audio (AppleALC, layout-id 1 on PCI 00:1f.3) and the 9-port USB map (UTBMap.kext applied by USBToolBox), both taken from the PC's own working EFI.

## How it works

`apply.sh` runs `src/macpro71.py` on the EFI partition that `pipeline/stages/build-efi.py` made for the macpro71 target,
right before [macos27tool-opencore](../macos27tool-opencore/README.md). From the row `qemu_reference_efi` (the OpenCore tree tested on
OVMF, the base of `tools/kernel-foundation vm_esp.py`) it takes:

| Setting | Why |
|---|---|
| SMBIOS MacPro7,1, created (`UpdateSMBIOSMode` Create) | Non-Apple firmware has no Mac SMBIOS. MacPro7,1 is an Intel model Tahoe supports natively, so the Tahoe donors and OCLP's base config fit it and OCLP adds no model patches. |
| Serial, MLB, system UUID, ROM: generated per image | Made the first time the recipe runs, kept after. Random, not Apple-issued: Apple services that check them (iMessage, FaceTime) need the user's own valid values. |
| VirtualSMC.kext (Acidanthera 1.3.8), right after Lilu | macOS needs an SMC; non-Apple firmware has none. Byte-identical to the release (macos27tool-opencore `src/kext-provenance.json`). |
| Lilu.kext from OCLP's 1.7.2 RELEASE payload | Keeps the ESP's Lilu equal to macos27tool-opencore's provenance pin whatever the base ESP carries. VirtualSMC from the reference equals its pin (Acidanthera 1.3.8). |
| `-crypt_force_avx` in boot-args | CryptexFixup does nothing on a CPU with AVX2 (Haswell and newer, AMD Ryzen) unless it is set (CryptexFixup's README; 1.0.5's code at 0x187d-0x1973), and most VMs and PCs this pack is for have AVX2; without CryptexFixup's patch the OS cryptex does not graft. A CPU without AVX2 never reads it. macpro71 image only: the 9,2's boot-args are unchanged. |
| CryptexFixup.kext (Acidanthera 1.0.5), right after Lilu | Without it APFS requires the root hash of the image's modified OS cryptex, the graft fails (graftdmg 80) and the boot stops before userspace (QEMU, 2026-11-17: the 9,2 config without it failed there, with it passed). Taken from OCLP's RELEASE payload in the row `oclp_source`, byte-identical to macos27tool-opencore's pinned copy. |
| The reference's Booter, Kernel and UEFI quirks | What non-Apple firmware needs: runtime-services memory map, KASLR slide, write protection, Apple EFI image loading, CFG Lock, VT-d tables, power-state timeouts, CPU info on a hypervisor. Each one's reason is in macos27tool-opencore's `src/config-reasons.json`, marked "macpro71 image only". |

No GPU, Wi-Fi or model kexts are added. macos27tool-opencore then adds the Darwin 27 kernel repairs, IntelCommpage, M27Exec
and the boot-args. Its reasons check refuses any element without a reason, and any "macpro71 image only" element in
a config that isn't this one (SMBIOS MacPro7,1, created).

## Verify

- `python3.14 -I -B -m unittest discover -s patches/opencore-macpro71/tests` (with the store, the real reference's
  quirks: every element it adds has a reason).
- Build log: `opencore-macpro71: SMBIOS MacPro7,1 (new identity), VirtualSMC after Lilu, quirks set: ...`.
- Boot on the PC (or the builder's QEMU GEN2): the desktop; `sysctl hw.model` is MacPro7,1;
  `kextstat | grep -i smc` shows VirtualSMC.

## Validation

NEEDS VALIDATION: r9's own EFI has not been booted yet. The m27pc fresh install of 2026-12-12 (golden kit `golden-26B131-20261212-110732-0ce5a9`) booted the stick's hand-edited EFI of 2026-12-08, not this recipe's output. That EFI has `prev-lang:kbd`; the owner confirmed the Language pane (#20) works with it. It also differs from r8 in kexts (AirportItlwm, NVMeFix, RestrictEvents), `csr-active-config` 0x827, `DmgLoading` Any, debug output, Timeout and BlessOverride, all left out of the recipe. To validate: boot the golden kit's `boot-efi` from an EFI partition other than the stick's, then check MacPro7,1, VirtualSMC, `nvram prev-lang:kbd` = `en-US:0` and the Language pane.

## Revisions
- r10 2026-12-12 installs the stick's EFI that boots m27pc verbatim (pinned row `macpro71_stick_efi`, class harvested) and gives it this image's own SystemSerialNumber/MLB/SystemUUID/ROM. r9's assembled EFI boot-looped on m27pc: bluetoothd panicked with "IOGMD: not wired for the IODMACommand" from IntelBTPatcher 2.4.0, the newest release. The stick carries 2.6.4, IntelBluetoothFirmware 2.5.0 and BlueToolFixup 2.7.7, built from the owner's forks, which have no releases. It also has AirportItlwm, NVMeFix, RestrictEvents, the netrec progress-bar patch, csr-active-config 0x827 and DmgLoading Any; their reasons and the kexts' file hashes are recorded in `pipeline/targets/macpro71.json`. The r9 assembly code remains in `src/macpro71.py`, unused.
- r9 2026-12-12 `prev-lang:kbd` = `en-US:0` in NVRAM Add and Delete (7C436110): the fix for Setup Assistant's first-boot Language pane (#20). It was only in the stick's hand-edited EFI of 2026-12-08, which the owner confirmed on the 2026-12-12 fresh install. In Delete too, so it is reset every boot: OpenCore Add never overwrites the installer's value (`en:252` on m27pc). This means the variable is `en-US:0` on every boot, whatever language is picked later.
- r8 2026-12-07 Bluetooth NVRAM: the second BlueToolFixup key is `bluetoothInternalControllerInfo` (r6 wrote `bluetoothinternalControllerinfo`, which nothing reads; now deleted). Both keys are in NVRAM Delete as well as Add. OpenCore Add never overwrites an existing variable, so after one failed controller start bluetoothd's `bluetoothExternalDongleFailed=01` stayed set and Bluetooth stayed off on every later boot. On the PC after a reinstall, bluetoothd retried the Intel controller `8087:0032` for 15 s, then exited, every 17 s; NVRAM held `bluetoothExternalDongleFailed=01`. The stick EFI of 2026-12-05, where Bluetooth worked, used the correct key name.
- r7 2026-12-03 Remove `memtab,pci` from `RestrictEvents` `revpatch` (`sbvmm,cpuname`): `memtab`/`pci` hook `cs_validate_page` to rewrite `MacPro7,1` → `HacPro7,1` in `System Information.app`'s page cache, causing `m27`'s userspace CodeDirectory SHA-256 verification to reject `System Information.app` (`System Report` from Settings) with exit 126.
- r6 2026-12-03 Sync live PC OpenCore 1.0.8 EFI changes: `HideVerbose: false` on `UEFI.Drivers`, `ResetNvramEntry.efi` when staged by `build-efi.py`, `RestrictEvents` `revpatch=sbvmm,memtab,pci,cpuname` (`4D1FDA02-...`), and `BlueToolFixup` NVRAM keys (`bluetoothExternalDongleFailed`, `bluetoothinternalControllerinfo`).
- r5 2026-11-24 Booter ResizeAppleGpuBars = 0 (the PC's RX 580 reports an 8 GB BAR0 when Re-Size BAR is on in the BIOS; IOPCIFamily then misreads it and AMDFramebuffer never attaches, so the Recovery shows no GUI) and the OCLP Ivy Bridge AppleIntelCPUPowerManagement and AppleIntelCPUPowerManagementClient kexts are removed (Comet Lake uses XCPM). Not tested on the PC.
- r4.1 2026-12-05 USB map checked on the PC (m27pc, macOS 27.2.1 26B131), no change needed: XHCI-unsupported's `400` personality binds AppleUSBXHCISPT to the B460 PCH controller 8086:a3af (XHC@14), USBToolBox 1.2.0 loads and merges UTBMap's 9 ports with the same connector types and port numbers (HS01-HS07, SS01 17, SS02 21; port-count 21), so the Tahoe map is valid on 27. Keyboard, mouse, Bluetooth, MYSTIC LIGHT and the hub enumerate; a USB 3 stick on SS02 runs at SuperSpeed; boot log has no XHCI/port errors (kernelmanager_helper's 'Did not find identifier' is logged for every OpenCore-injected kext and is harmless). UTBMap's one personality (`XHC`: IOClass USBToolBox, IONameMatch XHC, IOProviderClass IOPCIDevice) has no `model` key, so the map does not depend on the SMBIOS; config.plist's MacPro7,1 (board-id Mac-27AD2F918AE68F61) is in macOS 27's PlatformSupport.plist (SupportedBoardIds and SupportedModelProperties), and AppleUSBHostPlatformProperties has no MacPro7,1 entry (its entries match XHC1), so no Apple per-model port data competes with the map. XhciPortLimit stays off (9 ports, under 15). Not checked: every physical port with a device in it, and sleep/wake.
- r4 2026-11-22 The board settings of the PC's own working EFI: Booter/Kernel/UEFI/ACPI quirks for Comet Lake on a real UEFI, its seven SSDTs, the XHCI-unsupported injector, WhateverGreen 1.7.1 (row whatevergreen_release) with the UHD 630 platform-id 0300c89b. Not tested on the PC.
- r3 2026-11-22 Added the audio layout-id (AppleALC layout 1 on 00:1f.3) and the PC's 9-port USB map (UTBMap.kext, applied by USBToolBox 1.2.0 from the pinned row usbtoolbox_release). Not tested on the PC.
- r2 2026-11-22 Added the PC's kexts from five pinned rows (appleac_release, rtl8111_release, itlwm_release, intelbt_release, bluetoolfixup_release): AppleALC 1.9.8, RealtekRTL8111 3.0.0, itlwm 2.3.0, IntelBluetoothFirmware 2.4.0, BlueToolFixup (BrcmPatchRAM 2.7.2); each with provenance and a reason in the target's platform_data. Not tested on the PC.
- r1 2026-11-22 New: the macpro71 model's OpenCore: SMBIOS MacPro7,1 with a per-image identity (the board id Mac-27AD2F918AE68F61), VirtualSMC, CryptexFixup and Lilu from OCLP's pinned payload, and the QEMU reference's firmware quirks, for an Intel PC with a Polaris GPU (first proof: MSI B460M PRO, i5-10400, RX 580). Not carried yet: the PC's Realtek Ethernet, AX210 Wi-Fi/Bluetooth and ALC892 audio kexts.
