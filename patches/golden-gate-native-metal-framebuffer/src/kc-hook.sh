#!/bin/sh
# golden-gate-native-metal-framebuffer (kc-hook, macpro71 pack): the metal-framebuffer icon fix as an m27 native
# library, /usr/lib/m27/native/libmetal-framebuffer.dylib, with its program list (.programs: iconservicesagent, DockHelper, ControlCenter, NotificationCenter, Maps, system apps),
# which m27's native preload loads into the listed programs. On the PC's RX 580 (Metal driver: golden-gate-amd-metal-
# polaris) it turns the icon service's framebuffer reads into texture reads, so icons are drawn instead of blank.
# Runs after macos27tool-runtime (which installs /usr/lib/m27 and the libm27 that reads usr/lib/m27/native).
set -eu
S=${1:?System mount}; H=$(cd "$(dirname "$0")" && pwd)
IN=$H/inputs/native_metal_framebuffer/root/usr/lib/m27/native
D=$S/usr/lib/m27
[ -f "$D/libm27.dylib" ] || { echo "golden-gate-native-metal-framebuffer: $D/libm27.dylib missing (macos27tool-runtime)" >&2; exit 1; }
put() {   # put SOURCE DEST: root:wheel 0644, as patch.json declares (the Recovery has no install(1))
    mkdir -p "$(dirname "$2")"
    cp "$1" "$2.new.$$"
    chown root:wheel "$2.new.$$"
    chmod 644 "$2.new.$$"
    mv -f "$2.new.$$" "$2"
}
# m27 loads only from a folder owned like usr/lib/m27 and not writable by group or others
[ -d "$D/native" ] || mkdir "$D/native"
chown "$(stat -f %u "$D"):$(stat -f %g "$D")" "$D/native"
chmod 755 "$D/native"
put "$IN/libmetal-framebuffer.dylib" "$D/native/libmetal-framebuffer.dylib"
put "$IN/libmetal-framebuffer.programs" "$D/native/libmetal-framebuffer.programs"
echo "golden-gate-native-metal-framebuffer: installed native/libmetal-framebuffer.dylib for $(tr '\n' ' ' < "$IN/libmetal-framebuffer.programs")"
