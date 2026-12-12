# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.6.58] - 2026-12-12

### Fixed
- `patches/opencore-macpro71/README.md`: the Validation section now describes r10: r9's boot loop, what r10 installs,
  and how to validate it on m27pc's SSD ESP. It still described r9.

## [0.6.57] - 2026-12-12

### Fixed
- macpro71: `opencore-macpro71` r10 installs the stick's EFI that boots m27pc verbatim, with the image's own
  SystemSerialNumber/MLB/SystemUUID/ROM. r9's assembled EFI boot-looped on m27pc: `bluetoothd` panicked with "IOGMD: not
  wired for the IODMACommand", caused by IntelBTPatcher 2.4.0, the newest release. The stick runs IntelBTPatcher 2.6.4,
  IntelBluetoothFirmware 2.5.0 and BlueToolFixup 2.7.7, built from the owner's forks, which have no releases.
  - New harvested row `pipeline/inputs/common/macpro71_stick_efi`: the stick EFI as 49 files, without its identity,
    config backups and `kexts-removed-*`.
  - `pipeline/targets/macpro71.json` records why the stick's extra elements are there (netrec progress-bar patch,
    AirportItlwm, NVMeFix, DmgLoading Any) and `user-supplied` provenance with file hashes for its 6 kexts that differ
    from the releases.

## [0.6.56] - 2026-12-12

### Changed
- `opencore-macpro71` r9 is promoted to `product` at the owner's decision. It writes `prev-lang:kbd` = `en-US:0` in
  NVRAM Add and Delete (7C436110), the fix for Setup Assistant's first-boot Language pane (#20). The fix was only in the
  stick's hand-edited EFI, so the recipe's own output would have shipped without it. It is in Delete too because
  OpenCore Add never overwrites the installer's value (`en:252` on m27pc). Reasons are recorded in
  `pipeline/targets/macpro71.json`. The recipe stays `validated: false` until r9's own EFI boots on m27pc.

## [0.6.55] - 2026-12-12

### Fixed
- `pipeline/ci` from a clean checkout failed 3 checks; all pass again:
  - `patches/TRACKER.md` was regenerated; 0.6.54 changed recipes' validation without regenerating it.
  - `tools/recovery-spikes/inputs.lock`: `python_x86_64` points at `store/inputs/cpython-3.12.14-20260924/`, which
    `pipeline/inputs/common` has used since 0.6.47. The hash is unchanged.
  - `pipeline/tests/test_private_references.py`: allows the made-up home-folder hdiutil mount path in
    `test_progress.py`'s attach-line test.
  - `docs/PATCHES.md` regenerated; 0.6.51 moved `golden-gate-userspace` to r102 without regenerating it.
  - `docs/MANIFEST.md` regenerated; it was missing the rows rebuilt and re-pinned in 0.6.50 to 0.6.52.
  - `contract.json`: the hygiene check allows the same `test_progress.py` fixture path.

## [0.6.54] - 2026-12-12

### Changed
- m27pc fresh install from `macpro71g-20261212`: 11 recipes are now `"validated": true`, with the evidence recorded in
  each README's Validation section. The earlier `validated_revision`/`validated_digest` pairs are dropped now that the
  current revisions are proven. `docs/release-waivers-macpro71.md` lists the 11 still open (5 of them are not in
  this image) and the unanalysed bluetoothd, sshd-session and Jetsam reports.

## [0.6.53] - 2026-12-12

### Changed
- Golden image `macpro71g-20261212` built in the builder VM from clean HEAD d52976d3 (run
  `golden-26B131-20261212-110732-0ce5a9`), with the 0.6.51 runtime (`m27-runtime-26B131-20261212-d48bfdd`).
  `release-cut --dry-run pipeline/assemblies/macpro71-26B131.json` exits 0. `patches.py check`, `test_release_cut`,
  `test_lock` and `test_inputs_stage` pass.

### Known
- The optional `caches` group (font registry, icon caches, user template, wallpaper export, user seed) was skipped:
  their four harvested artifacts are no longer in the store, and neither are the harvests they were made from
  (`harvest-26B131-4d1c48c-20261111-1627.tar`, `template-harvest-26B131-3b2291a-20261113-105926.cpio`). The golden
  run does not recreate them. Re-harvest on a fresh install (`cache/seeds/collect.sh`, `collect-template.sh`) and
  remake them with `cache/seeds/make`. Release-cut reports them as `harvested missing` without failing.

## [0.6.52] - 2026-12-12

### Fixed
- `pipeline/reproductions.json`: `corewifi_compat` (`tools/asset-build/asset-build corewifi_compat`) and
  `intel_commpage_abi` (r42, `kernel-fixes commpage-kext`) were rebuilt from clean HEAD 4b229939 and came out
  byte-identical to the pinned artifacts, so release-cut counts both as reproducible. The 26.7.2 KDK (25G330) was
  downloaded again (sha256 matches `pipeline/inputs/25G332/kdk`), and its AMFI and Sandbox donors were re-extracted to
  `store/inputs/` (both x86_64 slices match their pins).

## [0.6.51] - 2026-12-12

### Changed
- `m27_runtime` (26B131) re-pinned to `m27-runtime-26B131-20261212-d48bfdd`. It was built in embed mode from clean HEAD
  d48bfddc (0.6.49, with the lazy AOT mapping guard) using `--require-dyld-fix --x86-cache --cryptex OS= --cryptex App=`;
  `build.json` records `m27_dirty: false`. `pipeline/latest` bumped macos27tool-runtime to r100 and
  macos27tool-opencore to r92, and regenerated TRACKER.

## [0.6.50] - 2026-12-12

### Fixed
- `display_state_shim` re-pinned to `dss-shim-26B131-20261211-2ad65dc5b1b0`, rebuilt from clean HEAD 22ffc660. The
  old copy (`187c53cd08ac`) predated the hao -> m27 rename and could not be rebuilt. In the same change,
  `patches/golden-gate-windowserver-filter/edits/dss-shim.json` gets the new input's expected output (`66ede04f…`).
  The old entry stays, so older images still check. `test_edits` passes against the new shim, and release-cut now
  counts the row as reproducible.

## [0.6.49] - 2026-12-11

### Fixed
- `tools/macos27tool-runtime`: parsec-fbf crashed after jumping into code-cache blocks that held zeros or a copy of
  `m27_probe_read8`. The bad blocks came from lazily installed AOT blocks copied out of a lazy install's mapped AOT file
  after that mapping had been unmapped or replaced. The file on disk was whole. `m27_guest_vm_guarded` now refuses
  guest mapping and protection changes on those mappings (`m27_aot_lazy_covers`) and logs each refusal. On the PC it
  ran clean for 2h08m, past both earlier hits; confirm on the next fresh install.

### Changed
- The `jit: suspect block` report says whether the table, lazy AOT or a fresh translation made the block. It also
  shows the same 16 bytes through the write mapping and the page's `mach_vm_page_query` state.
- README Remaining Work: parsec-fbf marked mitigated, with the cause and the evidence.

## [0.6.48] - 2026-12-11

### Fixed
- `pipeline/reproductions.json`: `amd_media_gl` (r3) was rebuilt from clean HEAD 22ffc660 and came out byte-identical
  to the stored artifact (27 files), so release-cut counts it as reproducible.

## [0.6.47] - 2026-12-11

### Fixed
- `pipeline/reproductions.json`: `native_metal_framebuffer`, `amd_metal_polaris` (r4), `applehda` and `qemu_reference_efi`
  were rebuilt from clean HEAD 22ffc660 and came out byte-identical to the stored artifacts, so release-cut counts them
  as reproducible.
- `pipeline/inputs/common/python_arm64` and `python_x86_64` now point to `store/inputs/cpython-3.12.14-20260924/`, with
  the upstream URL in a comment. Release-cut only recognises downloads under the store's download folders. The files
  are the same: their sha256 matches the python-build-standalone release.

## [0.6.46] - 2026-12-11

### Fixed
- `pipeline/release-classes.json`: `native_metal_framebuffer` gets a content class (`ours`, a tar of the two files the
  recipe installs). Before this, release-cut reported the row as unclassified.
- `pipeline/reproductions.json`: `ripatch`, `oclp_source`, `fl` and `windowserver_filter_shim` were rebuilt from clean
  HEAD 81921fd1 and came out byte-identical to the stored artifacts, so release-cut now counts them as reproducible.

## [0.6.45] - 2026-12-11

### Changed
- README Remaining Work: `searchpartyd`/`searchpartyuseragent` re-checked against the PC's 52 crash reports (12-07..12-11).
  The `searchpartyuseragent` crashes stopped with 0.6.39, and `searchpartyd`'s 12-08/09 crashes have not come back. A new
  `libsandbox` `Eval_Cycle` crash at boot (12-11 09:47) is a watch item. `amsengagementd` and the 12-09 `tcp_prr_update`
  panic are watch items: there are no reports left on the PC, so re-check them on the next fresh install.
- New `docs/release-waivers-macpro71.md`: the 22 macpro71 recipes that need validation or an owner waiver before
  `"release": true`, with the waiver format and a suggested order. Linked from the Release promotion item.

## [0.6.44] - 2026-12-11

### Changed
- `tools/macos27tool-runtime` (`src/jit.c`): diagnostics for parsec-fbf's crashes (uncommitted live builds on m27pc since 12-11).
  Before a cache block runs, `m27_jit_run_block` checks it lies in the used cache, is not all zeros and is not a copy of
  `m27_probe_read8`; a suspect block is logged (`jit: suspect block`) and interpreted. `aot_lazy_take` compares each lazily
  installed AOT block with its file and logs `jit: lazy AOT block … differs from the file` on a mismatch.
- `tests/host/jitlock.sh`: the AOT cache path is quoted; the repo path contains a space, which made the `aot` sub-test exit 2.
- README Remaining Work: `parsec-fbf` narrowed down (lazily installed AOT block copied wrong), still not fixed.

## [0.6.43] - 2026-12-11

### Changed
- README Remaining Work: new item for the background crashes found by the 12-10 release check on the PC: `parsec-fbf`
  (fault via `m27_callback_entry`), `mediaanalysisd` (`MTLHeapDescriptorInternal validateWithDevice` abort from
  `AMDMTLBronzeDriver`), `searchpartyd` (keychain `-25308` at boot), `amsengagementd` (JavaScriptCore `ParserArena`),
  and the 12-09 `tcp_prr_update` divide-error kernel panic.

### Fixed
- `mediaanalysisd` aborted on the RX 580 (`Heap Descriptor Validation: Shared storage mode disallowed`): macOS 27's
  MPSGraph allocates its memref heaps Shared and `AMDMTLBronzeDriver` reports no Shared-heap support. Recipe
  `golden-gate-amd-metal-polaris` r4 (`src/shared_heaps.py`) makes `supportsSharedStorageHeapResources` return YES;
  row `amd_metal_polaris` re-pinned to `amd-metal-polaris-25G342-r4`. Verified on the PC: Shared heaps, an MPSGraph
  matmul and a Shared heap texture work, and `mediaanalysisd` stays up.

## [0.6.42] - 2026-12-10

### Fixed
- `docs/commands.md`: the command index linked to `#m27-…` anchors left over from the hao→m27 rename, so none of its
  10 links worked; they now point at the `macOS27Tool …` headings. The index also lists `copy-esp` (added in 0.6.9).
- README Remaining Work: the hardware-validation item still listed the `findmylocateagent` / `searchpartyuseragent`
  crashes as open; they are fixed (0.6.39), and it points at the Find My item for the jetsam kills.
- README Remaining Work: Continuity Camera links the Bluetooth forks (`minhnhan-tran/IntelBluetoothFirmware` `75cfdc1e`:
  IntelBTPatcher 2.6.4 / IntelBluetoothFirmware 2.5.0; `minhnhan-tran/BlueToolFixup-FixA2DP-BLE` `79a7d6f4`: BlueToolFixup
  2.7.7) against the image's upstream pins (2.4.0, BrcmPatchRAM 2.7.2), notes that IntelBTPatcher 2.6.3+ carries the
  channel 40→37 fix itself, and that the `ibt-chanfix` daemon's source is in neither fork. Analog audio and RX 580
  media/OpenGL/OpenCL work on the PC; only the recipes' `validated` flags are left.

## [0.6.41] - 2026-12-10

### Changed
- `docs/app-sweep-2026-12-10.md`: the Crashes table is now "Crashes during the sweep (all fixed since)" with a Status
  column (Freeform 0.6.33/0.6.35, Reminders 0.6.37, `findmylocateagent` 0.6.39); the per-app rows say which release
  fixed each crash.

## [0.6.40] - 2026-12-10

### Changed
- README and `docs/app-sweep-2026-12-10.md`: the `findmylocateagent`/`searchpartyuseragent` crashes are marked fixed in
  0.6.39, with the real cause (island room out of reach). Added location services (pass) and the still-open Find My
  agent issues: `findmylocateagent` jetsam kills (15 MB limit) and `searchpartyd`
  `AdvertisementCacheServiceError Code=2`.

## [0.6.39] - 2026-12-10

### Fixed
- `searchpartyuseragent` (and `findmylocateagent`) crashed around boot in `swift_unknownObjectRetain`, inside native
  `FindMyServerInteraction` async code entered from a guest witness. When it crashed, the agent's main executable had no
  islands ("no island within 2 GB … room not reserved at load"), so all of its Swift entries (16771) took the NX-fault path.
  The loader reserved the island room as a separate hinted `MAP_JIT` mmap after the image, and in some processes at boot
  that mapping landed far away (~2.5 GB below the image, out of rel32 reach). A Swift PIE image and its island room are
  now one `MAP_JIT` mapping, with the image part turned back into an ordinary reservation (`src/macho.c`). If that fails,
  `map_island_room` tries other in-reach addresses and logs where the room went (`m27_island_note`). New `test_macho`
  case: a Swift PIE image gets its room right after it.
  On m27pc, after a reboot, no agent logged a missing island or a host fault. In a 30-minute window with Find My open,
  `searchpartyuseragent` kept one pid, with no crash reports and no ReportCrash lines.

## [0.6.38] - 2026-12-10

### Fixed
- `make test` (runtime) failed in `unit`: the interface-unit fuzz seeds (`tests/fuzz/corpus/ifunit/all`, `many`,
  `corpus/fat/regress-ifunit-name-not-utf8`) still began with the pre-rename magic `HAOIF01`, so `test_ifunit` rejected
  every seed ("not a m27 interface unit", 66 failures); they now carry `M27IF01` (130 checks pass). `test_jit_vector`
  (1.25 M cases, 350 s on the M3 Max under load) gets 900 s instead of 240 s.

## [0.6.37] - 2026-12-10

### Fixed
- Reminders crashed at launch (`SIGSEGV` at 0 in native `RemindersUICore`, `ListInfo.init(listType:name:color:…)`, 27
  parameters). The guest call site stores two constant Bools as one `sturh` at the odd `[sp+0x11]`; the packed-stack-argument
  scan (`swiftcc.c` sitepack) refused any store not aligned to its own width before the merged-store split could place
  its pieces, so the call fell back to a word copy and every later argument moved: the callee read its 7th stack slot as 0.
  A store wider than the callee's reads at that slot is now split even when it is misaligned; other misaligned stores are
  still refused. `guest/sitepack` gains `pairodd` (the same shape), which fails without the fix (`n=0`) and passes with it
  under jit, interp and aot. Verified on the PC: Reminders opens, takes three passes of menus, sidebar and list clicks, and
  writes no crash report.
- `docs/app-sweep-2026-12-10.md`, README: Reminders now passes (Freeform since 0.6.33/0.6.35).

## [0.6.36] - 2026-12-10

### Fixed
- `releases/runtime-files.txt`: 0.6.35 rewrote the list and dropped its four blank group separators; restored, with the
  two new entries (Coherence unit source, `tools/m27-units-build`) appended.

## [0.6.35] - 2026-12-10

### Added
- The runtime payload ships interface units: `releases/units/26B131/<uuid>.tsv` (sources, listed in
  `releases/runtime-files.txt`) are built by the new `tools/m27-units-build OUTDIR` and passed to
  `m27-image-payload --units` (docs/stick-update.md), which installs them as `/usr/lib/m27/if/<uuid>`. The first is
  Coherence's (`8bddea86…`): kind `D` for the `fileSignature: Data?` argument of `Capsule.serializedData(_:version:allowedAppFormats:fileSignature:)`
  and `Capsule.init(serializedData:allowedAppFormats:fileSignature:)`, whose nil differs between arm64 and x86_64.
  Without it Freeform aborts at launch ("File signature must be 4-bytes long"); with it (tested on the PC) Freeform opens.
  `tests/tools/run.sh` checks that the shipped unit sources build.

## [0.6.34] - 2026-12-10

### Fixed
- 0.6.33 lent a converted copy of a value that is not bitwise-takable for every non-`inout` generic argument, including
  an initializer's, which Swift passes owned: the callee may take (move) it, and a `memcpy`'d copy is not a valid move
  of such a value. `genres_lend` now keeps the refusal for initializers (`m27_gencall_shape.owned`, or a symbol whose
  last mangled operator is `fC`/`fc`).

## [0.6.33] - 2026-12-10

### Fixed
- Freeform aborted about 25 s after launch: "lent value needs conversion and cannot be borrowed as a copy" for
  `Freeform.CRLBoardEntity` (120 B, not bitwise-takable: it holds address-sensitive storage such as a weak reference),
  lent by guest code to a native generic function. A borrowed (guaranteed) argument is only read by the callee, so
  `genres_lend` now lends even such a value as a converted copy (`m27_swift_borrow_shared_to_native`); an `inout` one
  is still refused, as native code may assign it. Verified on the PC with the Coherence interface unit for
  `fileSignature: Data?` installed: Freeform opens, and its menus, sidebar and canvas take clicks.
  `host/swiftvalue` lends a value holding a weak reference and an outer nil.

## [0.6.32] - 2026-12-10

### Changed
- `docs/app-sweep-2026-12-10.md` and README: Reminders also crashes at launch on a rerun (before any click), and where it faults: an unnamed native `RemindersUICore` function at `+0x8194f0` reads a 0 as its 7th stack argument pointer.

## [0.6.31] - 2026-12-10

### Added
- `docs/app-sweep-2026-12-10.md`: every built-in app on the PC (runtime 0.6.28) opened and driven like a user; 55 of 65 pass, Freeform (at launch) and Reminders (sidebar clicks) crash, 8 skipped, and the background agent `findmylocateagent` crashed 9 times. Linked from the README's test results and Remaining Work.

## [0.6.30] - 2026-12-10

### Fixed
- Runtime tests run from a checkout whose path contains a space (e.g. "Source Code"): the Makefile quotes the `OUT`/`LIB`/`M27`/`B` paths of `jitlocktest`, `aot`, `test-guest`, `legacy-dyld-test`, `indexed-mulhigh-test`, `wx-cow-test` and `jit-arena-test`, and `tests/host/jit-arena.sh` passes its inserted dylib through a space-free symlink (`run-async.sh` splits `M27_ENV` on spaces), removed on exit.
- `include/m27/macho.h` defines `LC_FUNCTION_VARIANTS` (0x37), `LC_FUNCTION_VARIANT_FIXUPS` (0x38) and `LC_LAZY_LOAD_DYLIB_INFO` (0x3A) when the SDK's `loader.h` lacks them (the Command Line Tools' older SDK), with the macOS 27 SDK's values.

## [0.6.29] - 2026-12-10

### Changed
- README: System Report → Graphics/Displays screenshot from the PC (`docs/images/m27pc/sysreport-graphics.png`: RX 580 8 GB, Metal 2, 2560 × 1440 at 60 Hz, display serial blacked out).
- README: App Store Pass on runtime 0.6.28 (app pages open without the `swift_retain(0x2)` crash; installing not tested yet), removed from Remaining Work.

## [0.6.28] - 2026-12-09

### Fixed
- App Store crash when opening an app's page (`swift_retain(0x2)`): native `AppStoreKit.ProductTopLockup.expandedOfferTitles`
  returns `(String?, String?)?`, whose nil is String's second extra inhabitant (word 1 = 2 on x86_64, 1 on arm64e), and the
  guest retained the 2. Its row in the Swift call map (`swiftcall_gen.inc`) converts that value, but no plan was ever bound to
  its row: `make_plan` now binds `p->swiftcall` (`m27_swiftcall_bind`) for Swift functions, so `native_call` converts the
  listed results and arguments. `host/swiftvalue` covers `(String?, String?)?` and `String??` values.

## [0.6.27] - 2026-12-09

### Changed
- README: the Screenshots section (About This Mac, System Report Wi-Fi and Bluetooth, HackinMac Tool, AirDrop) now comes before the Mac Pro 7,1 Development Progress section.

## [0.6.26] - 2026-12-09

### Changed
- README: Continuity Camera passes wireless and wired on the PC. It needs the Bluetooth LE channel fix for `bluetoothd`/`nearbyd` (the `com.zxystd.ibtchanfix` boot daemon) and IntelBTPatcher 2.6.4, plus a one-time USB onboarding on a Mac with no built-in camera. Both fixes are only on the PC so far; shipping them in the image is a new Remaining Work item.
- README: the HackinMac Tool screenshot caption no longer shows the old app name `z.OC-Auxiliary-Tools`.
- README review: the Bluetooth kext versions in Proof Hardware (IntelBTPatcher 2.6.4 on the PC, 2.4.0 pinned in the image, instead of 2.6.2), a shorter Continuity row, the screenshots dated 2026-12-08/09, and the Continuity results in Remaining Work → Hardware validation.
- README: Handoff passes (Continuity row), and a new iServices row (iMessage, FaceTime and iCloud pass on 2026-12-09; the App Store crashes when opening an app to install, now in Remaining Work); Universal Control, Sidecar and iPhone Mirroring are still untested.
- README: Remaining Work now says what is left for each item and links its open issue (#2, #3, #5, #7, #13, #14, #16, #17, #19, #20, #21), and adds the first-boot Setup Assistant stop (#20) and the Safari Downloads popover (#19).

## [0.6.25] - 2026-12-09

### Changed
- README: Continuity status row (AirDrop and Universal Clipboard pass in both directions; Handoff, Universal Control, Sidecar, Continuity Camera and iPhone Mirroring not tested yet) and an AirDrop screenshot from the PC (`docs/images/m27pc/airdrop.png`).

## [0.6.24] - 2026-12-09

### Fixed
- `libm27.dylib`: handle `Swift.Error` existentials (`kind == 0x303`, `SpecialProtocol::Error`) in `selected()` and `!r->existentials` `collect()` (`src/swiftvalue/Recipe.c`), so `Optional<Error>` and `Optional<Optional<Error>>` convert extra-inhabitant tags (`2 <-> 1`, e.g., `AsyncThrowingStream<Error?, Error>.Iterator.next()` returning `.none` to `sharingd` AirDrop send) instead of leaking `2` into `swift_errorRetain`.

## [0.6.23] - 2026-12-09

### Fixed
- `libm27.dylib`: bump `M27_NATIVE_STACK_WORDS` from 24 to 40 (320 bytes, covering up to 48 integer arguments) and have `sitepack_scan` accept aligned calls exceeding `M27_NATIVE_STACK_WORDS` (`src/swiftcc.c`), fixing stack truncation on `SFAirDropReceive.AskRequest.init(...)` (32 stack words) where `urlItems` (`Set<URL>`) at `[sp, #0xc0]` was left uncopied and crashed `swift_cvw_initWithCopy`.

## [0.6.22] - 2026-12-09

### Fixed
- `libm27.dylib`: follow direct `BL` calls in `a64_x86_live_in` (`src/a64_regs.c`) so Swift protocol witness thunks that frame-call an indirect-return implementation (such as `AskRequest.init(from:)` during AirDrop receive decoding) preserve `x8` instead of substituting `noret_area`.

## [0.6.21] — 2026-12-09

### Added
- Runtime diagnostics for the sharingd AirDrop receive crash (issue #22): a fatal fault's report prints the 32 bytes
  behind guest x0 and x1, and a Swift value survey report prints up to 64 bytes of the value and the walked type, so
  the next crash shows the `TransferType?` value sharingd passed to native `appendInterpolation`.

## [0.6.20] — 2026-12-08

### Added
- Runtime: a fatal fault's report walks the guest frame chain from x29 (up to 24 frames, each read with
  `mach_vm_read_overwrite`) and prints x20, x29 and sp with x0..x7, so a crash inside a native callee names the guest
  code that made the call. For the two AirDrop receive crashes in sharingd, the innermost guest lr is a String
  logging helper with 947 callers. New test `guest/guestbt` (JIT, `--interp`, AOT).

## [0.6.19] — 2026-12-08

### Fixed
- `macos27tool-runtime`: `generated.lock` carries the new sha256 of `src/aggspi_gen.inc` after the 0.6.18
  `_SFProcessCanShareURL` row change; without it the m27-contract check failed ("edited by hand, or not re-exported").

### Added
- `guest/aggspi6` gains an `sf-share` case: a native stand-in with the real prototype `(NSURL *, audit_token_t)` checks
  the URL and all eight token words. JIT, `--interp` and AOT match native arm64; with the old row all three crash like
  sharingd did. `docs/ISSUES.md` records the sharingd SIGSEGV and the fix.

## [0.6.18] — 2026-12-08

### Fixed
- `macos27tool-runtime`: fix `_SFProcessCanShareURL` signature in `src/aggspi_gen.inc` (`"B^v" AUDIT_TOKEN` instead of `"B" AUDIT_TOKEN "^v"`), fixing `sharingd` `SIGSEGV` crashes in `objc_retain` when AirDrop / Share Sheet checks file URLs.

## [0.6.17] — 2026-12-08

### Changed
- README: HackinMac Tool links point to its renamed repository, https://github.com/minhnhan-tran/HackinMac-Tool.

## [0.6.16] — 2026-12-08

### Changed
- README: the HackinMac Tool screenshot caption and Credits link to its repository, https://github.com/minhnhan-tran/OCAuxiliaryTools.

## [0.6.15] — 2026-12-08

### Changed
- README: retook the HackinMac Tool home page screenshot (now with the Storage section); serial number and MAC addresses blacked out.

## [0.6.14] — 2026-12-08

### Added
- README: HackinMac Tool home page screenshot from the PC (`docs/images/m27pc/hackinmac-tool.png`), serial number and MAC addresses blacked out.

## [0.6.13] — 2026-12-08

### Added
- README: screenshots from the PC (About This Mac, System Report Wi-Fi and Bluetooth) in `docs/images/m27pc/`, with serial numbers, MAC addresses and device names blacked out.

### Changed
- README hardware results: Bluetooth pairing (AirPods 4) and audio tested 2026-12-08; Remaining Work now lists only the USB port map among peripherals.

## [0.6.12] — 2026-12-08

### Changed
- README hardware test results: added the 2026-12-07 full-system retest on a fresh 0.6.10 install (CPU sustained load, 180 s GPU stress, disks, Ethernet, Wi-Fi, Bluetooth). Remaining Work now lists the open items: Wi-Fi large-download stall and Bluetooth on the first boot (#21).

## [0.6.11] — 2026-12-08

### Fixed
- `install --esp-empty`: hardware overlays were still given the target's EFI partition as their `esp` root, so an overlay with EFI files would have written the partition meant to stay empty; they now get `esp_root` (WORK/esp). The macpro71 target selects no overlays, so the stick's current kit is not affected.
- `copy-esp`: a failed mount, `ditto` or `bless` is reported with its exit code (2, 3, 4) and both partitions are unmounted, instead of an uncaught error. A failed `bless` says the copy is complete.

## [0.6.10] — 2026-12-08

### Changed
- Re-pin `m27_runtime` (26B131) to `m27-runtime-26B131-20261208-bd44162` (sha256 `b1ff555c…`), built from bd441624 in embed mode (`--require-dyld-fix`, x86 cache, OS/App cryptexes): 963 programs, launchd/xpcproxy stubs, dyld fix. Step-1 rebuild before the golden image whose kit carries `install --esp-empty`, `copy-esp` and `opencore-macpro71` r8.

## [0.6.9] — 2026-12-08

### Added
- `macOS27Tool copy-esp --from <stick> --to <internal>`: copies the stick's OpenCore EFI onto the internal disk's EFI partition (left empty by `install --esp-empty`) and sets it as the start-up disk. It checks both partitions (OpenCore on the source; the target internal, fixed and on another disk), moves what the target holds aside to `EFI-before-copy-DATE` (never removes it), copies with `ditto --norsrc --noextattr --noacl`, and compares every file's sha256 before `bless`. `--dry-run`, `--no-bless`, `--confirm COPY`. Documented in docs/commands.md.

## [0.6.8] — 2026-12-07

### Added
- `macOS27Tool install --esp-empty`, and the stick's `install` launcher passes it: the internal disk's EFI partition is created by `diskutil partitionDisk` as before but left empty, and the start-up disk is not set, so the PC keeps starting the stick's OpenCore. The kit's generated ESP is assembled in WORK/esp instead (`esp_root`): `boot-and-esp`, the posts' `ESP=`, and `efi-bundle`'s setting-reason check all use it, and a resumed install copies the failed run's WORK/esp. Options flow `install` → `golden-assemble.sh --esp-empty` → `kit.py render --esp-empty` → `config['esp_empty']`. Without the option nothing changes.

## [0.6.7] — 2026-12-07

### Fixed
- macpro71: Bluetooth stopped working after a reinstall (Intel `8087:0032`; bluetoothd retried it for 15 s, then exited, every 17 s). `opencore-macpro71` r8: the BlueToolFixup NVRAM key is `bluetoothInternalControllerInfo` (r6 wrote `bluetoothinternalControllerinfo`, which nothing reads; now deleted). It and `bluetoothExternalDongleFailed` are in NVRAM Delete too, so OpenCore resets them every boot; before, a `bluetoothExternalDongleFailed=01` left behind by bluetoothd stayed set. Reasons for the new rows in `pipeline/targets/macpro71.json`.

## [0.6.6] — 2026-12-07

### Fixed
- `golden-gate-ntfs-noauto` is an oclp-hook recipe but was listed after post recipes (behind `golden-gate-fat-kext-mount`), so golden-run refused the macpro71 set: "a post recipe precedes an oclp-hook recipe". It now follows the last oclp-hook, `golden-gate-native-identities`, in the macpro71 set and `pipeline/order.txt`. `test_shipped_golden_sets_are_in_run_order` now covers the macpro71 set too, and fails on the old order.

## [0.6.5] — 2026-12-07

### Changed
- Re-pin `m27_runtime` (26B131) to `m27-runtime-26B131-20261207-7efe611` (sha256 `0989a11c…`), built from 7efe6110 in embed mode (`--require-dyld-fix`, x86 cache, OS/App cryptexes): 963 programs, launchd/xpcproxy stubs, dyld fix. Runtime sources are unchanged since 76c9feda; this is the step-1 rebuild before the golden image that carries `golden-gate-ntfs-noauto` (#20). Revisions +1 for golden-gate-userspace, macos27tool-opencore, macos27tool-runtime.

## [0.6.4] — 2026-12-07

### Fixed
- `golden-gate-ntfs-noauto`'s hook read the expect pair from `../edits/ntfs-info.json`, but the builder stages only a recipe's `src/` (`share/hooks/NN-name/`), so the golden build would have stopped there. `noauto.py` now carries the pair itself, and the tests require it to equal the spec's and nothing in `src/` to reach outside it.

## [0.6.3] — 2026-12-07

### Fixed
- macpro71: a fresh install with an NTFS disk attached (e.g. a Windows disk) no longer stops at Setup Assistant's Language pane with Next disabled (#20). New recipe `golden-gate-ntfs-noauto` (oclp-hook) sets `autodiskmount = false` on ntfs.fs's media types. macOS 27 mounts NTFS only through FSKit, that mount never returns in `lifs.kext`, and DiskArbitration, which handles requests one at a time, held the RAM disk Setup Assistant attaches behind it. NTFS volumes no longer mount by themselves. Listed in the macpro71 set and `pipeline/order.txt`, right after `golden-gate-fat-kext-mount`; `docs/PATCHES.md`, `docs/MANIFEST.md` and `patches/TRACKER.md` regenerated.

## [0.6.2] — 2026-12-07

### Fixed
- In a numbered list (the disk picker) a choice that cannot be taken shows its `-` under the numbers' last digit, not one column right of it, so its row lines up with the table.

### Added
- `docs/images/install-console-0.6.png`: the 0.6 install console (fake disks and copy, rendered with `M27_RECORD`).

## [0.6.1] — 2026-12-07

### Fixed
- The install header names the Mac: it read a `model` key no profile has, so the model never showed; it now takes the target's model as the erase summary does (`m27 installer 0.6.1 · macOS 27 (26B131) · MacPro7,1 (macpro71)`).

## [0.6.0] — 2026-12-07

### Added
- Install console refresh. A header line names what is installed (`m27 installer 0.6.0 · macOS 27 (26B131)`). The disk picker is a lined-up table (disk, bus NVMe/SATA/USB, model, size, what is on it: `APFS "Macintosh HD"`, `NTFS/FAT`, `empty`); a refused disk, such as the installer stick, still shows why. A summary (disk, macOS build, model, packs) precedes `Type ERASE to continue:`.
- The System copy's line shows its pace (`6.2 GB / 14.8 GB  9.4 MB/s`), the footer's time left comes from that pace (smoothed) plus the later phases' budgets instead of the copy's fixed 380 s budget, and the phase bar moves with the copied bytes. A copy slower than 40 MB/s after 30 s adds one dim line under it: `Reading the stick at USB 2 speed — a rear USB 3 port is about 5× faster`.

### Changed
- The security statement prints in a panel (Rich) or wrapped between words to the terminal, never mid-word ("Sys/tem", "sea/led"); the text itself is unchanged.
- The spinner is a turning quarter block (`▖▘▝▗`) on a UTF-8 terminal; `-\\|/` with `M27_ASCII=1` or elsewhere.

### Fixed
- The System copy's byte bar never showed on a real install (only a spinner and a frozen `18% … about 1h 56m left` for half an hour): `pipeline/stages/golden-image.py`'s `Commands.run` held a command's output until it exited, so hdiutil's attach line, which names the image the bar measures, reached the installer's view only after the copy. Output now passes line by line as it comes; the per-command log and return values are unchanged. The attach-line pattern also accepts tabs and a mount path with spaces.

## [0.5.53] — 2026-12-07

### Fixed
- `pipeline/stick-update`'s runtime completion hands `m27-runtime-on-mac` a real archive folder: a copy of the kit's `m27_runtime` as `payload/` (the tool refuses a symlinked one), with this checkout's `macos27tool-runtime` `tools/` and `build/` (`m27-stub`, which the payload's `stub_sha256` names) beside it, and its own `embed/manifest.json`; the `embed/stubs` and `replace/` it makes are copied back into the kit's copy. 0.5.51 passed a symlinked payload alone, so completing a copy that needed it would have failed. The test checks the folder's shape and the copy-back.

## [0.5.52] — 2026-12-07

### Changed
- Re-pinned `pipeline/inputs/golden/26B131/m27_runtime` to `m27-runtime-26B131-20261207-76c9fed` (`37b9a9e0…`), an embed-mode payload: `m27-image-payload --require-dyld-fix --x86-cache` (Rosetta's x86_64 cache 262FA161) `--cryptex OS= --cryptex App=` from a clean worktree of 76c9feda, as `docs/stick-update.md` now says. It lists 963 programs (required `sbin/launchd` and `usr/libexec/xpcproxy`, whose stub carries `com.apple.apfs.get-dev-by-role`; 24 in the OS cryptex, 2 in the App cryptex), so the 0.5.51 `stick-update` completion fills their stubs. The 0.5.50 pin (43189da7, `--no-embed`) listed none. Revision bumps for the patches that take it: golden-gate-userspace r99, macos27tool-opencore r89, macos27tool-runtime r97; `docs/PATCHES.md`, `docs/MANIFEST.md` and `patches/TRACKER.md` regenerated.

## [0.5.51] — 2026-12-07

### Fixed
- `pipeline/stick-update` completes the kit's `m27_runtime` before writing it: each copy in the share (`hooks/*/inputs`, `post/*/inputs`) gets `embed/stubs` and `replace/dyld` from `m27-runtime-on-mac`, run against the pinned golden_gate_userspace images as `pipeline/make-on-mac` does. The 0.5.48 stick update wrote the golden run's kit as the builder VM left it (stubs empty), so a fresh install from it had an arm64-only `/sbin/launchd`: M27Exec sent PID 1 to `/usr/libexec/m27`, APFS refused its Preboot lookup (`handle_get_dev_by_role: disk3s2 This operation needs entitlement`, the entitlement is in launchd's stub), ignition failed and the first boot panicked (`m27[1] fatal signal 6`, no libSystem). It now refuses, with exit 2 and before touching the drive, a copy whose `embed/manifest.json` lists no programs or does not require `sbin/launchd` and `usr/libexec/xpcproxy`, and any copy still missing their stubs after completion; `--dry-run` reports `would complete`.

### Changed
- `pipeline/make-on-mac`: the `m27_runtime` completion is module-level (`complete_runtime`, `root_view`, and `stub_problems`, which names why a payload cannot give an install launchd's and xpcproxy's stubs), so `stick-update` runs the same step.
- `docs/stick-update.md` step 1 builds the runtime payload in embed mode (`--x86-cache` from `rosetta.dmg`, `--cryptex OS=`/`App=`) instead of `--no-embed`, whose empty program list is what left fresh installs without launchd's stub; step 3 describes the completion and the refusals.

## [0.5.50] — 2026-12-06

### Changed
- `docs/`: the current target is the Mac Pro 7,1 (`macpro71`) throughout: `architecture.md` diagram target, `building.md` build example (`macpro71-26B131.json`, with the MacBook Pro 9,2 assembly noted as the older alpha target), and `PATCHES.md` regenerated (golden-gate-userspace r98, macos27tool-opencore r88, macos27tool-runtime r96).

## [0.5.49] — 2026-12-06

### Changed
- `docs/install.md`: the Requirements target and the install steps name the Mac Pro 7,1 (`MacPro7,1`, the `macpro71` profile), the current development target, instead of the MacBook Pro (13-inch, Mid 2012); step 3 starts the PC from the USB drive and picks **m27 Installer** in the OpenCore picker (not Option > EFI Boot, which is Apple firmware).

## [0.5.48] — 2026-12-06

### Added
- `docs/stick-update.md`: the runtime → golden image → stick procedure used for 0.5.46 (payload from a clean HEAD worktree, `pipeline/latest` re-pin, builder-VM golden run with `VM_DISK_NEED_GB=8 M27_DISK_FLOOR_GB=5 MACOS27_LOCAL_PINS=…` on the 119 GB HacktinVM, stick update keeping its EFI partition), linked from `docs/building.md`.
- `pipeline/stick-update RUN`: writes a committed golden run's kit to an existing USB installer's M27 volume (`kit/`, `m27/`, `stick.json`, manifest) via `stick.write_kit`, never the EFI partition or M27BOOT; as root it hashes the EFI partition before and after (exit 5 if it changed). Refuses (exit 2, nothing written) a run that did not commit, a drive that is not mounted / internal / HacktinVM / for another assembly, a run whose `m27_runtime` is not the payload pinned now (#18), and uncommitted changes that would ship in `m27/`. Tests `pipeline/tests/test_stick_update.py`.

## [0.5.47] — 2026-12-06

### Added
- `/Volumes/M27/install` shows the USB installer's version once the drive has been checked against its manifest, before the erase statement: `USB installer  macOS27Tool <version>[, release <v> | dev <commit>][, kit <when>]` (from `release.json` / `stick.json`; also a `drive.version` event). `builder.installer_version`; test `test_install_shows_the_usb_installer_version_after_its_manifest_check`.

## [0.5.46] — 2026-12-06

### Changed
- Re-pinned `pipeline/inputs/golden/26B131/m27_runtime` to `m27-runtime-26B131-20261206-43189da` (`40caf5e0…`, manifest `c5c8f503…`), built by `m27-image-payload --no-embed --require-dyld-fix` from a clean worktree of 43189da7 against golden-gate-userspace's `filesystem.dmg`. Images and the USB kit now carry the runtime fixes 0.5.18–0.5.35 (#18) instead of the Nov 30 `b4e39799` payload. golden-gate-userspace r98, macos27tool-opencore r88, macos27tool-runtime r96.

## [0.5.45] — 2026-12-06

### Fixed
- `pipeline/lock.py` `pin_key`: the local-pin key is built from resolved paths, so a lock folder reached through a symlinked checkout (the golden run's `/tmp/m27repo`) finds its `MACOS27_LOCAL_PINS` entry. Before, the input stage rejected `kernel_repair_efi` against the tracked `acc92dff…` even with the latest local pin set. Input stage passes with `c1189459…`.

## [0.5.44] — 2026-12-06

### Fixed
- Test suites pass on m27pc (Intel, macOS 27, Python 3.14) with zero failures: `pipeline/tests` (631), `tools/macOS27Tool`, `live-text`, `metal-argbuf`, `shared-cache`, `ssdimg`, `display-fixes`.
- `pipeline/ci`: the in-tree doctor runs under the interpreter its own place needs (`tools/macOS27Tool/data/host.json`: build 3.14, kit 3.12), so `test_doctor_runs_in_the_tree` no longer depends on the host's place.
- `tools/shared-cache`: the Xcode-less fallback to the Command Line Tools' libLTO (only when Xcode's is absent); the x86_64 decode leg of `EquivalenceTests` uses a universal python3 (an arm64-only interpreter cannot run under `arch -x86_64`).
- `tools/live-text`: the two recognition tests assert the Rosetta/Apple-silicon result and skip on native Intel, where x86_64 Espresso uses its GPU backend and returns different text.
- `tools/metal-argbuf`: the Metal probe tests run libargbuf under Rosetta on Apple silicon and skip on native Intel (AMD GPU, Metal 2; the shim aborts there).

## [0.5.43] — 2026-12-06

### Added
- `golden-gate-applehda` r1 (macpro71 pack, issue #17): Apple's AppleHDA.kext 600.2 from Kernel Debug Kit 25A5279m (new rows `kdk_25a5279m`, download, and `applehda`, made on the Mac by `patches/golden-gate-applehda/make`), Apple-signed and unchanged, installed into System/Library/Extensions; its hook relinks the System kernel collection with Tahoe kmutil as darwin27-kernel does, before golden-gate-amd-media-gl edits it. AppleALC layout 1 then drives the ALC892's analog outputs and inputs without OCLP root patching. Live-tested on m27pc (27.2.1): AppleHDA loaded, Built-in Output/Line Output/Line Input/Microphone present, playback works.

### Fixed
- `golden-gate-amd-metal-polaris` patch.json revision 3, matching its r3 README entry (0.5.42 left it at 2, so `patches.py check` failed).
- Host-independent tests on m27pc (Intel, macOS 27 with m27): `test_golden_image` / `test_golden_target` no longer assume the arm64 builder's `bless --mount` snapshot form; `test_launcher` accepts the help of whichever front door the host has (`verify` on macOS 27 with m27); `pipeline/ci`'s doctor check runs with `M27_ANYWHERE`, so CI passes in a checkout on any Mac. `test_fat_esp` attaches with `-nomount` and mounts the FAT image itself (`mount -t msdos`, falling back to `diskutil mount`): on macOS 27 with m27, diskarbitrationd's FAT mount goes through FSKit and fails with 0x48. `test_codeid_carrier`'s refusal tests skip on a cache the recipe already linked (the test PC's own). The `golden-gate-shared-cache-catalog`, `cache/seeds` and `metal-adapter` tests run their helpers with `sys.executable` instead of a hard-coded `python3.14`. `pipeline/laptops.json`: laptop2's unlisted trial swap (`libm27-imessage-wifi-test`) counted under trials, as `manifest.py` records them.

### Changed
- `pipeline/prelinked_kc.py` / `golden-image.py` / `golden-run`: a set holding a recipe that relinks the System collection (`RELINKERS`: golden-gate-applehda) keys its prelinked collections on that recipe's rows and hook too, and the builder VM captures the SystemKC that recipe linked. Sets without one keep their keys.

## [0.5.42] — 2026-12-06

### Fixed
- Safari's Downloads popover (and other native x86_64 programs) drew Liquid Glass with a clear background on the RX 580 (#19): `golden-gate-amd-metal-polaris` r3 weak-links AMDMTLBronzeDriver to m27's native `libmetal-framebuffer.dylib`, so every Metal client loads the fix. Row `amd_metal_polaris` re-pinned to `amd-metal-polaris-25G342-r3`.

### Added
- `tools/cache-dylib` r11: `extract --weak-dylib PATH`.

## [0.5.40] — 2026-12-05

### Changed
- `opencore-macpro71` README r4.1: records that UTBMap has no `model` key (SMBIOS-independent), that MacPro7,1 is a supported model in macOS 27's PlatformSupport.plist, and that no Apple per-model USB port data applies to it.

## [0.5.39] — 2026-12-05

### Changed
- `opencore-macpro71` README r4.1: the Tahoe USB map (USBToolBox 1.2.0 + UTBMap, 9 ports, XHCI-unsupported for 8086:a3af) is checked on the PC under macOS 27.2.1 and needs no change.

## [0.5.38] — 2026-12-05

### Changed
- Re-pinned all 22 shared-cache producer rows and `llvm_disasm` to artifacts rebuilt from the renamed tree, so no pinned helper still carries an `org.hao.*` identifier and the disassembler is `libm27-x86-disasm.dylib` (tools/shared-cache r98). `shared_cache_swift_reflection_reader` now comes from the helpers folder.

## [0.5.37] — 2026-12-05

### Changed
- Finish the hao->m27 rename in the shared-cache build tooling: code-sign identifiers `org.hao.*` become `org.m27.*` (helpers, consumer/runtime helpers, swift-demangle, witnesses), the LLVM disassembler becomes `libm27-x86-disasm.dylib` (CMake `m27_x86_disasm`), the witness fixture module becomes `M27WitnessFixture`, and arch-gate uses `M27_XCRUN_LOG`. The pinned helper and llvm_disasm artifacts keep their pre-rename names until they are next rebuilt; their pin rows are unchanged.

## [0.5.36] — 2026-12-05

### Fixed
- The `/usr/lib/hao` identity-list copies added in 0.5.35 are now declared in patch.json (macos27tool-runtime r95, golden-gate-native-identities), so the image manifests account for them; the native-identities declaration test counts the copy.

## [0.5.35] — 2026-12-05

### Fixed
- imagent abort on 26B131 images: the codeid carrier in their shared cache predates the hao->m27 rename and reads its identity lists from `/usr/lib/hao`, so IMDPersistenceAgent refused imagent (-67050). `m27-install.py` now also installs `stub-identities` at `/usr/lib/hao/` and golden-gate-native-identities r14 writes `native-identities` there too (separate files, not links, so updates rewrite them).

### Changed
- `pipeline/inputs/common/codeid_carrier` pins codeid-carrier-20261205-79fa0238a55c (reads `/usr/lib/m27`); golden-gate-userspace r97. The next image build uses it.

## [0.5.34] — 2026-12-05
### Fixed
- A sandboxed process no longer spends 200 ms and logs 200 sandbox denials for every m27 diagnostic line it writes.
  - Cause: the shared m27 log lock retried a failed `flock` up to 200 times, 1 ms apart, whatever the error.
  - WebKit's WebContent sandbox denies `flock` with EPERM. On m27pc that made WebContent the top source of sandbox
    denials since boot (`deny(1) file-lock`).
  - Fix: both lock loops now retry only while the lock is actually held by someone else (EWOULDBLOCK).

## [0.5.33] — 2026-12-05
### Fixed
- Weather and WeatherMenu no longer crash on launch.
  - Cause: a guest call into a native function with no known signature copied only 16 guest stack words onto the
    native stack. WeatherKit's x86_64 code at 0x14049b (26B131) reads stack slot 18, as the source of a Swift value
    copy (`__swift_memcpy16_8`). It got a stale word and faulted at address 0 on a background thread.
  - Fix: the default copy is now `M27_NATIVE_STACK_WORDS` = 24 words (32 integer arguments), with the unrolled fast
    path in `bridge_x86_64.S` widened to match. The guest stack has the thread-state block mapped above it, so the
    wider read stays in mapped memory.
  - New `guest/stackargs` check: a 26-argument native call, 18 of them on the stack. It returned 116592201553 instead
    of 356850 before the fix.
  - Verified on m27pc after a reboot: Weather runs and shows its locations, and there are no new Weather or
    WeatherMenu crash reports. Launched on its own, the WeatherMenu login item exits without crashing; Weather now
    shows its own menu-bar scene.

## [0.5.32] — 2026-12-04
### Fixed
- System apps' Liquid Glass popovers on the RX 580 (`golden-gate-native-metal-framebuffer` r6): `libmetal-framebuffer`
  is now loaded into every arm64e app in /System/Applications and /System/Applications/Utilities (64 apps).
  - Calendar's Add Event popover had no glass background: the year view showed through New Event / New Reminder. That
    is the same RenderBox framebuffer-read failure as Maps' Map Modes (r5).
  - Windows, sidebars and menus drew correctly without the library. It leaves pipelines that don't read their
    attachments unchanged.
  - Verified on m27pc after a reboot: Calendar, Notes, System Settings, Music, Photos and Reminders have the library
    mapped and run normally, and Calendar's popover draws with a solid background. No new crashes; the WeatherMenu
    crash was already there.
  - Artifact `native-metal-framebuffer-26B131-r18-p6`. The library is unchanged.

## [0.5.31] — 2026-12-04
### Fixed
- Maps' Map Modes popover on the RX 580 (`golden-gate-native-metal-framebuffer` r5): `libmetal-framebuffer` is now
  loaded into Maps as well.
  - The popover's Liquid Glass is drawn with RenderBox shaders that read the framebuffer. Without the library, the
    glass background was missing in the popover's lower half, so the window behind showed through and overlapped the
    Traffic/Labels rows, and the mode thumbnails had grainy, speckled edges.
  - Verified on m27pc after a reboot: Maps has the library mapped, and the popover draws with a solid glass
    background and clean edges.
  - Row `golden/26B131/native_metal_framebuffer` → artifact `native-metal-framebuffer-26B131-r18-p5`. The library is
    unchanged.

## [0.5.30] — 2026-12-04
### Fixed
- Desktop widgets on the RX 580 (`golden-gate-native-metal-framebuffer` r4): `libmetal-framebuffer` is now loaded
  into NotificationCenter as well.
  - NotificationCenter hosts and draws the desktop widgets with RenderBox shaders that read the framebuffer. Without
    the library, every widget showed as an empty grey tile: the frames were there, the content was not. This is the
    same root cause as the blank menu-bar icons fixed in 0.5.22 (ControlCenter).
  - Verified on m27pc after a reboot: NotificationCenter has the library mapped, and the calendar, clock, weather and
    reminders widgets draw their content.
  - Row `golden/26B131/native_metal_framebuffer` → artifact `native-metal-framebuffer-26B131-r18-p4`. The library is
    unchanged; only the `.programs` list grew.

## [0.5.29] — 2026-12-04
### Fixed
- m27 runtime `generated.lock`: added the missing entry for `src/swiftcall_gen.inc`. It was committed in 0.5.7
  without one, so `host/contract` failed. It comes from the same 26B131 export as `src/swiftwalk_gen.inc` (export id
  `f40b847154bd074e`, cache 954AA5DE…). `m27-contract check` now reports "keeps its contract".

## [0.5.28] — 2026-12-04
### Docs
- `docs/ISSUES.md` (WindowManager drag lag): corrected the root-cause attribution. In the original profile, the
  Swift value walk (`certified_patches` → `collect`, reached from the witness, borrow, result and cast bridges)
  took 57.5% of the main thread, and its per-visit `swift_getTypeByMangledName` re-resolution took 33.3%. The
  `native_swift_symbol` eviction (6%) only showed once that was fixed, so it isn't counted in the original profile.

## [0.5.27] — 2026-12-04
### Fixed
- m27 runtime Makefile: `OSO` (`-Wl,-oso_prefix,$(CURDIR)/`) is now quoted too. In a checkout whose path contains a
  space, the `TEST_SWITCHES=1` / `B=build-ts` build failed to link. The guest tests that need the test-switch build
  (`svfacts`, `svpolicy`, `nativesig`, `eh`, `aotdefault`, `nojit`, …) had been run against the release build, which
  ignores `M27_SWIFT_VALUE_STRICT` and the other test switches ("ignored (open process)"). That's why they crashed or
  aborted.

### Docs
- `tools/macos27tool-runtime/docs/ISSUES.md`: new section "WindowManager window-drag lag: per-update bridge overhead
  (0.5.23–0.5.25)". It names the root-cause code paths (cast-walk type facts, `native_swift_symbol` memo eviction),
  the original-code profile split (m27 overhead 82% of the main thread), and the commits/s measurement.

## [0.5.26] — 2026-12-04
### Fixed
- m27 runtime Makefile: `REPRO` (`-ffile-prefix-map=$(CURDIR)=.`) is now quoted. In a checkout whose path contains
  a space, it split into two arguments and broke `fuzz-smoke` and the AOT CPU-profile builds. `make` and
  `make fuzz-smoke` now work from the real path.

### Measured
- WindowManager on m27pc during a 5 s window drag, counting Core Animation commits with dtrace, before vs after
  0.5.23–0.5.25 (same boot conditions, caches rebuilt): 17.2 → 32–34 commits/s, 64–68 → 32–38 ms CPU per commit.

## [0.5.25] — 2026-12-04
### Changed
- m27 runtime: `native_swift_symbol`, asked on every guest call into a native function, now remembers its answer
  in a hashed 4-way table (4096 sets) instead of a direct-mapped one indexed by `pc >> 2`. The old table aliased
  functions 16 KB apart, so a UI process calling across many frameworks re-ran `dladdr`, a dyld symbol-table scan.
  WindowManager on m27pc spent about 6% of its main thread in `dladdr`/`findClosestDefinedSymbol` during a window
  drag. The full `tests/check.sh` run shows 19 failures; all 19 fail identically on 0.5.22 (`ba7d2587`).

## [0.5.24] — 2026-12-04
### Fixed
- m27 runtime (0.5.23 memo): `resilient_string_enum` could memoize a "not a String enum" verdict that was only
  temporary. That happened when a nested field type of the payload didn't resolve yet, or Swift reflection wasn't
  available. `string_payload` now reports such cases as unresolved, and they're retried instead of recorded.

## [0.5.23] — 2026-12-04
### Changed
- m27 runtime: the Swift value walk around every guest `swift_dynamicCast` no longer re-resolves enum payload
  types per value. `enum_cases` and `resilient_string_enum` derive their per-type facts from metadata once and
  keep them in a lock-free per-type memo (`src/swiftvalue/TypeMemo.h`). Unresolved payload names and the
  loaded-image check are still evaluated on every call. On m27pc, WindowManager spent about a third of its main
  thread in this walk during a window drag (`swift_getTypeByMangledName` under `enum_cases` and
  `resilient_string_enum`, on every Core Animation commit). On the M3 (JIT), a cast-heavy guest benchmark over
  Foundation resilient enums dropped from 18.1–19.0 s to 7.4–7.9 s. New unit test `test_typememo` (8-thread
  race, full probe window). `guest/optwitness` and `host/swiftlayout` fail the same way without this change.

## [0.5.22] — 2026-12-04
### Fixed
- Wi-Fi/network and Bluetooth icons missing from the menu bar on the RX 580 PC. Those items are ControlCenter's, and
  their icons are drawn by RenderBox shaders that read the framebuffer. The AMD driver draws those empty, so the
  items were in the menu bar but blank (clicking the empty Bluetooth slot still opened its popup).
  `golden-gate-native-metal-framebuffer` r3 adds `ControlCenter` to `libmetal-framebuffer.programs` (artifact
  `native-metal-framebuffer-26B131-r18-p3`, same r18 library). Reproduced on m27pc: ControlCenter started with the
  library draws both icons, started without it they're blank. Loading it after startup has no effect, and
  MenuBarAgent doesn't need it. Test `Programs` pins the list.

## [0.5.21] — 2026-12-04
### Added
- `tools/macos27tool-runtime/tests/guest/metaldevice`: a translated arm64e program must get the same Metal device as
  native (`MTLCreateSystemDefaultDevice`, `MTLCopyAllDevices`, a cleared 128×128 render target) and a RenderBox
  `RBDevice`, under JIT, `--interp` and AOT (issue #15). Passes on the M3 and on the RX 580 PC (`AMD Radeon RX 580`,
  same output as native x86_64). On the PC, a probe injected into the freshly relaunched translated Dock read back
  `MTLCopyAllDevices` = 1 (`AMD Radeon RX 580`) and `+[RBDevice sharedDefaultDevice]` = `RBDevice`, with no Metal or
  GPU errors from Dock or DockHelper in the log.

## [0.5.20] — 2026-12-04
### Fixed
- `golden-gate-native-metal-framebuffer` r2: the Dock's right-click menu had no glass background on the RX 580 (issue #15).
  The menu window belongs to `DockHelper`, which draws the glass with RenderBox shaders that read the framebuffer; the
  AMD driver accepts those shaders but draws them empty, and m27 loaded `libmetal-framebuffer.dylib` into
  `iconservicesagent` only. `libmetal-framebuffer.programs` now also lists `DockHelper` (row artifact
  `native-metal-framebuffer-26B131-r18-p2`, same r18 library). Verified on the PC: DockHelper maps the library and
  the Dock menu draws its glass. Test `Programs` pins the list.

## [0.5.19] — 2026-12-04

### Fixed
- `patches/golden-gate-amd-metal-polaris` (r2), `pipeline/inputs/25G342/amd_metal_polaris` (row `amd-metal-polaris-25G342-r2`): Liquid Glass ABAB flicker / black Finder sidebar on the RX 580 (Issue #1). New `src/managed_to_shared.py` re-encodes the inner-initializer argument setup in `-[BronzeMtlDevice newBufferWithLength:options:]` and `newBufferWithBytes:length:options:` (22 bytes each, in place) to add `and r9b, 0xef`, so `MTLResourceStorageModeManaged` buffers are created `Shared`. macOS 27 QuartzCore writes the glass vertex/uniform ring buffers (Managed on a discrete GPU) after or outside its `didModifyRange:` flushes, so the GPU drew glass from stale data on alternate frames. Verified on the PC after reboot: Finder-sidebar hover, 5 captures, 0 luminance jumps (was 2/2/40 per capture).

## [0.5.18] — 2026-12-03

### Fixed
- `tools/macos27tool-runtime/src/narrowret_extra.inc`, `docs/ISSUES.md`: add `{"__CPSEqualProcess", 'B'}` narrow-return mask. Native `x86_64` `_CPSEqualProcess` returns `Boolean` in `al` while leaving bits 8..63 of `rax` dirty (e.g. `0x021dfff84a2ae900`, `al=0x00`, `w0=0x4a2ae900`); `arm64e` `Dock` tests full 32-bit `w0` (`cbnz w0` in `handleApplicationDeathNotification:time:data:asn:`, plus 9 other call sites), causing every unrelated process exit to strip running-app indicator dots one by one across the Dock.
- `patches/opencore-macpro71` (r7), `pipeline/targets/macpro71.json`: remove `memtab,pci` from `RestrictEvents` `revpatch` (`sbvmm,cpuname`). `memtab`/`pci` rewrite `MacPro7,1` → `HacPro7,1` inside `System Information.app` via kernel `cs_validate_page`, breaking `m27`'s userspace SHA-256 CodeDirectory page hash check (page 10, `0x28000`) and preventing `System Report` from opening in System Settings.

### Changed
- `README.md`: document the root cause of the RX 580 `PerformanceStatistics` `"Total Power(W)"` inflation (`2.56×` scaling mismatch between `AMDRadeonX4100HWLibs.kext`'s Q8.8 `Watts × 256` SMU telemetry and `AMDRadeonX4000.kext`'s `/ 100` divisor; telemetry-only, SMU limits unaffected).

## [0.5.17] — 2026-12-03

### Added
- `patches/golden-gate-amd-media-gl` r3, `pipeline/inputs/25G342/amd_media_gl`, `pipeline/release-classes.json`: integrate the 23 Tahoe `25G342` OpenCL GPU / `3425AMD` / `CVMServer` donor files into row `amd_media_gl` (`store/artifacts/amd-media-gl-25G342-r3`, 27 files total) and `src/kc-hook.sh`:
  - Cache-cut `OpenGL 3425AMD/libLLVMContainer.dylib` and `OpenCL 3425AMD/libcl2module.dylib` from `tahoe_os_cache_x86_64h` (`tools/cache-dylib` + `check.py --cpu haswell`, ad-hoc signed).
  - Extract `libCLVMAMDilPlugin.dylib`, `AMDil.dylib`, `OpenGL 3425AMD/CVMCompiler`, and `OpenGL 3425AMD/libCoreVMClient.mono.dylib` from `installer` (`InstallAssistant.pkg`), relabel `x86_64h → x86_64`, and sign ad hoc.
  - Install Tahoe's untouched Apple-signed universal `CVMServer`, 14 `OpenCL.framework` `cl_kernel.amd*.pch` / `runtime.amdil*.bc` resources, and `com.apple.cvmsCompAgent3425AMD_x86_64{,_1}.plist` LaunchAgents (`0644` restricted).
  - Updated `patches/golden-gate-amd-media-gl/tests/test_amd_media_gl.py`, `docs/PATCHES.md`, `patches/TRACKER.md`, `docs/MANIFEST.md`, and `README.md` (`Hardware Test Results` OpenCL row updated from Fail to Pass after live verification on `m27pc` snapshot `XID 791242`).

## [0.5.16] — 2026-12-03

### Changed
- `README.md`: update `Hardware Test Results` with the 2026-12-03 RX 580 GPU retest on `m27pc` (`26B131`, `libm27.dylib` `0.5.14`), covering Metal (`x86_64` & `arm64e`), `libmetal-framebuffer.dylib` (`360/360`), CoreImage/`IOSurface`, Display & `AppleGFXHDA` HDMI audio, VCE/UVD hardware H.264 & HEVC encode/decode, OpenGL 4.1 (`AMDRadeonX4000GLDriver`), and the OpenCL `cvms_element_build_from_source` (`-11`) limitation.

## [0.5.15] — 2026-12-03

### Changed
- `pipeline/inputs`, `pipeline/release-classes.json`, `pipeline/unpack/qemu-reference.plist`, `tools/kernel-foundation/vm_esp.py`: bump pinned OpenCore RELEASE/DEBUG inputs from `1.0.5` to `1.0.8`, add `HideVerbose: false` on `UEFI.Drivers` entries required by OpenCore `1.0.8` `ocvalidate`, and refresh `qemu_reference_efi`.
- `pipeline/stages/build-efi.py`, `pipeline/targets/macpro71.json`, `patches/opencore-macpro71` r6: sync live PC OpenCore `1.0.8` EFI changes (`ResetNvramEntry.efi` via `efi_build.extra_drivers`, `HideVerbose: false` on `UEFI.Drivers`, `RestrictEvents` `revpatch=sbvmm,memtab,pci,cpuname` under `4D1FDA02-...`, and `BlueToolFixup` NVRAM keys `bluetoothExternalDongleFailed` and `bluetoothinternalControllerinfo` with documented `opencore_reasons`).

## [0.5.14] — 2026-12-03

### Fixed
- `macos27tool-runtime`: replaced `dladdr()` calls that only inspect the containing Mach-O header or image path
  (`dli_fbase` / `dli_fname`) with `dyld_image_header_containing_address` / `dyld_image_path_containing_address`
  (`m27_dyld_image_header`, `m27_dyld_image_path`, `m27_sv_image_header`, `m27_sv_is_native_addr`), eliminating
  `dyld`'s global lock and linear `NListSymbolTable::findClosestDefinedSymbol` scan on hot Swift value walks.
  Live sampling on `m27pc` (`WindowManager`) showed ~89–100% of active `CA::Transaction::commit` CPU stuck in
  `native_tag_witnesses()` -> `dladdr()` -> `findClosestDefinedSymbol`, causing >600 ms CoreAnimation fence timeouts
  during app/tab switches. Also added a lock-free `MH_DYLIB_IN_CACHE` address memo for `m27_sv_is_native_addr`,
  `m27_gmap` memoization for top-level `scalar_only()` in `Recipe.c`, and lock-free `plan_map` lookup in
  `swiftvalue.c`'s `prepare()`. Deployed to `m27pc` (`disk1s2` snapshot `XID 790015`) and verified live:
  `WindowManager` main-thread `CA::Transaction::commit` dropped from ~89–100% active stalls to 0.0% idle
  (5 samples across 8 app switches) with zero `WindowServer` fence timeouts.

## [0.5.13] — 2026-12-02

### Fixed
- `golden-gate-amd-media-gl` r2: the first hardware video encode after a cold boot on the PC's RX 580 no longer stalls
  for minutes. At WindowServer's first framebuffer open the VCE engine is powered down, so the write enabling its
  timestamp interrupt (`VCE_SYS_INT_EN`) is lost while AMDSupport's `AtiFbInterrupt` keeps its enabled flag set; the
  first encode session's `AtiFbInterrupt::enable(void*)` then skipped `doEnable()` on that flag and every
  `waitForStamp` ran to its 5 s timeout. The recipe's kc-hook now edits AMDSupport in the System kernel collection
  darwin27-kernel links (new `src/edit_vce_irq.py`, `edits/system-kc.json`): the `jne` that skips `doEnable()` becomes
  two `nop`s, so the register is always rewritten. Proven on the PC with the same 2-byte edit made by hand: after a
  cold boot, 4 hardware encoder sessions and all 484 encoder waits released by the interrupt (slowest 7 ms), no
  timeouts. Still not validated from a built image.

### Added
- Edit engine: literal edits take `member`, a fileset entry id (e.g. `com.apple.kext.AMDSupport`), within which `base`
  and `section` resolve, so a kext inside a kernel collection can be edited by symbol. `macho.Image(data, member)`
  reads that member's load commands; offsets stay offsets in the whole collection. Tests in `test_engine.py`
  (`FilesetMember`) and the recipe's `tests/test_amd_media_gl.py` (script and spec write the same bytes).

## [0.5.12] — 2026-12-02

### Changed
- `golden-gate-amd-media-gl` README: the PC's first boot with the recipe installed (from Recovery). Hardware H.264/HEVC
  encode and decode and accelerated OpenGL on the RX 580 work system-wide, but the first hardware encoder of each boot
  stalls about 3 minutes while the kernel logs `waitForStamp` timeouts on the AMD accelerator (stamp 1, `gpu_stamp=0`),
  on 3 of 3 boots. The recipe stays unvalidated until that has a root cause. The root README's Remaining Work entry says
  the same.

## [0.5.11] — 2026-12-02

### Added
- New recipe `golden-gate-amd-media-gl` (macpro71 pack, `requires.gpu` amd-polaris; r1, product, not yet validated)
  gives the PC's RX 580 hardware H.264/HEVC encode and decode through VideoToolbox, and an accelerated OpenGL
  renderer. The extensions base layer's Tahoe AMD bundles have no VA driver code (Tahoe keeps it in its own shared
  cache), and its `AMDRadeonX4000GLDriver` is x86_64h-only, which 27's dyld refuses, so encode/decode sessions
  failed (`-12903` / `-12913`) and OpenGL fell back to the Apple Software Renderer. The recipe cuts
  `AMDRadeonVADriver2`, `AMDRadeonVADriver` and the GL shader compiler `ATIRadeonX4000SCLib.dylib` out of Tahoe
  25G342's x86_64h cache with `tools/cache-dylib`, and relabels the GL driver's CPU subtype to x86_64 (new row
  `amd_media_gl`, made by `patches/golden-gate-amd-media-gl/make`). Proven on the PC per process: hardware encode at
  123 / 154 fps and decode at 663 / 417 fps (H.264 / HEVC, 1080p), OpenGL 4.1 on `AMD Radeon RX 580 OpenGL Engine`.
  Registered in `pipeline/order.txt` and `pipeline/sets/macpro71.txt` after `golden-gate-amd-metal-polaris`;
  `docs/PATCHES.md` and `patches/TRACKER.md` regenerated.

## [0.5.10] — 2026-12-02

### Changed
- `README.md`: added the PC hardware test results for `26B131` (CPU instruction sets, VT-x, power management, Metal, MPS, Core Image, VRAM/PCIe; hardware video encode/decode and accelerated OpenGL fail on the RX 580) and listed the media/OpenGL gap under Remaining Work.

## [0.5.9] — 2026-12-02

### Fixed
- FAT and exFAT volumes no longer hang every mount of their disk. 27.2.1's FSKit modules mount through `lifs.kext`, and this image's `lifs` is Tahoe's x86_64 build: its user-client and MIG request layouts differ from 27's LiveFS/FSKit (MountReply 264 vs 280 bytes, 46 of 50 requests changed), so `fskitd`'s `mount()` never returned, and DiskArbitration queued the disk's other volumes (HFS+ included) behind it. New recipe `golden-gate-fat-kext-mount` (macpro71 pack; generic and mbp92 after image validation) sets DiskArbitration's `DAMountMethod` to `kext`, so `msdos.fs` and `exfat.fs` mount with the kernel's `msdosfs`/`exfat` kexts. Hand-applied on the MSI B460M PC: M27BOOT, M27 and EFI mount through `diskutil` at once; image boot validation pending.

## [0.5.8] — 2026-12-01

### Fixed
- `macos27tool-runtime`: Control Center crashed (`EXC_BAD_ACCESS` at 0 in `swift_setAtWritableKeyPath`) as soon as its menu bar module rendered. A ViewBuilder `if` that nests two `if`s, the second a `Text` with a `Bool` environment, makes the guest view body return `Optional<TupleContent<Pack{Optional<…>, Optional<ModifiedContent<Text, _EnvironmentKeyWritingModifier<Bool>>>}>>`, whose outer nil is the inner Optional's second pointer extra inhabitant: 1 on arm64 but 2 on x86_64. The guest's view body result reached native SwiftUI unconverted, so SwiftUI read the outer nil as present, unwrapped the inner Optional's zeros and handed a NULL key path to `ChildEnvironment<Bool>`. Guest view body results (`m27_swift_body_result`) now get the same certified value walk as guest call arguments (`m27_swift_body_value`), rewriting such nils to native encoding in place; a value the walk cannot certify is refused, not passed on.

### Added
- `tests/guest/nestedif`: regression test with Control Center's nested-`if` shape, toggled through every combination in an `NSHostingView`; must match native under JIT, `--interp` and AOT (it segfaulted under all three before the fix).
- Survey builds only (`SURVEY=1`): on a host fault in `swift_setAtWritableKeyPath`, the fault report adds AttributeGraph's view-graph stack (the rule being updated, its inputs and their types), the words behind the registers, and for each `UnwrapConditional` in the stack its source attribute, the Optional's bytes and native SwiftUI's reading of them. The normal build is unchanged by this.

## [0.5.7] — 2026-12-01

### Changed
- `macos27tool-runtime`: selective port of upstream hao-runtime's Swift-value and generic-call fixes (`89546b4` and neighbours): `swiftcc.c`, `swiftvalue*`, `swiftmeta.c`, `swiftobjects.c`, `swift.c`, the new `swiftcall.c` (protocol-requirement calls and the per-function Swift call schema) and the matching hunks of `runtime.h`, `bridge.h` and `runtime.c`. Upstream's startup/exec/loader/kext changes are deliberately left out (the full merge hung the PC at boot: `xpcproxy` could no longer exec any daemon), as are its ThreadSanitizer, async-continuation and Float16-symbol pieces; `m27_native_invoke` is a thin wrapper over `m27_native_call`. Verified on the MSI B460M PC: boots to the desktop; the ControlCenter `swift_setAtWritableKeyPath` NULL-keypath crash is not affected by this port.

## [0.5.6] — 2026-11-30

### Changed
- `README.md`: updated with current Mac Pro 7,1 (`macpro71`) hardware profile, boot/Metal/IconServices/framebuffer progress, and remaining validation items while preserving the original Credits and License sections.

## [0.5.5] — 2026-11-30

### Added
- New patch `patches/golden-gate-native-metal-framebuffer` (macpro71 pack, `requires.gpu: ["amd-polaris"]`).
  - It installs the metal-framebuffer icon fix (r18) and its program list (iconservicesagent only) as m27 native
    libraries in `/usr/lib/m27/native/`.
  - With it, a fresh macpro71 install draws Dock and app icons on the RX 580, where they were blank squares.
  - Both files come from the new row `golden/26B131/native_metal_framebuffer` (made by the patch's `make`). They are
    byte-identical to the ones proven on the MSI B460M PC.
  - It comes after `golden-gate-amd-metal-polaris` in `pipeline/order.txt`, so after `macos27tool-runtime`.

### Changed
- Row `golden/26B131/m27_runtime` is rebuilt from the current runtime source (b4e39799; m27 0.5.x with the
  iconservicesagent `_ISProcessIsRoot` fix and the native preload of `usr/lib/m27/native`).
  - It was built by `m27-image-payload --no-embed --require-dyld-fix` from golden-gate-userspace's
    `filesystem.dmg`, the same settings as the 18 Nov payload.
  - Its files match the old payload's except `libm27.dylib`. The patched `dyld` and the 1131 trusted cdhashes are
    unchanged. The image was mounted with owners off, so setuid `security_authtrampoline` stays in the trusted list.
  - The patches that use the row record the new payload (`pipeline/latest`).

## [0.5.4] — 2026-11-30

### Fixed
- `patches/golden-gate-metal-framebuffer` r18: AMD's shader compiler service crashed on the rewritten icon shader on
  the PC (RX 580). The cause was the form of the texture reads the rewrite writes.
  - Since AIR 2.8 (macOS 26), texture reads take a read sampler (`air.get_read_sampler()`) and, for non-multisampled
    textures, an offset. Apple's compiler writes them that way.
  - The rewrite still wrote the older, shorter form, including in macOS 27 shaders (AIR 2.9).
  - Shaders in AIR 2.8 or later now get Apple's form. Older shaders keep the old one.
  - A PC run of `shader-check` pinned it down: Apple's form of the read and the icon shader with reads in that form
    compiled, while the short form crashed the compiler, alone and in the icon shader.
- The marker file is now `metal-framebuffer-r18.off`, so r18 tries again on systems where r16 turned rewrites off.

## [0.5.3] — 2026-11-30

### Fixed
- `patches/golden-gate-metal-framebuffer` r17: two errors in the rewritten shaders. With r16 on the PC (RX 580),
  AMD's shader compiler service crashed on the rewritten icon shader, and r16 saved that shader:
  - The rewritten module still carried `air.compile.framebuffer_fetch_enable`, although it no longer reads the
    framebuffer. GPUs without framebuffer fetch, such as AMD's, cannot compile that.
  - The position input kept `air.arg_unused`, although the rewritten shader now reads it to find its pixel. A
    compiler may drop an input marked unused. The multisampled sample ID input is treated the same way.
- The marker file is now `metal-framebuffer-r17.off`, so r17 tries again on a system where r16 turned rewrites off.
- New stick tool `shader-check`. On the desktop, it compiles the saved icon shader as saved, with each fix alone and
  with both fixes. Each compile runs in its own process with a time limit.

## [0.5.2] — 2026-11-30

### Fixed
- `patches/golden-gate-metal-framebuffer` r16: a rewritten pipeline can no longer hang the program that makes it. On
  the PC (RX 580), r15 left the icon service, and every app waiting for icons, stuck after an icon cache reset.
  AMD's shader compiler service crashed on the rewritten icon shader, and the copy that Metal restarted froze on it.
  - Rewritten pipelines are compiled with a time limit, 6 seconds by default (`METAL_FRAMEBUFFER_TIMEOUT`). If the
    limit passes, the original shaders are used.
  - The first failure or timeout turns rewrites off in that program. It also writes a marker file in the program's
    user cache or temporary folder (`metal-framebuffer-r16.off`), so the program's later runs leave rewrites off too. The marker
    is also written while a compile is under way, so a program stopped during a compile is covered. Removing the
    marker turns rewrites on again.
  - The shader that failed is saved next to the marker, so it can be examined.

## [0.5.1] — 2026-11-30

### Fixed
- `patches/golden-gate-metal-framebuffer` r15. On the PC, r14 loaded into the icon service, but every icon was still
  drawn transparent, and its two log messages showed only as `<private>`:
  - Its messages are now logged as public text (and to stderr). The first draws that read their attachments log the
    attachment's size, format, sample count, usage, storage mode and load action.
  - Render-target textures are made shader-readable. The rewritten shaders read the attachments as textures, and code
    written for Apple GPUs, whose framebuffer reads need no usage flag, makes them render-target only. Memoryless
    textures keep their usage.
  - Without an Apple GPU, memoryless textures are made private. Memoryless storage is an Apple GPU feature, and AMD's
    and Intel's drivers cannot make such textures.
  - A device is also hooked as soon as one of its textures is attached to a render pass, not only when a pipeline is
    made.

## [0.5.0] — 2026-11-29

### Added
- `tools/macos27tool-runtime`: per-program native libraries. A native x86_64 library `NAME.dylib` in
  `/usr/lib/m27/native` loads into the programs its `NAME.programs` file lists (one absolute path per line) and into
  no other, at the same point as the thunk libraries (before library validation) and under the same trust rules. An
  open-tier `M27_IF_DIR=DIR` moves the folder to `DIR/native`. Without the folder nothing changes. Test:
  `tests/guest/nativepreload.sh`.
- `patches/golden-gate-metal-framebuffer`: the system build (`libmetal-framebuffer.dylib`) also works when loaded
  that way, with any GPU driver: it hooks the device the first time a shader is attached to a render pipeline
  descriptor. On the PC's RX 580 (AMD's `BronzeMtlDevice`), shaders that read their colour attachments get 360 of 360
  pixels wrong without it and 0 with it (`fb-check`), which is why every app icon was transparent.

### Changed
- `patches/golden-gate-metal-framebuffer`: in the system build nothing throws out of a hook any more. A shader that
  cannot be rewritten and a refused rewritten pipeline fall back to the original shaders, an indirect draw is
  drawn unchanged, a draw that cannot be prepared is skipped, and each problem is logged once (`metal-framebuffer:` in the program's log). Pipelines that do not read their
  attachments go to the driver unchanged.

## [0.4.1] — 2026-11-28

### Fixed
- `tools/macos27tool-runtime`: a bool returned by `_ISProcessIsRoot` (IconServices) now has its upper bits cleared
  before the arm64 caller sees it. The x86_64 build leaves `SessionGetInfo`'s session attribute bits in `eax`
  above the result in `al`. `iconservicesagent` tests all of `w0`, so once the login session was initialized it
  believed it ran as root and rejected every peer (7.7 M "Peer connection was rejected by the listener" on the
  MSI B460M PC). That meant no icons anywhere, and Finder retried at about 170 % CPU. The function is private, so
  the generated `narrowret_gen.inc` cannot list it. Added a hand-maintained `src/narrowret_extra.inc` that
  `m27_narrowret_kind_for_name` checks after the generated table, plus `tests/host/narrowret.c` (both tables
  strictly sorted, known kinds, no symbol in both) in `make unit`.

## [0.4.0] — 2026-11-27

### Added
- `patches/golden-gate-amd-metal-polaris` (r1, macpro71 pack, `requires.gpu` amd-polaris): installs Tahoe 25G342's Polaris Metal driver (`AMDMTLBronzeDriver`), `AMDShared` and its compiler plug-ins (`libSC`, `libAMDIL902`, `libGCNASM`) into the code-less AMD bundles, for the PC's lit-black-screen boot (WindowServer: `Failed to create MetalDevice`, 27 has no AMD Metal driver). New producer `make`, row `pipeline/inputs/25G342/amd_metal_polaris` (store artifact, never committed), `release-classes.json` row, `pipeline/order.txt` and `pipeline/sets/macpro71.txt` entries.

### Fixed
- `tools/cache-dylib` r10: symbol-table section numbers follow the section headers kept after `fit_header` drops one (Tahoe's `AMDMTLBronzeDriver` had five `__DATA` symbols in section 32 of 31, so llvm-objdump and `check.py` refused it); pinned outputs (CoreWiFi, 27's Metal, libKernelCollectionBuilder) are byte for byte r9's. `check.py --cpu haswell` counts, not fails, AVX2/BMI code for Haswell-only dylibs. Tests added.

## [0.3.4] — 2026-11-26

### Fixed
- `tools/macos27tool-runtime` (`src/runtime.c`, `src/aot_use.c`, `src/interpose.c`, new `include/m27/logd.h`, new unit test `tests/aot/logd_test.c`, `Makefile`): fix the boot stall at `Finished power state transition to sleep` (MSI B460M PC, boot-1907). Inside logd (arm64e, run by m27), `m27_diag_init` → `m27_refusal_log_init` set up native libsystem_trace before logd's `main` could call `os_log_set_client_type`. That setup asked logd for its logging preferences, so logd waited on itself forever, every daemon's first `os_log` waited on logd, and `opendirectoryd` never answered user lookups. In logd (`proc_pidpath` ends in `/usr/libexec/logd`) m27 now skips its native logging (refusal log, unified-log mirror, AOT use log) and applies the guest's `os_log_set_client_type` instead of dropping it.

## [0.3.3] — 2026-11-24

### Fixed
- `patches/opencore-macpro71` (`src/macpro71.py`, `tests/test_macpro71.py`): set `Booter.Quirks.ResizeAppleGpuBars = 0` (so `IOPCIFamily` still maps AMD GPU VRAM when Re-Size BAR is enabled in BIOS) and remove `AppleIntelCPUPowerManagement.kext` / `AppleIntelCPUPowerManagementClient.kext` from `EFI/OC/Kexts` and `Kernel.Add` (Comet Lake uses XCPM and freezes on those Ivy Bridge OCLP kexts).
- `patches/macos27tool-runtime` r91-r93 (and `macos27tool-runtime-fold` r11-r13, `macos27tool-runtime-fold-catalog` r2-r4) `src/kc-hook.sh`: stage `TMPDIR` on `$(dirname "$1")/preboot` (falling back to `$(dirname "$1")/data` root or `/private/var/tmp`), avoiding `M27`'s `noowners` rejection, Recovery's 2.5 GiB `/private/var/tmp` tmpfs running out of space on ~3.5 GiB AOT payloads, and the `/private` firmlink that caused `m27-install.py` `legacy_stubs(system)` to walk staged stubs under `data/private/var/tmp`.

## [0.3.2] — 2026-11-24

### Added
- `patches/golden-gate-metal-gva` (r2): OCLP AppleGVA JPEG-decode-unavailable edit (`edit-gva.py`, `kc-hook.sh`, `edits/applegva.json`, tests); opt-in pack `metal-3802-extras`, listed in `pipeline/order.txt`.
- `tools/metal-llvm` (`make`, `arch-gate`, `NOTICE.md`), `pipeline/inputs/common/metal_llvm`, and the `metal_llvm` row in `pipeline/release-classes.json`: pinned LLVM 15.0.7 AIR tools plus the x86_64 legacy assembler, so a Mac without Xcode can make the golden-gate metallib rows (`cache/metallib/make --llvm-bin`, `toolchain.optimize_ir`).
- `tools/metal-argbuf`: C0 inline-buffer constant-pointer rewrite fix (`igil_rewrite.c`) with `test_constant_pointer_through_inline_buffer` and fixtures; `patches/golden-gate-metal-argbuf` r12.
- `pipeline/ci`: `tools/*/*/tests` suites are found; an `--only` selector that matches nothing now fails (exit 2); `--list` removes its worktree.
- `pipeline/candidate-cut`, `tools/acquire/acquire` and `tools/macOS27Tool/src/installer.py` (upstream `3e1ee849`): a candidate release exports `M27_BOOTSTRAP_FILES`, `acquire` never falls back to the unpublished candidate URLs (they are rewritten to the staged folder), and `create-installer` fetches from the staged cut; tests in `pipeline/tests/test_candidate_cut.py` and `tools/acquire/tests/test_acquire.py` use this fork's release URL prefix.
- `pipeline/make-on-mac`: runtime variants (`m27_runtime_fold`, `m27_runtime_fold_catalog`) complete their own payload from a per-row root view mounted without owners.

### Changed
- `tools/macOS27Tool` `frontdoor.where` treats a Rosetta-translated x86_64 process as a build host; `doctor` skips unpublished candidate-hosted URLs, accepts a frozen source tree and checks the pinned LLVM tools instead of Xcode.
- `patches/dev-capture` r5 and `patches/dev-diagnostics` r11: no `m27_crash=1` in dev images (first boot stalled before sandboxd under QEMU); `macos27tool-opencore` r86 documents SIP 0x807.
- `patches/golden-gate-font-registry` r11 and `golden-gate-icon-caches` r10: caches fontd/iconservicesd rewrite at first boot are `"content": "seed"`; `golden-gate-native-identities` r13 skips `programs.txt` lines whose libraries are not installed.
- `tools/recovery-spikes`: the host check is labelled `suite:macOS27Tool` (it runs the `macOS27Tool` suite); `test_cli.test_changelog_matches_version` skips inside the spike's `code.tar`, which ships `CODE` but not `CHANGELOG.md`.
- `pipeline/tests/fixtures/golden-image-commands.json` re-recorded for the `cache-build` / `cache-install` layers.

## [0.3.1] — 2026-11-23

### Added
- `patches/golden-gate-userspace` (r95) and `pipeline/stages/golden-image.py`: added `cryptex_cache.hole_map`, `allocate`, full-allocation `copy_file`, `compact_image` invocation inside `build_os_image`, and `allocate_cryptex_images` in `posts()` to prevent Preboot APFS graft blockmap errors on sparse holes (`#90`), plus `tests/test_compact_image.py`.
- `tools/ssdimg/generalize.py` and `tools/ssdimg/tests/test_generalize.py`: remove `private/var/db/.configureLocalKDC` alongside the System keychain and `KerberosKDC.plist` so generalized images generate a fresh local KDC realm on first boot.

### Fixed
- `tools/macOS27Tool/src/builder.py` (`#91`): `kit_ownership` now probes real file ownership under the resolved `assembly_local` work directory (`new_file_owner` + `mount_point`) instead of relying on `diskutil info`, runs `diskutil enableOwnership`, and stops before erasing if ownership still fails.
- `tools/macOS27Tool/src/verify.py`: skip checking file `mode` on `"content": "seed"` files rewritten by macOS (while keeping presence, type, owner, and flags checks).
- `tools/macOS27Tool/src/safety.py`: handle dangling symlinks (`FileNotFoundError`) in `others_can_change_tree`.
- `tools/macOS27Tool/src/stick.py` and `installer.py`: generate Apple-format year/week characters (`SERIAL_YEARS` / `SERIAL_WEEKS`) for generic USB installer serials, lock `M27` volume permissions via `close_tree`, and skip `sudo` (`own_device` / `as_admin`) when `--image` attaches a user-owned disk image.
- `tools/macOS27Tool/src/console.py`: pass `_environ=c.env` / `_environ=self.env` to Rich consoles so `Console` env overrides process `TERM`/`NO_COLOR`.
- `pipeline/stages/inputs.sh`: quote `$KIT_ON_DRIVE` and `"$(lock_of "$n")"` when staging inputs on drives with spaces.

## [0.3.0] — 2026-11-23

### Added
- `tools/shared-cache`: ported upstream r90–r95 updates (pinned `x86_64` LLVM disassembler `llvm-disasm/`, `swift-demangle/`, `package-user-inputs`, `arch-gate`, portable `helpers/` / `consumer-helpers/` / `runtime-helpers/`, `src/dyld_rebuild/{artifacts,host_tools,x86,helper_build,helper_sign,source_identity}.py`, `inline-hook.h`, `prespecialization-adoption.py`, `swift-dependency-replay.cpp`, `swift-witness-*`) while preserving fork `m27` naming.
- `pipeline/cache-rebuild/` (`26B131.json`, `26B131-inputs.json`) and `pipeline/inputs/common/` (`shared_cache_builder`, `shared_cache_installer`, `shared_cache_user_inputs`, `llvm_disasm`, `swift_metadata_catalog`), plus `cache_rebuild` / `cache_rebuild_hook` support in `pipeline/release-classes.json`, `pipeline/release-cut`, and `pipeline/make-on-mac`.
- `patches/golden-gate-shared-cache-install`: two-phase (`M27_CACHE_PHASE=build|install`) post-install / pre-first-boot shared-cache rebuild recipe staged in `pipeline/order.txt` with `m27` paths (`/private/var/db/m27/cache-install`, `/private/var/db/m27/manifests`).
- `tools/macOS27Tool/src/cachebuild.py` and `m27 cache build` CLI command, integrated with `space.py` (55 GB scratch budget notice), `frontdoor.py`, `installer.py`, `builder.py` (`RESUMABLE`), `pipeline/golden-run`, and `pipeline/stages/golden-image.py` (`cache-build` / `cache-install` layers and durable `write_build_record` checkpoints).

### Changed
- `patches/golden-gate-userspace/src/cryptex.py` and `patches/golden-gate-shared-cache` (r11): added `compact_image` / `fitted_size` / `built_path` so folded OS cryptex images compact to used bytes before sealing.
- `patches/macos27tool-command` (r13): stages `tools/acquire/acquire` alongside `tools/macOS27Tool` for on-target `m27 cache build`.

## [0.2.7] — 2026-11-22

### Fixed
- `create-installer` wrote the kit's base OpenCore (MacBookPro9,2, 4 kexts, no SSDTs) to a `macpro71` stick, because that target has no `esp` row and the kit's own ESP was used silently. `--opencore` now also takes the `boot-efi.zip` of the image built for the target (its `payload/EFI` is repacked into an ESP tar; a zip without `payload/EFI/OC/config.plist`, or with a path that leaves `payload/`, is refused), and the fallback to the kit's base ESP now prints a warning. The stick written on 2026-11-22 was repaired with `stick.py rewrite-boot` from that zip and its EFI checked file by file against the image.

## [0.2.6] — 2026-11-22

### Added
- `opencore-macpro71` r4: the board settings of the PC's own working EFI (`Hackintosh/i5 10400/EFI`) that the QEMU reference base cannot know: Booter quirks `DevirtualiseMmio`, `ProtectUefiServices`, `RebuildAppleMemoryMap`, `SyncRuntimePermissions` on and `EnableWriteUnprotector` off; `ProvideCurrentCpuInfo` and `AppleCpuPmCfgLock` off, `ReleaseUsbOwnership` and `ResetLogoStatus` on; its seven SSDTs (EC, PLUG, USBX, SBUS, MCHC, RTCAWAC, USB-Reset; kept as data in `patches/opencore-macpro71/src/ACPI`, each checked as a valid table by the test); the `XHCI-unsupported` injector for the 400-series xHCI (`user-supplied`); WhateverGreen 1.7.1 (new pinned row `whatevergreen_release`) with the UHD 630 `AAPL,ig-platform-id` `0300c89b`. Every new element has a recorded reason. Host tests only: not booted.
- Not ported (left to the user): AMFIPass and the `csr-active-config` it needs, the `itlwm_*` / `-itlawdl*` boot-args (they belong to AirportItlwm), NVMeFix, RestrictEvents, the SMC sensor kexts and the XHCI port-limit choices; `-no_compat_check` stays as the dev build has it.

## [0.2.5] — 2026-11-22

### Fixed
- `.gitignore`: unignore `patches/opencore-macpro71/src/UTBMap.kext/` so the codeless USB port-map `Info.plist` is tracked in git instead of being skipped by `*.kext/`.

## [0.2.4] — 2026-11-22

### Added
- `opencore-macpro71` r3: the PC's audio layout and USB port map, taken from its own working EFI (`Hackintosh/i5 10400/EFI`): AppleALC `layout-id` 1 on the ALC892 (`PciRoot(0x0)/Pci(0x1f,0x3)`), and the 9-port `UTBMap.kext` (kept as data in `patches/opencore-macpro71/src/UTBMap.kext`, provenance kind `user-supplied`) applied by USBToolBox 1.2.0 (new pinned row `usbtoolbox_release`). Host tests only: not booted.

## [0.2.3] — 2026-11-22

### Added
- `opencore-macpro71` r2 carries the MacPro7,1 PC's own kexts: RealtekRTL8111 (Ethernet), itlwm (AX210 Wi-Fi), IntelBluetoothFirmware, IntelBTPatcher and BlueToolFixup (AX210 Bluetooth), AppleALC (ALC892 audio, layout-id not chosen yet). Five new pinned input rows in `pipeline/inputs/common` (`appleac_release`, `rtl8111_release`, `itlwm_release`, `intelbt_release`, `bluetoolfixup_release`) with their `pipeline/release-classes.json` entries, provenance and reasons in `pipeline/targets/macpro71.json`. Host tests only: not booted. itlwm has no macOS 27 AirportItlwm build, so Wi-Fi joins through HeliPort.

## [0.2.2] — 2026-11-22

### Fixed
- `macpro71` set: it was copied from `generic.txt`, whose `golden-gate-store` recipe failed in the builder VM on this image, and it lacked the Golden Gate recipes. It is now the `golden-gate-26B131` set with `opencore-macpro71` instead of `opencore-mbp92`, less the recipes only the MacBook's packs bring (HD 4000, Metal 3802, Broadcom Wi-Fi). Built: `macpro71-26B131` committed (40 min); not booted.

## [0.2.1] — 2026-11-22

### Added
- `pipeline/flow`: one command from three inputs (macOS 27 version, macOS 26 version, Hardware Sniffer `Report.json`) to a built image: reads the report, refuses a machine the macpro71 pack cannot serve (not Intel, no AVX2, not a desktop, no discrete Polaris GPU) with the reason, checks both versions have input rows, writes the target, profile, OCLP hardware profile and assembly (`--write`), runs `patches.py plan`, and with `--build` hands the assembly to `pipeline/build`. Lists the devices the pack carries a kext for (Realtek Ethernet, AX210 Wi-Fi, Intel Bluetooth, ALC audio). Test and fixture: `pipeline/tests/test_flow.py`, `pipeline/tests/fixtures/report-msi-b460m-i5-10400.json`.

## [0.2.0] — 2026-11-22

### Added
- `macpro71` target: an Intel PC started as a MacPro7,1 (first proof: MSI B460M PRO, Core i5-10400, Radeon RX 580): `pipeline/targets/macpro71.json`, `packs/macpro71.json`, `pipeline/profiles/macpro71.json`, `pipeline/sets/macpro71.txt`, assembly `macpro71-26B131`, OCLP hardware profile (no patch sets: Tahoe drives MacPro7,1 and Polaris itself) and the `opencore-macpro71` patch (SMBIOS MacPro7,1, board id `Mac-27AD2F918AE68F61`, VirtualSMC, CryptexFixup, the QEMU reference's firmware quirks). Host tests only: not built or booted yet. Not carried: Realtek 8168 Ethernet, AX210 Wi-Fi/Bluetooth, ALC892 audio (kexts this repository does not pin yet).

## [0.1.3] — 2026-11-22

### Fixed
- `create-installer`: when macOS 27 refuses the user's `diskutil mount` of the new drive's FAT32 EFI partition ("failed to mount"), mount it through the same `sudo -n` the erase already asked the password for, instead of stopping after the drive was erased.

## [0.1.2] — 2026-11-21

### Fixed
- `codeid_carrier` (golden-gate-userspace r94): `link` selects the `_hao_carrier_*` / `_hao_carrier_original_*` hook symbols when linking an archive pinned before the `hao` -> `m27` rename, instead of failing with `0 definitions in the subcache` after `load_objects` succeeded. Added a linking test for pre-rename hook names.
- `docs/MANIFEST.md`: regenerated after bumping `golden-gate-userspace` revision so `test_manifest_is_current` passes.

## [0.1.1] — 2026-11-21

### Fixed
- `codeid_carrier` loads a folder pinned before the `hao` -> `m27` rename (`build.json` key `hao_runtime`, archive `libhao_codeid.a`) as well as a new one; the rename had made `load_objects` raise `KeyError` on the tracked pin, which failed the `golden-gate-userspace` recipe in the guest. Test added.
- `kc-hook.sh` (darwin27-kernel r16): Tahoe's `libKernelCollectionBuilder` is loaded on every host, not only an Intel one (the arm64 builder VM on 27.2.1 refused x86_64), and Rosetta is installed when that VM lacks it (exit 32 if it cannot be). Removed an always-true `if`.
- `golden-image`: the ESP mounts through `diskutil` when `/sbin/mount_msdos` fails (rc 71 on the 27.2.1 guest).
- `release-cut`: a refused release leaves nothing in `--stage`; a harvested row with no producer commit is refused before its tar is written.
- `test_recovery_commands` allows the new `softwareupdate` call in `kc-hook.sh`.

## [0.1.0] — 2026-11-21

### Changed
- **Breaking:** renamed the remaining `hao` identifiers to `m27` across the tree (about 18,000 lines): `hao_*`/`HAO_*` -> `m27_*`/`M27_*`, `libhao` -> `libm27`, `/usr/libexec/hao` -> `/usr/libexec/m27`, `HaoExec.kext` -> `M27Exec.kext`, the `include/hao`, `tools/hao-*` and `kext/HaoExec` folders, the `local.hao.*` daemon labels and the `hao-contract` tool. Environment variables are now `M27_*`.
- Also renamed `hao-runtime*` (pinned artifact folders, lock rows `hao_runtime*` -> `m27_runtime*`, `qemu_esp_hao` -> `qemu_esp_m27`) and `hao-patcher`/`hao_patcher`. The tracked sha256 pins are unchanged, but the artifact folders under `store/artifacts/` must be renamed to match (`hao-runtime-*` -> `m27-runtime-*`). Third-party upstream URLs (`github.com/lythka/hao-*`) are left as they are: those repositories are not ours to rename.
- Kept as `hao-release`: the SSH signing namespace. It is a domain-separation string inside existing signatures, so changing it breaks verification of every signed release; the history in this changelog and the NOTICE/LICENSE files are also untouched.
- Re-locked `tools/macos27tool-runtime/generated.lock` (18 hashes; each changed file is byte-identical to its old self under the token swap) and re-pinned the vendored contract checker in `tools/macos27tool-runtime/tools/m27-contract/PIN`.
- `golden-gate-deep-sleep-off` is marked `NEEDS VALIDATION` again: its daemon label, plist name and marker changed, so the earlier on-laptop proof no longer covers the renamed bytes.

### Notes
- Not booted on Intel hardware. Runtime suite on the renamed tree matches the old tree test for test (the same failures, all guest tests that need a runnable x86 guest); the pipeline and tool suites pass apart from the known failures.
- Images built before this version install the old `hao` paths and kext ID; rebuild rather than mix.

## [0.0.16] — 2026-11-20

### Fixed
- `pipeline/vm/vmctl` `bridge_if`: pick the bridge whose `vmenet` member carries the `VIRTIO` flag (a Virtualization.framework VM) instead of the first bridge with any `vmenet`. With macOS Internet Sharing on, `bridge100` also has a `vmenet` and stays up with no VM running, so the agent server bound to the wrong bridge and a guest never reached it ("no agent after 420 s"). Falls back to the first `vmenet` bridge as before.

## [0.0.15] — 2026-11-20

### Fixed
- `pipeline/vm/clones.py` `provision`: create `<vm>.run/` before opening `provision.log` in it. `clean-vm make-base` provisions a bare base that has no `.run` folder yet (only clones get one), so it failed with `No such file or directory: …/base-golden.run/provision.log` right after the guest install.

## [0.0.14] — 2026-11-20

### Fixed
- `pipeline/stages/inputs.sh`: quote the command substitutions that take a path (`take`, `stage`, `where`, the staged-row links). zsh split them at a space, so a checkout whose path contains one (such as `~/Documents/Source Code/...`) failed with "is not a file" or a `where()` TypeError before reaching the real inputs.

## [0.0.13] — 2026-11-20

### Fixed
- `README.md` Build progress: the counts from `release-cut --dry-run` are 44 ready and 10 unrecorded (0.0.12 said 42 and 12). The download row now lists what its 21 rows are, not only Apple inputs, and the unrecorded `ours` rows (including `oclp_source`) say whether `lock.py path` confirms their pinned sha256.

## [0.0.12] — 2026-11-20

### Changed
- `README.md`: title and prose use this repository's name, and a new "Build progress" section tracks the macOS 27 Intel installer build — per-stage state and row counts read from `release-cut --dry-run` (64 rows: 42 ready, 10 absent, 12 unrecorded), with a checklist of what each blocker needs.

## [0.0.11] — 2026-11-20

### Changed
- `OTHER_HOSTS` (hao-contract) names this repository's runtime releases (`…/macOS27-HacktinMac/releases/download/runtime-*`) instead of `lythka/hao-runtime`; the `runtime-` tag prefix keeps them apart from kit releases, so ordinary assets are not mistaken for hosted ones. Its test uses the new host.
- `BUILD-ON-M-MAC.md`: the pinned runtime commit comes from a worktree of this repository, not a clone of `lythka/hao-runtime`; the "no releases" note no longer names the upstream repositories.
- Unchanged on purpose: the licence and `NOTICE.md` copyright lines, the donation link, the pinned `component.json` note, the vendored `tools/macos27tool-runtime/tools/hao-contract` copy (pinned by sha256 and checked by the runtime's tests), and this changelog's history.

## [0.0.10] — 2026-11-20

### Fixed
- `pipeline/release-classes.json`: the `hao_runtime` row no longer names a url. 0.0.9 pointed it at this repository's Releases, which made it both a "hosted elsewhere" asset (`release-cut` staged it in `STAGE/external/`) and an ordinary release asset (`check_stage` looked for it in `STAGE/`, and the contract refused a url that is neither in `OTHER_HOSTS` nor `ASSET_URL`). Published from this repository it is now an ordinary release asset, staged and checked with the rest.

## [0.0.9] — 2026-11-20

### Changed
- The runtime's clone step, security-report link, the `hao_runtime` row comments and the `release-classes.json` payload url now point at this repository instead of `lythka/hao-runtime`. The runtime source is already vendored under `tools/macos27tool-runtime`.
- Unchanged: the `OTHER_HOSTS` entry in `hao_contract.py` and its test (still accepts that host, and the vendored `hao-contract` copy is pinned), and the pinned payload artifact names.

## [0.0.8] — 2026-11-20

### Changed
- Releases are hosted on this repository's GitHub Releases, not `lythka/hao-assets` (which has no releases): `release-cut` `ASSET_URL`, the `hao_contract.py` `URL_PREFIX` and the contract schemas' default and `$id`, the release-check default owner/repositories, the installer's "hao" source test, and the tests that name them.
- `docs/versioning.md`: kit releases are tagged on this repository's GitHub Releases.
- `README.md`, `docs/install.md` and `docs/building.md` no longer `curl` a `release.json` that does not exist; new "Getting release.json" section explains generating it with `release-cut --write` and using it locally.

## [0.0.7] — 2026-11-20

### Changed
- Every `https://github.com/lythka/hao-patcher` URL (clone, milestones, issues, security advisory, docs and the release-schema `$id`) now points at `https://github.com/minhnhan-tran/macOS27-HacktinMac`. The clone steps drop `--branch v0.0.1`, because this repository has no tags.
- Unchanged: the pinned `patches/golden-gate-corespotlight-compat/build/component.json` note (its text is part of what the patch installs, so editing it invalidates the validation), the `hao-patcher` labels the pipeline uses for "this repository" (`release-cut`, `reproductions.json`, `release-classes.json`) and the `lythka/hao-assets` release download.

## [0.0.6] — 2026-11-20

### Added
- `BUILD-ON-M-MAC.md`: the guide for building the macOS 27 installer for an Intel Mac on an Apple silicon Mac with Xcode 27, linked from `README.md`.

## [0.0.5] — 2026-11-20

### Fixed
- `docs/inputs.md`: build the pinned `hao-runtime` commit in a worktree under `store/workspace/` (git-ignored, inside this repository) instead of a sibling folder outside it.

## [0.0.4] — 2026-11-20

### Added
- Vendor `lythka/hao-runtime` (main `0714743`, full history) under `tools/macos27tool-runtime`, so the pinned commits (`256dd30`, `273ba98`, `4b021c3`) resolve from this repository.

### Changed
- Docs link to the vendored folder instead of the external repository; `docs/inputs.md` builds the pinned commit from a worktree of this repo.
- Standalone `hao` in the vendored Markdown is now `macOS27Tool`. Identifiers (`hao_*`, `HAO_*`, `libhao`, `/usr/libexec/hao`) and pinned artifact names are unchanged.
- Allow-list the AOT policy test fixture (a placeholder `/Users/` path) in `contract.json` and `test_private_references.py`.

## [0.0.3] — 2026-11-20

### Changed
- Rename the five `patches/hao-*` patch folders and ids to lowercase `macos27tool-*` (runtime, runtime-fold, runtime-fold-catalog, opencore, command); update every internal reference, link and anchor, and regenerate the catalog, tracker and manifest.
- External names (`lythka/hao-*` repositories, the `hao-runtime-<build>` artifact folders and the on-device `hao` paths) are unchanged.

### Fixed
- Re-align the `install-files` console snapshot for the longer patch id.

## [0.0.2] — 2026-11-20

### Changed
- Replace standalone word 'hao' with 'macOS27Tool' across documentation and prose.
- Regenerate patch catalog and tracker documents.

## [0.0.1] — 2026-11-19

### Added
- Initial release of macOS27Tool and macOS 27 build pipeline.
