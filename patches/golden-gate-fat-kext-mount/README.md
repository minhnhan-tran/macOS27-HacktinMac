# golden-gate-fat-kext-mount

FAT (MS-DOS) and exFAT volumes mount with the kernel's `msdosfs.kext` and `exfat.kext`, not through FSKit. With
FSKit, the first FAT or exFAT volume mounted after boot hangs in the kernel. Every later mount of that disk then
waits behind it in DiskArbitration, including its HFS+ and APFS volumes, so `diskutil mount` and Finder hang too.

## What it changes (Data volume)
| Path | Change |
|---|---|
| `Library/Preferences/SystemConfiguration/com.apple.DiskArbitration.diskarbitrationd.plist` | `DAMountMethod` = `kext`; other keys kept; created if missing; root:wheel 0644 |

Only file systems whose bundle lists `kext` in `FSImplementation` change path: `msdos.fs` and `exfat.fs` list
`UserFS` and `kext` on 26B131. HFS+ and APFS do not use FSKit and are unchanged. Probing still uses the FSKit
modules, which do not need `lifs`.

## Why

**Evidence.** MSI B460M PC (macpro71 target, 27.2.1 26B131), 2026-12-02. A USB stick has EFI (FAT32), M27BOOT
(FAT) and M27 (HFS+). `diskutil mount` hung on all three. Both FAT volumes were clean (`fsck_msdos -n`).
`mount_hfs` of M27 and `mount_msdos` of EFI, run by hand, mounted at once. `fskitd` had two threads in
`mount()` inside `lifs` since boot: `ReallyMountVolume ... will mount over LIFSv2` for disk5s2, then no reply.
The kernel logged `methodOpenKernelFD: device disk5s2`, so the FSKit module had opened the disk. diskarbitrationd
serializes mounts per disk and waited on that mount.

**Cause.** `lifs.kext` in this image is Tahoe's (`com.apple.filesystems.lifs`, SDK 25G325, x86_64, md5
a433fc9b...). 26B131 has `lifs` for arm64e only, in its kernelcache. LiveFS, FSKit, UserFS and the msdos and exfat
FSKit modules are 26B116 (macOS 27). The two `lifs` versions differ in both directions:
- User client `AppleLIFSUserClient::uc_methods`: Tahoe has 45 selectors, 26B131 has 52. Tahoe rejects structure
  sizes that 27 sends: MountReply (25) is 264 bytes on Tahoe and 280 on 27, CreateReply (26) is 464 and 520,
  WriteWrapped (18) is 24 and 128, ReadWrapped (20) is 24 and 120. Selectors 45-52 (named streams, cache operations,
  seek, clone) exist only in 27.
- Kernel-to-user MIG requests (`lifs_*_send`): 46 of the 50 request messages changed layout in 27, most by an
  appended 32-byte audit token. `lifs_mount_send` grew from 0x88 to 0xa8 bytes before its strings.

The module's mount reply does not match Tahoe's 264-byte MountReply, so `lifs` keeps waiting and `mount()` does
not return. Running Tahoe's `lifs` against 27's FSKit would need these protocol changes ported to the x86_64 kext.

**Mount method** (DiskArbitration source, `DAFilesystemShouldMountWithUserFS` in `DAFileSystem.c`):
diskarbitrationd reads the `DAMountMethod` preference (`kDAPreferenceMountMethodkey`) from SCPreferences
`com.apple.DiskArbitration.diskarbitrationd`, which is `/Library/Preferences/SystemConfiguration/com.apple.DiskArbitration.diskarbitrationd.plist`.
With `kext`, a file system whose `FSImplementation` lists `kext` mounts with `mount(8)` and the file system kext,
not through UserFS/FSKit. The FeatureFlags `FSKit/msdosUseFSKitModule` and `DiskArbitration/FSKitModulesProbe`
only choose the probe path. Overrides under `/Library/Preferences/FeatureFlags/Domain` did not change their values
on 26B131 (`_os_feature_enabled_impl` still returned 1), so this recipe does not use them.

Tahoe's `msdosfs.kext` and `exfat.kext` are built for this kernel. On the PC, `/sbin/mount -t msdos` loaded
`com.apple.filesystems.msdosfs` (1.10) and mounted EFI read-only at once.

**Scope.** The recipe is in the macpro71 pack, where the hang was found and the fix was tested. generic and mbp92
images carry the same Tahoe `lifs.kext` and would need it too. It joins their sets, including the frozen
alpha-v0.1.0 release sets, only once an image boot validates it.

**Limit.** FSKit-only file systems with no kext still go through `lifs` and would hang the same way. 26B131 has no
such file system for local disks.

## Verify

`python3.14 -I -B -m unittest discover -s patches/golden-gate-fat-kext-mount/tests` runs apply.sh on a stand-in Data
tree, with and without an existing file.

On the image, with a FAT or exFAT USB disk attached at boot: `mount` shows it as `msdos` or `exfat`, mounted by
diskarbitrationd. `kmutil showloaded` lists `com.apple.filesystems.msdosfs` or `exfat`. `ps` shows no `fskitd`
thread waiting in `mount`. `diskutil unmount` and `diskutil mount` of each volume return at once.

## Validation

NEEDS VALIDATION: no image built with this recipe has been booted. Hand-applied on the MSI B460M PC on 2026-12-02,
using the same file, owner and mode as apply.sh. After a reboot, M27BOOT (msdos) and M27 (hfs) mounted on their
own. `diskutil mount` mounted EFI (msdos) at once. `com.apple.filesystems.msdosfs` was loaded, and `fskitd` was not
in `mount()`. exFAT was not tested.

## Revisions
- r1 2026-12-02 New: DiskArbitration mounts FAT and exFAT with the kernel's kexts, not through FSKit's `lifs`, whose
  Tahoe build does not speak 27's protocol.