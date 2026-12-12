# macos27tool-runtime

Installs the macOS27Tool runtime payload so ARM64-only Golden Gate programs run on the Intel Mac. macOS27Tool is developed in
[macos27tool-runtime](../../tools/macos27tool-runtime/); this patch only decides where in the build the payload enters the
image.

## How it works
The input row `m27_runtime` selects a complete payload built from macos27tool-runtime; its `build.json` identifies the runtime
commit and the exact target files. The kc-hook runs after [golden-gate-userspace](../golden-gate-userspace/README.md)
and runs the payload's `m27-install.py` against the offline System. The installer copies the runtime libraries, embeds
an x86_64 launcher slice into each selected ARM64-only executable, applies the payload's dyld repair and records the
installation in `usr/lib/m27/install.json`. Native Intel donors stay native.

Programs in the App and OS cryptexes (Safari's agents, Safari's and WebKit's XPC services) have manifest entries under
`System/Volumes/Preboot/Cryptexes/{App,OS}`, where the running system grafts those images. On the offline System
volume these are empty graft points, so `install.json` lists them as `missing`; golden-gate-userspace embeds them
into the cryptex images it builds (`src/cryptex_stubs.py`), before this recipe runs. The payload's `stub-identities`
lists them with the rest.

The `M27Exec` kext and the boot configuration are installed separately by [macos27tool-opencore](../macos27tool-opencore/README.md).
Use a payload built without the optional AOT preseed caches for the default profile.

## Declared files
`patch.json` `files` lists what the installer writes: `usr/libexec/m27`, the three libraries and three data files
under `usr/lib/m27`, the whole folders `usr/lib/m27/if` (interface units) and `usr/lib/m27/aot` (AOT caches), the fixed
`usr/lib/dyld` and the `usr/lib/m27/install.json` record, each from row `m27_runtime` with the mode the installer gives
it. The embedding into the 963 ARM64-only programs of the manifest is not declared one spec per file (hundreds of
`m27.embed-stub` specs): `tests/test_edits.py` derives the list from the payload's `embed/manifest.json`, checks that
the 26 cryptex programs are exactly golden-gate-userspace's `embed-*.json` specs and that no other recipe declares an
embedded program, and runs the payload's own installer on a scratch copy of the programs to prove the declared files
are exactly what it writes. Not declared: the empty `private/var/db/m27` folder it creates, and `M27Exec.kext`
(macos27tool-opencore installs it).

## Verify
```sh
python3.14 -I -B -m unittest discover -s patches/macos27tool-runtime/tests
# optional: M27_RUNTIME_PAYLOAD = the m27_runtime row folder; M27_RUNTIME_SYSTEM = a pristine 26B131 System volume
```
Check the payload's source and OS identities in its `build.json` and the installed `usr/lib/m27/install.json`, then
boot the image in [QEMU](../../tools/qemu-vm/README.md) before installing it on hardware. macOS27Tool's own unit tests live in
macos27tool-runtime and do not replace image boot and application checks.

## Validation

m27pc 2026-12-12, fresh install from image macpro71g-20261212 (r100, kit golden-26B131-20261212-110732-0ce5a9): runtime payload `m27-runtime-26B131-20261212-d48bfdd` (libm27 7201d328) runs the image's ARM programs; 40 minutes with the app sweep, no `refused`/`suspect block`/`differs` line and no parsec-fbf, searchpartyd, amsengagementd or findmylocateagent crash report.

Laptop 2026-11-12, image d131d5b (26B131): macOS27Tool d9ea9bd runs the image's ARM programs to a logged-in desktop; the 1-byte Swift enum that aborted Weather.app on 7d0b612 (macOS27Tool 4e68804) now passes.
Laptop 2026-11-11, image 4d1c48c (26B131): the 7415a0b payload (r59) runs the image's ARM programs; macOS27Tool 790720d (this revision's payload) fixes rapportd's and Control Center's crash loops, and its AOT caches load. Not yet exercised: the u3 units' Weather/Photos cases.
Earlier: earlier payloads booted Golden Gate through translated launchd to the desktop, and a Golden
Gate-first image booted with its network services up; the current profile needs a fresh image and application pass.

## Revisions
- r100 2026-12-12 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime d48bfddc (m27-runtime-26B131-20261212-d48bfdd). No recipe change.
- r99 2026-12-08 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime bd441624 (m27-runtime-26B131-20261208-bd44162). No recipe change.
- r98 2026-12-07 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 7efe6110 (m27-runtime-26B131-20261207-7efe611). No recipe change.
- r97 2026-12-07 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 76c9feda (m27-runtime-26B131-20261207-76c9fed). No recipe change.
- r96 2026-12-06 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 43189da7 (m27-runtime-26B131-20261206-43189da, m27 0.5.45; libm27 ACD90883): carries the runtime fixes 0.5.18–0.5.35 missing from the Nov 30 b4e39799 payload (#18). No recipe change.
- r95 2026-12-05 Declare `usr/lib/hao/stub-identities`: tools/m27-install.py also installs the stub list there (its own file, not a link) for codeid carriers built before the hao->m27 rename.
- r94 2026-11-30 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime b4e39799 (m27-runtime-26B131-20261130-b4e3979). No recipe change.
- r93 2026-11-25 `src/kc-hook.sh`: stage `TMPDIR` on `$(dirname "$1")/preboot` (or `$(dirname "$1")/data` root) rather than `data/private/var/tmp` (`/private` is firmlinked into `system`, so `m27-install.py` `legacy_stubs(system)` walked the staged unbound stubs under `data/private/var/tmp` and failed with 964 errors).
- r92 2026-11-25 `src/kc-hook.sh`: prefer `$(dirname "$1")/data/private/var/tmp` over `/private/var/tmp` for `TMPDIR` (Recovery's `/private/var/tmp` is a 2.5 GiB tmpfs that runs out of space when staging ~3.5 GiB of AOT caches, while the target `Data` volume has full disk space and ownership enabled).
- r91 2026-11-24 `src/kc-hook.sh`: put `TMPDIR` on `/private/var/tmp` when writable (`noowners` on a Recovery USB stick gives `_unknown` uid in `TMPDIR`, which `m27-install.py` `Staging` / `PrivateDir` refuse).
- r90 2026-11-17 Row m27_runtime (26B131, A family) is macos27tool-runtime af5aa59, release/v0.0.1's security batch: AOT format 8 (older caches refused, baseline CPU), hardened stubs for library-validated programs, libm27 by absolute path, launch constraints carried; m27-install installs exactly the manifest and stages about 3.5 GB in TMPDIR first.
- r89 2026-11-17 Status product (was experiment): it ships in the release profiles. Declaration only; `validated` stays false until a boot proves the re-cut. Nothing it installs changes.
- r88 2026-11-17 Declares its scope (`requires`, docs/requires.md): macOS27Tool refuses a CPU below x86-64-v2 (macos27tool-runtime's release notes). Nothing it installs changes.
- r87 2026-11-16 Declares its pack (base): recipe layout format pass; its pack decides the machines (applies.models dropped); nothing it installs changes.
- r86 2026-11-16 Row `m27_runtime` (26B131) -> macos27tool-runtime main 1547dcb payload (89aa3ccc, manifest dded6037): libm27 c7a162e2 (Dock, gamed, Freeform save, Books, Float16, `--aot --check`, `--auto`) and the new System/Library/LaunchDaemons/m27.aot.plist (declared), which runs `m27 --aot --auto` after boot. Not yet run on a laptop.
- r85 2026-11-16 (v0.0.1 release line only) Row `m27_runtime` -> macos27tool-runtime 7b17cd8 payload (6d90370a): the 5ae3d5e binaries, archive with tools/m27-runtime-on-mac.
- r84 2026-11-16 Row `m27_runtime` (26B131) -> macos27tool-runtime 5ae3d5e payload (80a10da1, manifest 41dc029b): 155b7b1 plus the Music fix; only libm27.dylib changes (a4d0d2ad). Music opens on a dev image with this libm27.
- r83 2026-11-16 Row `m27_runtime` (26B131) -> macos27tool-runtime 155b7b1 payload (0d19b199, manifest cb5fd3b9): `m27 --aot` with no FILE caches the default set in the new usr/lib/m27/aot-list (declared); libm27 82dabec5. Not yet run on a laptop.
- r82 2026-11-16 Row `m27_runtime` (26B131) -> macos27tool-runtime 0e75f64 payload (4f9784a2, manifest 6c448c23): the 1a290d7 binaries with reproducible records (no build times, root-relative paths); release asset archive bbc55887. Installed binaries unchanged.
- r81 2026-11-16 Row `m27_runtime` (26B131): its sha256 leaves out root/usr/lib/m27/aot (52b89e0a), which the user's Mac makes after the first boot; same payload, installed bytes unchanged.
- r80 2026-11-16 Row `m27_runtime` (26B131) -> macos27tool-runtime 1a290d7 payload for the unfolded cache (manifest d6054d9c, libm27 d6b9b712).
- r79 2026-11-14 Input row `m27_runtime` (26B131) now names the payload built from a clean m27-runtime 79bc70e tree (m27-runtime-26B131-20261114-79bc70ead081): guest dlopen resolves @rpath, @loader_path and @executable_path from the calling image (Xcode starts instead of aborting at launch). No recipe change.
- r78 2026-11-14 Input row `m27_runtime` (26B131) now names the payload built from a clean m27-runtime bd08b64 tree (m27-runtime-26B131-20261114-bd08b64a1563; libm27 ffa4eeb6, the bytes proven on laptop 1 for Control Center): Finder (diag#0032), mds, the Control Center warm and cold-open fixes, native stack per callback level (diag#0005). No recipe change.
- r77 2026-11-13 Input row `m27_runtime` (26B131) now names the payload built from a clean m27-runtime 399e78e tree (m27-runtime-26B131-20261113-399e78e32376, tag v0.1.0-beta.1): Optional witness nils returned to native as a callback result (diag#0001). No recipe change.
- r76 2026-11-13 Documentation only: Validation states what was shown on the laptop. The hook and what it installs are unchanged.
- r75 2026-11-13 Input row `m27_runtime` (26B131) now names the payload built from a clean m27-runtime 1de47eb tree (m27-runtime-26B131-20261113-1de47eb87a7f): the ControlCenter GridSizes and Displayable refusals fixed (2b19233) and the stub skeletons (1de47eb). No recipe change.
- r74 2026-11-13 Input row `m27_runtime` (26B131) now names the payload built from a clean m27-runtime 9dce413 tree (m27-runtime-26B131-20261113-9dce4138ddfa): the ControlCenter crash fix and f66403c's float-HFA stack fix. No recipe change.
- r73 2026-11-13 Input rows record their content sha256 (folder rows sealed with `lock.py seal`); the same artifacts at the same paths, so what this recipe installs is unchanged.
- r72 2026-11-13 Input row `m27_runtime` (26B131) now names the payload built with m27-runtime 397b267 (m27-runtime-26B131-20261113-397b2675d037). No recipe change.
- r71 2026-11-13 Input row `m27_runtime` (26B131) now names the payload built with m27-runtime 43af852 (m27-runtime-26B131-20261113-43af85296aa9). No recipe change.
- r70 2026-11-12 Input row `m27_runtime` (26B131) now names the payload built with m27-runtime 0a2c2aa (m27-runtime-26B131-20261112-0a2c2aad4755). No recipe change.
- r69 2026-11-12 Declare install attributes in patch.json `files` (`restricted` on usr/lib/dyld and usr/libexec/m27, as m27-install.py leaves them), as the hook sets them, so overlays carry them; the hook is unchanged.
- r68 2026-11-12 Input row `m27_runtime` (26B131) now names the payload built with m27-runtime 273ba98 (m27-runtime-26B131-20261112-273ba980b829). No recipe change.
- r67 2026-11-12 Declare where each installed file is inside its row ("source") for pipeline/materialize.py; the hook is unchanged.
- r66 2026-11-12 Declare the installed files and folders in patch.json and its test (the embedding stays a manifest-derived list); the hook and what it installs are unchanged.
- r65 2026-11-11 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime d9ea9bd (4e68804 + the Swift value walk passes values under 8 bytes, which aborted Weather, StocksWidget, NewsTag and NewsToday2 on 7d0b612). No recipe change.
- r64 2026-11-11 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 4e68804 (746f1ec + JIT TBL/EXT/integer and FRINT forms, native-call cache ownership fix, measured Swift value rules for the Stocks/News widgets and Weather, five review fixes); same async provider, units and AOT recipe. No recipe change.
- r63 2026-11-11 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 746f1ec (12685dd + the native-call cache signal/fork fix) with the 26B131 async contract provider. No recipe change.
- r62 2026-11-11 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 12685dd (5651d79 + x86-64-v2 build and a startup CPU-feature check). No recipe change.
- r61 2026-11-11 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 5651d79 (native-call cache, JIT vector FP and LD1/ST1, scalar FP and conversions, round-to-odd FP32 FMA; u3 units + the optional-data contract). No recipe change.
- r60 2026-11-11 Input row `m27_runtime` (26B131) now names the payload built with macos27tool-runtime 790720d (CoreUtils va_list rows, Optional-witness fix, u3 interface units). No recipe change.
- r59 2026-11-11 26B131 payload rebuilt with macos27tool-runtime 7415a0b from a root that includes the App and OS cryptexes: 963 programs embedded (937 before; the 26 new ones are in the cryptexes, embedded by golden-gate-userspace r49), and `usr/lib/m27/stub-identities` (macos27tool-runtime 53d26c3). Boot validation pending.
- r58 2026-11-11 Select the 26B131 payload with regenerated interface units and AOT; async provider and URLRequest.httpBody adapter remain open. Boot validation pending.
- r57 2026-11-10 Initial public release.
