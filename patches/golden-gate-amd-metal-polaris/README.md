# golden-gate-amd-metal-polaris

Gives the macpro71 PC's AMD Polaris GPU (RX 470-590, here an RX 580) a Metal driver on Golden Gate 26B131: Tahoe
25G342's `AMDMTLBronzeDriver` with `AMDShared` and AMD's shader compilers, cut out of Tahoe's x86_64h dyld cache.
Pack `macpro71` only (`requires.gpu` amd-polaris); never on an Ivy Bridge image (the code uses AVX2/BMI).

## Root cause

On the PC, native WindowServer aborts at launch in a loop (boot-0923: 25 reports, lit black screen, no pointer):
`CoreDisplay_CreateDisplayForCGXDisplayDevice` asserts `Failed to create MetalDevice` (`Display.cpp:3228`) while
`CGXDisplayDriverInitialize` sets up the first display. Metal finds no driver for the RX 580: 27's x86_64 cache
(Rosetta cryptex, 3945 images) holds no AMD or Intel GPU driver, and the extensions base layer's Tahoe AMD bundles
(`minimal-extensions` row) carry Info.plists only, because Tahoe keeps their code in its own shared cache.

## How it works

`make` cuts five images from row `tahoe_os_cache_x86_64h` with [tools/cache-dylib](../../tools/cache-dylib/README.md)
(r10: the first revision whose `AMDMTLBronzeDriver` llvm-objdump accepts), runs `check.py --cpu haswell` on each and
signs each ad hoc. Every symbol they bind from system libraries exists in 27's x86_64 cache (443 binds for the driver,
148 / 335 / 278 / 243 for the others, 0 missing); the only libraries 27 lacks are these five.

| File on System | What |
|---|---|
| `System/Library/Extensions/AMDMTLBronzeDriver.bundle/Contents/MacOS/AMDMTLBronzeDriver` | the Polaris Metal driver (the AMDRadeonX4000 accelerator's Metal plug-in) |
| `System/Library/Extensions/AMDShared.bundle/Contents/MacOS/AMDShared` | shared shader-compiler front end |
| `System/Library/Extensions/AMDShared.bundle/Contents/PlugIns/libSC.dylib` | shader compiler |
| `System/Library/Extensions/AMDShared.bundle/Contents/PlugIns/libAMDIL902.dylib` | IL compiler |
| `System/Library/Extensions/AMDShared.bundle/Contents/PlugIns/libGCNASM.dylib` | GCN assembler |

The Metal plug-in name is the kext's, not this recipe's: the PC's installed SystemKernelExtensions.kc holds
AMDRadeonX4000 with `AMDMTLBronzeDriver.bundle` among its bundles and the `AMDMTLBronzeDriver` / `BronzeMtlDevice`
names the accelerator publishes as `MetalPluginName` / `MetalPluginClassName`, so only the code was missing.

`make` rewrites two sites in the driver with `src/managed_to_shared.py`: `-[BronzeMtlDevice
newBufferWithLength:options:]` and `newBufferWithBytes:length:options:` clear storage bit 4 (`and r9b, 0xef`,
22 bytes re-encoded in place) so a Managed buffer is created Shared. macOS 27's QuartzCore writes the Liquid Glass
vertex/uniform ring buffers (Managed on a discrete GPU) after or outside its `didModifyRange:` flushes, so the GPU drew
glass from stale data on alternate frames: the ABAB glass flicker / black sidebar of Issue #1. Shared buffers are
GPU-visible system memory with nothing to flush. Live on the PC (Finder sidebar hover, 3 captures each): 2/2/40
luminance jumps before, 0/0/0 with the buffers Shared.

The kc-hook refuses a System without the two bundles, then installs the files root:wheel 0755,
restricted. It runs after golden-gate-corespotlight-compat and before golden-gate-native-identities.

## Build

    patches/golden-gate-amd-metal-polaris/make store/artifacts/amd-metal-polaris-25G342-r2

prints the row hash (without `build.json`); a remake from the same cache matches.

## Verify

On the PC after install: `/System/Library/Extensions/AMDMTLBronzeDriver.bundle/Contents/MacOS/AMDMTLBronzeDriver`
exists; WindowServer no longer leaves `Failed to create MetalDevice` reports; `ioreg -l | grep MetalPluginName`
shows the accelerator naming `AMDMTLBronzeDriver`.

## Validation

m27pc 2026-12-12, fresh install from image macpro71g-20261212 (r4, kit golden-26B131-20261212-110732-0ce5a9): RX 580 8 GB reports Metal 2 at 2560x1440; WindowServer, Dock, Finder and the app sweep's windows draw with no GPU crash report.

## Revisions
- r4 2026-12-11 Shared-storage heaps allowed (src/shared_heaps.py): `-[BronzeMtlDevice supportsSharedStorageHeapResources]` returns YES instead of the RX 580's capability byte (0). macOS 27's MPSGraph creates its memref heaps Shared, so `mediaanalysisd` and other MPSGraph clients aborted in `-[MTLHeapDescriptorInternal validateWithDevice:]` ("Shared storage mode disallowed"). On the PC (2026-12-11), with this driver: Shared heaps allocate, a compute pass, an MPSGraph 64x64 matmul and a Shared heap texture check out, and `mediaanalysisd` stays up with no assertion. Row amd-metal-polaris-25G342-r4.
- r3 2026-12-06 AMDMTLBronzeDriver gets a weak dependency on `/usr/lib/m27/native/libmetal-framebuffer.dylib` (tools/cache-dylib r11 `--weak-dylib`): every Metal client on the RX 580 loads the Liquid Glass fix, including native x86_64 programs m27 never runs in (Safari's Downloads popover, issue #19); in m27 programs it is the image m27's native preload maps, so it loads once; where the file is missing dyld skips it. Only the driver changes; its bind ordinals and fixups are those of r2 (11 dependencies, now 12). Checked on m27pc (26B131, RX 580) after a live install and reboot: Safari, Finder, Dock and LocalSend map it, Safari's Downloads popover draws frosted glass, no new crash reports from it.
- r2 2026-12-04 Managed buffers created Shared (src/managed_to_shared.py): fixes the Liquid Glass ABAB flicker (Issue #1); row amd-metal-polaris-25G342-r2.
- r1 2026-11-27 Initial (product, not validated): Tahoe 25G342's AMDMTLBronzeDriver, AMDShared, libSC, libAMDIL902, libGCNASM from row amd_metal_polaris, macpro71 pack.
