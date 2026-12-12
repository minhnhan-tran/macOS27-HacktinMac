# macpro71: recipes that need validation or an owner waiver (2026-12-11)

`release-cut` and `patches.py release-gate macpro71` refuse every recipe below once the profile is
`"release": true`. Each recipe needs one of two things:

- **Validated.** It passes on a fresh install from a built image (#3). Then set `"validated": true` in its
  `patch.json`.
- **Waived.** The owner adds an entry to `pipeline/release-waivers.json`:

  ```json
  {"profile": "macpro71", "recipe": "NAME", "revision": N, "reason": "owner YYYY-MM-DD: ...", "decided": "YYYY-MM-DD"}
  ```

  A waiver only applies to the revision it names, so a new revision needs a new waiver. `patches.py check`
  (run by `pipeline/ci`) refuses waivers for profiles that are not `"release": true`. So waivers can only be
  added in the same commit that sets `"release": true` in `pipeline/profiles/macpro71.json`, or after it.
  The rules are in `docs/layout.md`.

The list comes from `release_problems('macpro71', gate=True)` run with `release` forced to true. Crashes and
other bugs are not recipes, so they cannot be waived. They are tracked in the README's Remaining Work.

| Recipe | Rev | Why gated | What it does | Evidence so far |
|---|---|---|---|---|
| `darwin27-kernel` | 16 | validated false | Apple's macOS 27 x86_64 kernel on the PC | Boots daily on the PC; one `tcp_prr_update` panic on 12-09, none since |
| `golden-gate-userspace` | 101 | validated false | Golden Gate userspace on Intel | Desktop, apps and daemons run on the PC |
| `macos27tool-runtime` | 99 | validated false | m27 runtime payload (ARM64-only programs) | Runs; the parsec-fbf crash is still open |
| `golden-gate-dyld-internal` | 4 | validated false | dyld counts as internal, no `ic_csr_internal=1` | Runs on the PC |
| `golden-gate-launchd-warm` | 6 | validated false | Boot-critical daemons started early | Runs on the PC |
| `golden-gate-amd-metal-polaris` | 4 | validated false | Metal driver for RX 580 | r4 driver live on the PC (mediaanalysisd fix), not yet in a built image |
| `golden-gate-applehda` | 1 | validated false | ALC892 analog audio | Live on the PC, not yet in a built image |
| `golden-gate-amd-media-gl` | 3 | validated false | RX 580 VideoToolbox, OpenGL and OpenCL | Live on the PC, not yet in a built image |
| `golden-gate-native-metal-framebuffer` | 6 | validated false | Metal-framebuffer icon fix | Also has no row class in `release-classes.json` |
| `golden-gate-native-identities` | 14 | validated false | List of re-signed native programs | |
| `golden-gate-ntfs-noauto` | 1 | validated false | NTFS not mounted automatically (#20) | |
| `opencore-macpro71` | 8 | validated false, status `experiment` | OpenCore for the PC as a MacPro7,1 | Boots the PC; `experiment` needs a waiver even after validation, unless the status changes |
| `macos27tool-opencore` | 91 | validated false | OpenCore configuration for the Darwin 27 kernel | Boots the PC |
| `golden-gate-user-seed` | 15 | validated false | Seeded caches for new accounts | Only shows on a fresh install's first login |
| `golden-gate-user-template` | 11 | validated false | First-login Library in the User Template | Fresh install only; harvested rows missing from the store |
| `golden-gate-font-registry` | 11 | validated false | Prebuilt fontd registries | Fresh install only; harvested rows missing from the store |
| `golden-gate-icon-caches` | 10 | validated false | Prebuilt IconServices caches | Fresh install only; harvested rows missing from the store |
| `golden-gate-wallpaper-export` | 1 | validated false | Default wallpaper export | Fresh install only; harvested rows missing from the store |
| `golden-gate-deep-sleep-off` | 2 | validated false | Standby, autopoweroff and hibernation off | |
| `golden-gate-unsupported-daemons` | 3 | validated false | Apple services that can't work on Intel stay off | |
| `golden-gate-fat-kext-mount` | 1 | validated false | FAT and exFAT mount through kexts, not FSKit | |
| `macos27tool-command` | 13 | validated false | The `/usr/local/bin/m27` command | |

## Fresh install 2026-12-12

m27pc was installed fresh from the stick (image `macpro71g-20261212`, kit `golden-26B131-20261212-110732-0ce5a9`,
runtime `m27-runtime-26B131-20261212-d48bfdd`). An app sweep opened each of the 65 apps in /System/Applications for 10 s:
60 stayed open, 4 exited by design (Apps, Mission Control, Screenshot, Time Machine) and 1 was skipped.

**Validated** (`"validated": true` in `patch.json`, with the evidence in each README's Validation section):
`darwin27-kernel`, `golden-gate-userspace`, `macos27tool-runtime`, `golden-gate-dyld-internal`,
`golden-gate-amd-metal-polaris`, `golden-gate-applehda`, `golden-gate-native-metal-framebuffer`,
`golden-gate-ntfs-noauto`, `golden-gate-deep-sleep-off`, `golden-gate-unsupported-daemons`, `macos27tool-command`.

**Still open** (validate on the next install, or waive):

| Recipe | Why not validated |
|---|---|
| `golden-gate-launchd-warm` | Nothing on this install shows its effect separately from a normal boot. |
| `golden-gate-amd-media-gl` | Hardware video decode/encode was not exercised. |
| `golden-gate-native-identities` | App Store sign-in and the identities it serves were not exercised. |
| `opencore-macpro71` | Still `status: experiment`; needs the owner's decision. |
| `macos27tool-opencore` | The PC boots through the stick's kept EFI; the recipe's own output was not compared. |
| `golden-gate-fat-kext-mount` | msdosfs.kext and exfat.kext are present, but no FAT or exFAT volume was mounted. |
| `golden-gate-user-seed`, `golden-gate-user-template`, `golden-gate-font-registry`, `golden-gate-icon-caches`, `golden-gate-wallpaper-export` | Not in this image: the optional `caches` group was skipped because its harvested artifacts are missing (0.6.53). |

Other findings, not recipes: 30 `ExcUserFault_bluetoothd` reports (EXC_GUARD, LIBSYSTEM namespace, "Application
Triggered Fault"), 6 `sshd-session` reports during the first SSH logins, and 1 JetsamEvent. None of these has been
analysed yet. There were no parsec-fbf, searchpartyd, amsengagementd or findmylocateagent crash reports and no
panic, and the m27 logs had no `refused`, `suspect block` or `differs` line.

## Suggested order

1. Build the stick from committed HEAD (`docs/stick-update.md`) and fresh-install the PC. Validate every
   recipe that passes there, which should be most of them.
2. Write waivers only for the recipes that are left. Each one needs the owner's decision and a dated
   reason.
3. Set `"release": true` and add those waivers in the same commit.
