# Commands

`m27` is the one command you type, on every Mac involved: the Mac that makes the USB installer, the USB installer's
Recovery, and the Mac running macOS 27 with m27. `m27` on its own lists the commands for where it runs, with the macOS27Tool
and macOS versions; `macOS27Tool help --all` adds the developer commands; `macOS27Tool COMMAND --help` gives a command's options.

| Command | Runs on | What it does |
|---|---|---|
| [`verify-release`](#macos27tool-verify-release) | anywhere | checks a release is the one the project signed: run it before `create-installer` |
| [`create-installer`](#macos27tool-create-installer) | any Mac on its own macOS | makes the USB installer (asks for your password to write the drive) |
| [`install`](#macos27tool-install) | the USB installer's Recovery | installs macOS 27 on this Mac |
| [`copy-esp`](#macos27tool-copy-esp) | the installed Mac (USB installer plugged in), or the USB installer's Recovery | copies the stick's OpenCore EFI onto the internal disk's empty EFI partition and makes it the start-up disk |
| [`doctor`](#macos27tool-doctor) | any Mac on its own macOS | checks this Mac is ready to make the USB installer (new in v0.0.2) |
| [`status`](#macos27tool-status) | anywhere | one screen about macOS27Tool on this Mac (new in v0.0.2) |
| [`report`](#macos27tool-report) | anywhere | one file with what a developer needs, for a GitHub issue |
| [`verify`](#macos27tool-verify) | a Mac with macOS27Tool | checks every installed pack file against its manifest |
| [`explain`](#macos27tool-explain) | a Mac with macOS27Tool, or the Mac that made the installer | where a file comes from and every edit to it |
| [`run`](#macos27tool-run) | a Mac with macOS27Tool | runs an ARM program with the runtime's diagnostics (new in v0.0.2) |
| [`aot`](#macos27tool-aot) | a Mac with macOS27Tool | the runtime's ahead-of-time caches (new in v0.0.2) |

A command started where it doesn't belong stops and says where it runs (exit code 5).

## macOS27Tool verify-release

```sh
./macOS27Tool verify-release [vX.Y.Z | FOLDER]
```

Checks that the release files are the ones the project signed, before anything runs with your password: the signatures
on `SHA256SUMS` and `release.json` against the keys macOS27Tool carries (`tools/macOS27Tool/data/release-keys.pub`), every file present
against its sha256 (with the downloads in `~/Library/Caches/m27`), and that the public tag is the commit `release.json`
names. With `vX.Y.Z` it downloads that release's signed files first; with a folder it checks the files there, or a USB
installer (`/Volumes/M27`). On the USB installer, plain `macOS27Tool verify-release` checks that drive. One line per check:
PASS, FAIL, or SKIP with the reason (SKIP means not checked). Any FAIL exits 4: don't go on.

| Option | |
|---|---|
| `--offline` | no network: the tag is not looked up (`vX.Y.Z` needs the network) |
| `--cache DIR` | the downloads to check as well |

## macOS27Tool create-installer

```sh
sudo ./macOS27Tool create-installer [/dev/diskN] [--model MODEL | --profile FILE] [--dry-run]
```

Run `./macOS27Tool verify-release` right before it, as yourself: `sudo` runs macOS27Tool's files as root, so check them first.
`sudo ./macOS27Tool` runs only python.org's Python 3.14, and only while it is root's alone (`./macOS27Tool doctor` checks this and
prints the fix). It refuses a release whose signature does not hold (exit 4).

**v0.0.1 is unsigned** (the project's decision for this first release; signing returns in v0.0.2). Download
`SHA256SUMS` with `release.json` and put both beside m27: macOS27Tool checks every file against them, says UNSIGNED on
every command that reads the release, and refuses any file that does not match (exit 4). An unsigned release
proves its files are unchanged, not who made them.

Asks which Mac the installer is for (a proven model, or a profile file from `macOS27Tool detect`) and which USB drive to use,
and needs its name typed before erasing it. Then it downloads what the release pins (each file checked against its
sha256), prepares the packs and the kit, and writes the USB drive: OpenCore and the Recovery on `M27BOOT`, macOS27Tool and the
kit on `M27`. It ends with what to do on the Intel Mac.

| Option | |
|---|---|
| `/dev/diskN` | the USB drive (asked when left out) |
| `--model MODEL` | the Mac to build for, for example `MacBookPro9,2` |
| `--profile FILE` | a profile from `macOS27Tool detect`, for a Mac that is not a proven model |
| `--dry-run` | ask the questions and show the plan; write nothing |
| `--confirm DISK` | the typed confirmation, given ahead (scripts) |
| `--release FILE` | the release.json to download from (default: the one beside macOS27Tool) |
| `--cache DIR` | where downloads are kept |
| `--minimum-bytes N` | the smallest USB drive accepted |

## macOS27Tool doctor

```sh
macOS27Tool doctor [--for create-installer | ci | release] [--offline]
```

Read only. Checks the Python running macOS27Tool (python.org's 3.14 on the Mac that makes the installer; `sudo ./macOS27Tool` runs only that Python, and only while it is root's alone), Xcode and its Metal
toolchain, the macOS version, the free disk against the release's peak, that each download URL answers, and that each
download has a mirror. A failing check names its fix; any failure exits 5. `--for release` also requires the exact Xcode
version and a mirror for every download; `--offline` skips the network checks.

## macOS27Tool install

```sh
/Volumes/M27/install [/dev/diskN] [--dry-run] [--resume FOLDER]
```

Run in Terminal in the USB installer's Recovery. Checks this Mac against the release, asks which disk, and needs
`ERASE` typed. Then it installs in seven steps: lay out the disk, copy macOS 27, add Intel support, link the kernel,
apply the packs, seal, and make it bootable. It ends with a summary: the time it took, the files and edits the packs
brought, the kernel repairs, and the log.

| Option | |
|---|---|
| `/dev/diskN` | the internal disk (asked when left out) |
| `--dry-run` | check the Mac and the disk and show the steps; write nothing |
| `--resume FOLDER` | continue a failed install at the step it stopped in (`/Volumes/M27/m27-install-DATE`), when that step can run again |
| `--confirm WORD` | the typed confirmation, given ahead (scripts) |

## macOS27Tool copy-esp

```sh
sudo macOS27Tool copy-esp --from disk4 --to disk0 [--dry-run] [--no-bless] [--confirm COPY]
```

An install from the stick leaves the internal disk's EFI partition empty (`install --esp-empty`, which the stick's
`/Volumes/M27/install` passes), and the Mac goes on starting the stick's OpenCore. Fix what needs fixing on the stick's
EFI first; then this copies it onto the internal disk's EFI partition and sets that as the start-up disk.

It checks that the source holds `EFI/OC/OpenCore.efi` and `config.plist`, and that the target is the EFI partition of an
internal, fixed disk other than the source's. What the target holds is moved aside to `EFI-before-copy-DATE` on it, never
removed. The copy is `ditto --norsrc --noextattr --noacl`; the sha256 of every file is compared afterwards, and any
difference stops before the start-up disk is set. The stick is mounted read-only.

| Option | |
|---|---|
| `--from DEV` | the stick's EFI partition (`diskN` names its partition 1) |
| `--to DEV` | the internal disk's EFI partition |
| `--dry-run` | check both and show the plan; write nothing |
| `--no-bless` | copy and compare, leave the start-up disk as is |
| `--confirm WORD` | `COPY`, given ahead (scripts) |

## macOS27Tool status

```sh
m27 status [--log json]
```

Read only. macOS27Tool's release, where it runs, macOS and its build, the Mac, SIP and the boot arguments, the install record
and live patches, the ahead-of-time caches, and the last command that stopped.

## macOS27Tool report

```sh
macOS27Tool report [--output FILE]
```

Writes one text file for a GitHub issue: macOS27Tool's version, this Mac, its `macOS27Tool detect` profile, the last command's log and
the install record. Serial numbers, hardware UUIDs, computer, user and Wi-Fi names, e-mail and hardware addresses are
removed before it is written. From the USB installer use `/Volumes/M27/report`, which writes into the drive's
`reports` folder.

## macOS27Tool verify

```sh
macOS27Tool verify [ROOT] [--manifests FILE|DIR]...
```

Checks every installed pack file against its manifest and lists the ones that differ (exit code 4 when any does).

## macOS27Tool explain

```sh
macOS27Tool explain [PATH | NAME | RECIPE]
```

Where a file comes from (Apple, OCLP, a Tahoe donor or macOS27Tool) and every edit made to it, with its bytes and its reason.

## macOS27Tool run

```sh
m27 run [-v | -vv] [--interp] [--stats] [--allow-unsigned] PROGRAM [ARGS]
```

ARM-only programs run when you start them as usual; `m27 run` is for the runtime's diagnostics: `-v` and `-vv` print
what it does, `--stats` prints counts at exit, `--interp` uses the interpreter only, `--allow-unsigned` runs an
unsigned program. The program's output and exit code are its own. Under `sudo`, `-v` is ignored.

## macOS27Tool aot

```sh
sudo macOS27Tool aot                 # build the caches of the programs the release ships; valid ones are skipped
macOS27Tool aot --status             # valid, missing and stale caches, and the start-up job
sudo macOS27Tool aot --background    # the same build, detached, at background priority
sudo macOS27Tool aot --clear         # remove the caches; the start-up job builds them again
```

The runtime's ahead-of-time caches make ARM programs start faster. They are in `/private/var/db/m27`, which every user,
root and the system's services read, so building and removing them needs your password. A start-up job (`m27.aot`)
builds them once after the first start-up and again after each runtime update; `m27 status` shows how far it is.

## Output

Every command takes the same detail levels:

| Flag | Shows |
|---|---|
| `--quiet` | progress and the questions only |
| (none) | each step and its check |
| `-v` | one line per file or recipe |
| `--show-edits` | every edit, with its origin, bytes and reason, and the hardware detection |
| `--log json` | one JSON event per line and nothing else |

On a terminal macOS27Tool draws with [Rich](https://github.com/Textualize/rich): the step being worked on stays at the bottom
with the overall progress, and the run ends with a summary. In a pipe or a log, or with `NO_COLOR` set or
`TERM=dumb`, it prints the same steps as plain lines. Everything the tools macOS27Tool runs print goes to the command's log
(`~/Library/Logs/m27`, `/Library/Logs/m27` as root, or `logs` on the USB installer), which a failure names.

| Variable | |
|---|---|
| `NO_COLOR` | no colour and no redrawn lines |
| `M27_THEME=dark\|light` | the colours for the terminal's background (otherwise macOS27Tool asks the terminal) |
| `M27_ASCII=1` | ASCII spinners and bars |
| `M27_RECORD=FILE.svg` | save the finished screen as SVG (or HTML for `.html`) |

## Exit codes

| Code | |
|---|---|
| 0 | done |
| 1 | stopped safely (the report says what was left untouched) |
| 2 | the command line is wrong |
| 3 | not enough space, or the wrong drive |
| 4 | a file did not match its sha256 |
| 5 | refused: the wrong Mac or place, or it needs your password |
