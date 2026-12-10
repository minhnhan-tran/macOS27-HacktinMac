# Updating the USB installer: runtime, golden image, stick

How the M27 USB installer is brought up to date on the build Mac without erasing it. The USB drive's EFI
partition (the OpenCore the PC boots from) and M27BOOT are kept; only the kit on the M27 volume is replaced. This is
the path used on 2026-12-06 to ship the #18 runtime fixes (0.5.46, image `macpro71g-20261206b`). For a new USB
installer from nothing, use `macOS27Tool create-installer` ([install](install.md)); it erases the drive.

Always do all three steps, in order. The golden image takes its runtime from the pinned row, so a golden rebuild without
step 1 ships the old runtime again, and a stick update from an old run ships whatever that run had.

| Step | Writes | Time |
|---|---|---|
| 1. Runtime payload + re-pin | `store/artifacts/m27-runtime-…` (~10 MB), the row, three patch revisions | ~25 min |
| 2. Golden image | the builder VM clone on HacktinVM (~32 GB), `store/tmp/<run>` (~94 GB), `store/images/<repo>` (~22 GB added) | ~60 min |
| 3. Stick | M27's `kit/` and `m27/` (~30 GB) | ~35 min |

Rules that apply throughout (AGENTS.md): never write to the build Mac's own system disk outside the repository's
`store/`; never erase or reformat HacktinVM (the builder VM disk, `/dev/disk30`); never write the stick's EFI partition.

## 1. Runtime payload from committed HEAD

The payload must come from a commit, not the working tree (other work may be uncommitted). Build it from a clean
worktree against the golden-gate-userspace images, mounted read-only, in embed mode. Never use `--no-embed`: such a
payload lists no programs, so no install gets the x86_64 stubs of `/sbin/launchd` and `/usr/libexec/xpcproxy`. Their
stubs carry launchd's entitlements (`com.apple.apfs.get-dev-by-role` among them), and without them PID 1 runs as
`/usr/libexec/m27`, APFS refuses it the Preboot (`handle_get_dev_by_role: … This operation needs entitlement`), and
the first boot panics in libignition. Embed mode needs the x86_64 dyld shared cache, which comes from the Rosetta
image:

```sh
H=$(git rev-parse --short=7 HEAD)
git worktree add --detach /tmp/m27-wt-$H HEAD
U=$(python3.14 -I pipeline/lock.py path pipeline/inputs/golden/26B131 golden_gate_userspace)
hdiutil attach -readonly -nobrowse -noverify -noautoopen -mountpoint /tmp/m27-fs26 "$U/filesystem.dmg"
hdiutil attach -readonly -nobrowse -noverify -noautoopen -mountpoint /tmp/m27-rosetta "$U/rosetta.dmg"
hdiutil attach -readonly -nobrowse -noverify -noautoopen -mountpoint /tmp/m27-os "$U/os.dmg"
hdiutil attach -readonly -nobrowse -noverify -noautoopen -mountpoint /tmp/m27-app "$U/app.dmg"
A=store/artifacts/m27-runtime-26B131-$(date +%Y%m%d)-$H; mkdir -p $A
/tmp/m27-wt-$H/tools/macos27tool-runtime/tools/m27-units-build $A/units-26B131   # releases/units/26B131/*.tsv
tools/macos27tool-runtime/tools/m27-image-payload --require-dyld-fix \
    --x86-cache /tmp/m27-rosetta/System/Library/dyld --cryptex OS=/tmp/m27-os --cryptex App=/tmp/m27-app \
    --units $A/units-26B131 \
    --source /tmp/m27-wt-$H/tools/macos27tool-runtime $A/payload /tmp/m27-fs26 > $A/build.log 2>&1; echo rc=$? >> $A/build.log
for m in fs26 rosetta os app; do hdiutil detach /tmp/m27-$m; done; git worktree remove /tmp/m27-wt-$H
```

Check `$A/payload/build.json`: `m27_commit` is HEAD, `m27_dirty` is false, `mode` is `embed` and `x86_cache_uuid` is
set, and `$A/payload/root/usr/lib/m27/if/` holds one file per `releases/units/26B131/*.tsv` (the interface units:
Freeform needs Coherence's). `$A/payload/embed/manifest.json`'s `required` must be `["sbin/launchd", "usr/libexec/xpcproxy"]` and its `files`
list hundreds of programs (26B131: 961, 24 of them in the OS cryptex). `build.log` should end `rc=0`, and its trust
line should match the last payload's (26B131: `1131 of 1133 programs`).

Re-pin with `pipeline/latest`, which rewrites the row to the newest finished payload, seals it, and bumps the revisions
of the patches that use it (golden-gate-userspace, macos27tool-opencore, macos27tool-runtime):

```sh
python3.14 -I pipeline/latest m27_runtime 26B131 --dry-run     # shows old -> new and the bumps
python3.14 -I pipeline/latest m27_runtime 26B131
python3.14 -I -B -m unittest discover -s pipeline/tests -p 'test_lock.py'
```

Then add a CHANGELOG entry, bump `VERSION` in `tools/macOS27Tool/src/report.py`, commit and push.

## 2. Golden image with the builder VM

The builder VM base (`/Volumes/HacktinVM/vm/base-golden`) is reused; it only needs rebuilding when macOS, Xcode or
Python changes ([builder path](builder-path.md), `pipeline/vm/README.md`). Each run clones it, and HacktinVM (119 GB)
has room for one clone, so remove the previous run's clone first:

```sh
python3.14 -I pipeline/vm/clones.py remove-clone <previous-run> --root /Volumes/HacktinVM/vm
```

Then run the build. HacktinVM is smaller than the disk guard's defaults allow for, so two overrides are needed:
`VM_DISK_NEED_GB=8` (the VM start's need, default 20, `pipeline/vm/start.sh`) and `M27_DISK_FLOOR_GB=5` (default 150,
`pipeline/diskguard.py`). They lower the guard; they do not make room, so check `df -h /Volumes/HacktinVM` shows at
least 15 GB free and the repository's volume has ~175 GB.

```sh
VM_DISK_NEED_GB=8 M27_DISK_FLOOR_GB=5 MACOS27_LOCAL_PINS=$PWD/store/local-pins-20261205.json \
  caffeinate -dims python3.14 -I pipeline/golden-run pipeline/assemblies/macpro71-26B131.json \
  --repo store/images/macpro71g-$(date +%Y%m%d)
```

`MACOS27_LOCAL_PINS` names the local pins file the artifacts on this Mac were made with (`pipeline/lock.py`); without
it rows whose artifact was rebuilt here fail the inputs stage. Use a new `--repo` name per build.

It ends with `Golden image committed: …` and `Record: store/runs/<run>`. Check the record's `inputs.json`:
`m27_runtime.sha256` is the hash the row pins now (step 1), not the last one.

## 3. The stick

```sh
sudo python3.14 -I pipeline/stick-update <run> --note "local pins store/local-pins-20261205.json; dev, unproven" --dry-run
sudo python3.14 -I pipeline/stick-update <run> --note "local pins store/local-pins-20261205.json; dev, unproven"
```

`pipeline/stick-update` writes the run's kit (its share, `store/tmp/<run>/share`) to `/Volumes/M27` with
`stick.write_kit`: it removes and rewrites `kit/` and `m27/`, writes `stick.json` (keeping the drive's boot and
basesystem fields, adding `kit_updated` and `kit_source`) and the manifest, then checks the drive against it. It
refuses, before writing, a run that did not commit, a drive that is not mounted, internal or HacktinVM, a drive for
another assembly, a run whose `m27_runtime` is not the one pinned now, and a checkout with uncommitted changes (they
would ship in `m27/`). Run as root, it hashes the EFI partition before and after and stops with exit 5 if it changed.

Before writing, it completes each `m27_runtime` copy in the share (`hooks/*/inputs`, `post/*/inputs`) as
`pipeline/make-on-mac` completes the row: `m27-runtime-on-mac` fills `embed/stubs` and `replace/dyld` from the pinned
golden_gate_userspace images (the golden run ships them empty). The `runtime <copy>: completed` lines report it, and
its log is in `store/tmp/stick-update-runtime-*/runtime.log`. It refuses, with exit 2 and before touching the drive,
a copy whose manifest lists no programs (a `--no-embed` payload: rebuild step 1 in embed mode, re-pin, rerun step 2),
or one that still lacks the `sbin/launchd` and `usr/libexec/xpcproxy` stubs afterwards. `--dry-run` shows
`would complete` and makes nothing.

Expect ~35 minutes for ~30 GB at ~14 MB/s; `df` on M27 can look flat for a while because the old kit's blocks are reused.
It ends `verified N files … check_manifest ok`. `/Volumes/M27/install` then shows the kit's version after its manifest
check (`USB installer  macOS27Tool …, kit <kit_updated>`).

## After

- Remove the run's clone when the next build needs the room (step 2). Leave `out/` and `base-golden` on HacktinVM.
- `store/tmp/<run>` (~94 GB, the share the kit came from) can go once the stick is checked; delete it outside the agent
  (its safety check refuses recursive deletes inside the repository).
- If the EFI partition is changed on purpose, take a new backup: `sudo dd if=/dev/rdiskNs1 of=… bs=1m` plus a per-file
  sha256 list, as in `~/Documents/stick-efi-20261205/README.txt`. The current partition (`0154813f…`) is not that
  backup (`1398…`).
- Install from the stick and check the issues the update was for; see [install](install.md).
