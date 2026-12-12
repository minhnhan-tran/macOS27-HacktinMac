# golden-gate-native-metal-framebuffer

The metal-framebuffer icon fix for AMD Polaris (RX 580) on macOS 27 (26B131), shipped as an
m27 native library.

## Problem

macOS 27's icon renderer (RenderBox, in `iconservicesagent`) draws icons with shaders that read
the framebuffer. That works only on Apple GPUs. On the RX 580, every Dock and app icon came out
as a blank, transparent square.

## What it installs

The patch installs two files into `/usr/lib/m27/native/`. Both are made from the `native_metal_framebuffer`
row by `make`, and are root:wheel 0644 in a 0755 folder:

- **`libmetal-framebuffer.dylib`:** `patches/golden-gate-metal-framebuffer` r18, the FB_SYSTEM build.
  - It rewrites each pipeline that reads the framebuffer so that it reads textures instead, at
    pipeline compile time.
  - The compile has a time limit, and the original shader is used on any failure.
- **`libmetal-framebuffer.programs`:** the programs to load the library into:
  `/System/Library/CoreServices/iconservicesagent` and the Dock's
  `Dock.app/Contents/XPCServices/DockHelper.xpc/Contents/MacOS/DockHelper` (r2) and
  `ControlCenter.app/Contents/MacOS/ControlCenter` (r3) and
  `NotificationCenter.app/Contents/MacOS/NotificationCenter` (r4) and
  `/System/Applications/Maps.app/Contents/MacOS/Maps` (r5), and every other arm64e app in
  `/System/Applications` and `/System/Applications/Utilities` (r6).

The m27 runtime's native preload (m27 0.5.0 and later, from `macos27tool-runtime`) loads the library
into the programs listed in its `.programs` file. The hook therefore runs after `macos27tool-runtime`.

## Proof

The MSI B460M PC (i5-10400, RX 580) ran the same two files. They were installed by hand with
`runtime-update.sh`, on 2026-11-30:

- `shader-check` showed that AMD's compiler service compiled the rewritten icon shader once
  texture reads had Apple's AIR 2.8+ form.
- The icon service then logged no blank icons, where r16 had logged 94 and 50.
- After a Dock cache reset, the Dock showed its icons.
- A fresh install has no stale Dock cache, so it needs no reset.

## Verify

On the PC after install:
- `/usr/lib/m27/native/libmetal-framebuffer.dylib` and `libmetal-framebuffer.programs` exist, root:wheel 0644.
- `log show --last 10m --predicate 'eventMessage CONTAINS "metal-framebuffer"'` shows `metal-framebuffer:` lines
  from iconservicesagent.
- The Dock and Finder show app icons, not transparent squares.
- `vmmap $(pgrep -u 501 -x DockHelper) | grep libmetal-framebuffer` shows the library once the Dock menu has
  opened, and a Dock icon's right-click menu has its glass background.
- The menu bar shows the Wi-Fi/network and Bluetooth icons, and `vmmap $(pgrep -u 501 -x ControlCenter) | grep
  libmetal-framebuffer` shows the library.

## Validation

m27pc 2026-12-12, fresh install from image macpro71g-20261212 (r6, kit golden-26B131-20261212-110732-0ce5a9): the desktop runs on the native RX 580 framebuffer (AMDSupport and AMD framebuffer kexts loaded, 2560x1440).

## Revisions
- r6 2026-12-04 Adds every arm64e app in /System/Applications and /System/Applications/Utilities on 26B131 (64 apps)
  to the program list. Their Liquid Glass popovers use the same framebuffer-reading RenderBox shaders: Calendar's Add
  Event popover had no glass background (the year view showed through New Event / New Reminder), like Maps' Map
  Modes before r5. Ordinary windows, sidebars and menus drew correctly without the library, and the library leaves
  pipelines that don't read their attachments unchanged. On the m27pc PC (RX 580, 26B131), after a reboot, Calendar,
  Notes, System Settings, Music, Photos and Reminders run with the library mapped, and Calendar's popover draws with a
  solid background. The library is unchanged (r18).
- r5 2026-12-04 Adds Maps to the program list. Maps draws its Liquid Glass popovers (Map Modes) with the same
  framebuffer-reading RenderBox shaders, so without the library the popover's glass background was missing in its
  lower half (what was behind the window showed through) and the mode thumbnails had grainy, speckled edges. On the
  m27pc PC (RX 580, 26B131), Maps started with the library draws the Map Modes popover with a solid glass background
  and clean edges. The library is unchanged (r18).
- r4 2026-12-04 Adds NotificationCenter to the program list. The desktop widgets are hosted and drawn by
  NotificationCenter with RenderBox shaders that read the framebuffer, so on the RX 580 every widget showed as an empty
  grey tile (the frames were there, the content was not); a 2026-12-03 screenshot on the PC already shows it. On the
  m27pc PC (RX 580, 26B131), NotificationCenter started with the library draws the widgets' content (calendar, clock,
  weather, reminders). The library is unchanged (r18).
- r3 2026-12-04 Adds ControlCenter to the program list. The menu-bar Wi-Fi/network and Bluetooth
  items are ControlCenter's, and their icons are drawn by RenderBox shaders that read the framebuffer, so on the
  RX 580 they came out blank: the items were there (clicking the blank Bluetooth slot opened its popup) but showed
  nothing. The library has to be loaded when ControlCenter starts; loading it later doesn't help. On the m27pc PC
  (RX 580, 26B131), ControlCenter started with the library draws both icons. MenuBarAgent doesn't need it. The
  library is unchanged (r18).
- r2 2026-12-04 Adds DockHelper to the program list (issue #15). The Dock's right-click menu window
  belongs to DockHelper, which draws its glass with RenderBox shaders that read the framebuffer. The RX 580
  driver accepts them but draws them empty, so the menu showed text with no background. With DockHelper
  listed, the m27pc PC (RX 580, 26B131) drew the menu's glass. The library is unchanged (r18).
- r1 2026-11-30 First version: metal-framebuffer r18 plus iconservicesagent's program list. Both files are
  byte-identical to the ones running on the PC.
