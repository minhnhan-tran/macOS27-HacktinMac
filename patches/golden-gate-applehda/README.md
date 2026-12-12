# golden-gate-applehda

Gives the macpro71 PC's Realtek ALC892 (MSI B460M PRO, HDEF at `PciRoot(0x0)/Pci(0x1f,0x3)`) its analog audio back on
Golden Gate 26B131 without OCLP root patching. It installs Apple's own AppleHDA.kext 600.2 from Kernel Debug Kit
25A5279m (macOS 26.0 beta 1), Apple-signed and unchanged, and relinks the System kernel collection darwin27-kernel linked
so AppleHDA is a member. AppleALC 1.9.8 (layout-id 1, opencore-macpro71) then patches it as on any older macOS.
Pack `macpro71` only. Issue #17.

## Root cause

Apple dropped the x86 AppleHDA.kext in macOS 26.0 beta 2: Tahoe 25G3xx has none, and Golden Gate ships no x86 kexts at
all (darwin27-kernel links Tahoe's extensions layer). Without AppleHDA, AppleALC has nothing to patch: only the RX 580's
HDMI/DP audio (AppleGFXHDA) shows up and the ALC892's line out, headphones, line in and microphone are missing.

The only AppleHDA in the repo before this was OCLP's "Modern Audio" root patch (tools/oclp-hardware, mbp92 and the
rec-audio Recovery copy), whose AppleHDAHALPlugIn is thinned to x86_64 and signed by OCLP. This recipe takes the bundle
straight from Apple's 25A5279m Kernel Debug Kit instead: every Mach-O in it is signed `Software Signing`.

## How it works

- Row `kdk_25a5279m`: Apple's KDK 25A5279m as mirrored by KdkSupportPkg (download, sha256-pinned).
- Row `applehda` (made on the Mac by `make`): the KDK's `System/Library/Extensions/AppleHDA.kext`, checked to be 600.2
  and Apple-signed, copied whole. The bundle carries its own IOHDAFamily, AppleHDAController, DspFuncLib,
  AppleHDAHardwareConfigDriver and AppleMikeyDriver plug-ins and the universal AppleHDAHALPlugIn; its libraries
  (IOAudioFamily, vecLib, IOGraphicsFamily, IONDRVSupport, IOPCIFamily, IOACPIFamily, AppleSMBusController,
  OSvKernDSPLib) are all in Tahoe 25G342's extensions layer. No other kext of the layer declares these bundle IDs
  (Tahoe's AppleGFXHDA does not depend on IOHDAFamily).
- `src/kc-hook.sh` (oclp-hook, after darwin27-kernel, before golden-gate-amd-media-gl): installs the bundle root:wheel,
  then links the System collection again exactly as darwin27-kernel does: the same Tahoe kmutil and
  libKernelCollectionBuilder (rows `tahoe_kmutil`, `tahoe_kc_builder`, `src/kmutil_builder.py`), `-R` the volume, the
  BootKC and its elides from darwin27-kernel at the same build path `/.darwin27-kc-build`. It checks the new SystemKC
  holds AppleHDA, IOHDAFamily, AppleHDAController and DspFuncLib (`src/members.py`) and that the BootKC is unchanged.
  golden-gate-amd-media-gl's AMDSupport edit is pattern-based and applies to the relinked collection after it.
- Prelinked kits (the stick's Recovery cannot link): golden-image.py captures the collections a builder VM linked after
  this recipe, and pipeline/prelinked_kc.py keys them on this hook and row too; on the target the hook sees AppleHDA
  already in the SystemKC and only installs the bundle.

## Build

    patches/golden-gate-applehda/make store/artifacts/applehda-25A5279m-r1

prints the row hash (without `build.json`); a remake from the same KDK matches.

## Verify

On the PC after install: `kmutil showloaded` lists com.apple.driver.AppleHDA 600.2 with AppleHDAController, IOHDAFamily
and DspFuncLib next to as.vit9696.AppleALC; `ioreg -rc AppleHDAController` matches HDEF; `system_profiler
SPAudioDataType` lists Built-in Output / Line Output / Line Input / Microphone; `say -a "Built-in Output" test` plays
on the rear line out; coreaudiod logs no errors.

## Validation

m27pc 2026-12-12, fresh install from image macpro71g-20261212 (r1, kit golden-26B131-20261212-110732-0ce5a9): AppleHDA and AppleALC load; the ALC892 outputs (Built-in Output, Line Output, Digital Output) and inputs are listed.

- 2026-12-05, m27pc (MSI B460M PRO, i5-10400, RX 580, ALC892, Golden Gate 27.2.1 26B131), live install equivalent to
  r1: the same bundle (identical to row applehda) put in System/Library/Extensions, the SystemKC relinked on the PC with
  Tahoe kmutil `-R` a copy of its own driver tree, BootKC and elides (6 new members: AppleHDA, AppleHDAController,
  IOHDAFamily, DspFuncLib, AppleHDAHardwareConfigDriver, AppleMikeyDriver), golden-gate-amd-media-gl's VCE edit
  applied again, `bless --create-snapshot`, reboot. After: AppleHDA 600.2 loaded with AppleALC layout 1, Built-in
  Output / Line Output / Line Input / Microphone present, speech played on the line out, no coreaudiod errors.
  The old SystemKC is kept on the PC at /private/var/tmp/applehda/SystemKernelExtensions.kc.pre-applehda.*.
  Not yet validated through a full pipeline build of the image (`validated` stays false until then).

## Revisions

- r1 2026-12-05 Initial (product, not validated): Apple's AppleHDA.kext 600.2 from KDK 25A5279m (rows kdk_25a5279m,
  applehda) installed whole, and the System kernel collection relinked with it, macpro71 pack.
