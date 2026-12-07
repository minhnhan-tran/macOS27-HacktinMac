# golden-gate-ntfs-noauto

Stops macOS 27 from automatically mounting NTFS volumes (#20). On 26B131, NTFS is mounted only through FSKit:
`ntfs.fs` has `FSImplementation` `["UserFS"]`, and there is no `ntfs.kext`. On the PCs that mount goes into `lifs.kext`
and never returns. DiskArbitration handles disk requests one at a time, so every later request waits behind it. That
includes the RAM disk `mbsystemadministration` attaches before Setup Assistant shows its next pane. On a PC with an
NTFS disk attached (e.g. a Windows disk), the first boot stops at the **Language** pane with Next disabled, for good.
Stage `oclp-hook`.

## How it works
- DiskArbitration's probe step reads `autodiskmount` from the `FSMediaTypes` entry that matched the volume.
  `false` clears the disk's automatic-mount state (DiskArbitration `DAProbe.c`, `CFSTR("autodiskmount")`). The disk
  is still probed and named, but nothing mounts it at boot or when it is plugged in.
- `edits/ntfs-info.json` sets `autodiskmount = false` on each of ntfs.fs's three media types: the GPT basic data
  partition `EBD0A0A2-…`, `Partitionless` and MBR `Windows_NTFS`. `src/kc-hook.sh` applies it through
  `src/noauto.py` (it carries the expect pair itself, since the builder stages only `src/`). The script keeps the file's own format and key order, as the edit engine's `plist.set` does, and
  stops unless the result is the spec's `expect` file. It also refuses a bundle that isn't FSKit-only or whose media
  types differ, e.g. if an `ntfs.kext` comes back.
- The FAT and exFAT partitions (the EFI system partitions, the stick's M27BOOT) are handled separately, by
  `golden-gate-fat-kext-mount`. They still mount, through the kernel drivers.

## What you lose
NTFS volumes do not appear in Finder by themselves. Read-only access is still possible by hand with
`diskutil mount diskXsY`, but that goes back through the same FSKit path, so it may hang the same way.

## Found
On m27pc (MSI B460M, a WD 500 GB disk with an NTFS partition). `sample`/`spindump` while the install was stuck showed:
- `SetupAssistantSpringboard` waits on `mbsystemadministration`;
- `mbsystemadministration` (DiskImages2) waits on `diskimagesiod`;
- `diskimagesiod` waits on `diskarbitrationd`;
- `diskarbitrationd` waits on `fskitd`, which is in `mount()` → `lifs` → `msleep` from boot on.

An `/etc/fstab` `noauto` line for that one volume let Setup Assistant past Language (see #20). This recipe does the
same for every NTFS volume.

## Verify
`python3.14 -I -B -m unittest discover -s patches/golden-gate-ntfs-noauto/tests`. Set
`NTFS_INFO_PLIST=<26B131 System>/System/Library/Filesystems/ntfs.fs/Contents/Info.plist` to also check Apple's file
against `expect`.

On an installed PC: `plutil -p /System/Library/Filesystems/ntfs.fs/Contents/Info.plist | grep autodiskmount` prints
three `false`. With an NTFS disk attached, `diskutil info diskXsY` shows `Mounted: No`. `fskitd` has no thread in
`mount()`, and Setup Assistant gets past Language.

## Validation

NEEDS VALIDATION: no image built with this recipe has been booted. The same effect was confirmed by hand on
the MSI B460M PC on 2026-12-07, using an `/etc/fstab` line `UUID=<the NTFS volume> none ntfs rw,noauto` instead of
this plist edit. After a reboot, `fskitd` had no thread in `mount()`, `Setup Assistant` ran, and the Language pane's Next
worked. The hook's output was checked against Apple's 26B131 file (`3abb8a56…` → `6501f3ee…`) on the build Mac.

## Revisions
- r1 2026-12-07 New: NTFS volumes are not auto-mounted (`autodiskmount = false` on ntfs.fs's media types), so
  the FSKit NTFS mount that never returns cannot stall DiskArbitration and Setup Assistant (#20).
