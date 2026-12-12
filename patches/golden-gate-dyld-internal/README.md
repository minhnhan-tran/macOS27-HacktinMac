# golden-gate-dyld-internal

Makes dyld, and only dyld, count as an Apple-internal install, so the `ic_csr_internal=1` boot-arg can go.

## Why
macOS 27's x86_64 dyld loads on-disk roots of shared-cache images (OCLP's Metal wrapper and MetalOld, which replace
27's Metal on the HD 4000) only when `dyld4::SyscallDelegate::internalInstall()` is true, i.e. when
`csr_check(CSR_ALLOW_APPLE_INTERNAL)` succeeds. Until macos27tool-opencore r52 the `ic_csr_internal=1` boot-arg made
IntelCommpage report that bit to every process. os_variant then made the whole system an Apple-internal build:
mobileassetd asked Apple's internal asset server, so Spotlight's ranking models, Siri and language assets never
downloaded (Spotlight listed apps below web results).

## What it changes
`usr/lib/dyld` (macos27tool-runtime's replace/dyld, installed by macos27tool-runtime earlier in the set), x86_64 slice only:

| Where | Before | After |
|---|---|---|
| `dyld4::SyscallDelegate::internalInstall() const` + 9 | `call _csr_check` (E8 rel32) | `xor eax,eax; nop dword [rax]` (31 C0 0F 1F 00) |

`edits/dyld.json` declares it (literal, anchored at the symbol, the call's offset masked); `src/edit_dyld.py` does it in
the builder (one match in the x86_64 slice, or it refuses), then the hook re-signs ad hoc with macos27tool-runtime's identifier
`com.apple.darwin.ignition` and installs it root:wheel 0755 `restricted`. macos27tool-opencore r52 refuses an image whose dyld
lacks the edit, and `macOS27Tool patch` treats an edited dyld as loading on-disk roots (`tools/macOS27Tool/src/livepatch.py`).

## Verify
```sh
python3.14 -I -B -m unittest discover -s patches/golden-gate-dyld-internal/tests   # M27_DYLD=PATH: a real dyld
```
On the laptop: `sysctl kern.bootargs` has no `ic_csr_internal`; OCLP's Metal still loads (`vmmap` of WindowServer shows
`MetalOld.dylib`); `log show --predicate 'process == "mobileassetd"'` names the public asset server; Spotlight finds
Terminal as its top hit.

## Validation

m27pc 2026-12-12, fresh install from image macpro71g-20261212 (r4, kit golden-26B131-20261212-110732-0ce5a9): the internal dyld paths the image needs resolve: all ARM programs launched by the app sweep load through it with no dyld crash report.

## Revisions
- r4 2026-11-17 Status product (was experiment): it ships in the release profiles. Declaration only; `validated` stays false until a boot proves the re-cut. Nothing it installs changes.
- r3 2026-11-17 Declares its scope (`requires`, docs/requires.md): edits the 26B131 runtime's dyld. Nothing it installs changes.
- r2 2026-11-16 Declares its pack (base): recipe layout format pass; its pack decides the machines (applies.models dropped); nothing it installs changes.
- r1 2026-11-13 internalInstall() answers true in dyld only (owner chose this over the boot-arg, 2026-11-13).
