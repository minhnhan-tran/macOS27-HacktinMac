#!/bin/sh
# golden-gate-amd-media-gl (kc-hook, macpro71 pack): the RX 580's VideoToolbox (AMDRadeonVADriver2, AMDRadeonVADriver)
# and OpenGL (AMDRadeonX4000GLDriver relabelled x86_64, ATIRadeonX4000SCLib) drivers from Tahoe 25G342, into the Tahoe
# AMD bundles the extensions base layer installed. Runs after golden-gate-amd-metal-polaris and before
# golden-gate-native-metal-framebuffer.
# Then the System kernel collection darwin27-kernel linked: AMDSupport's AtiFbInterrupt::enable(void*) always re-runs
# doEnable(), so the first hardware encode after a cold boot gets the VCE timestamp interrupt (src/edit_vce_irq.py).
# The code uses AVX2/BMI (a Haswell cache), so the recipe is in the macpro71 pack only. No CPU check here: the hook may
# run on a builder whose CPU is not the target's.
set -eu
S=${1:?System mount}; H=$(cd "$(dirname "$0")" && pwd)
IN=$H/inputs/amd_media_gl/root/System/Library/Extensions
E=$S/System/Library/Extensions
for b in AMDRadeonVADriver2.bundle AMDRadeonVADriver.bundle AMDRadeonX4000GLDriver.bundle; do
    [ -f "$E/$b/Contents/Info.plist" ] || { echo "golden-gate-amd-media-gl: $E/$b missing (extensions layer)" >&2; exit 1; }
done
put() {   # put SOURCE DEST: root:wheel 0755, restricted, as patch.json declares (the Recovery has no install(1))
    mkdir -p "$(dirname "$2")"
    if [ -e "$2" ]; then chflags norestricted "$2"; fi
    cp "$1" "$2.new.$$"
    chown root:wheel "$2.new.$$"
    chmod 755 "$2.new.$$"
    mv -f "$2.new.$$" "$2"
    chflags restricted "$2"
}
for f in AMDRadeonVADriver2.bundle/Contents/MacOS/AMDRadeonVADriver2 AMDRadeonVADriver.bundle/Contents/MacOS/AMDRadeonVADriver \
         AMDRadeonX4000GLDriver.bundle/Contents/MacOS/AMDRadeonX4000GLDriver \
         AMDRadeonX4000GLDriver.bundle/Contents/MacOS/ATIRadeonX4000SCLib.dylib; do
    put "$IN/$f" "$E/$f"
done
echo "golden-gate-amd-media-gl: installed AMDRadeonVADriver2, AMDRadeonVADriver, AMDRadeonX4000GLDriver (x86_64) and ATIRadeonX4000SCLib"
# The System kernel collection darwin27-kernel linked (set order: its hook ran first): AMDSupport's
# AtiFbInterrupt::enable(void*) always re-runs doEnable(), so the first encode after a cold boot gets its VCE interrupt
# (src/edit_vce_irq.py, edits/system-kc.json). Edited in place on a copy, then moved over with mode/owner as before.
K=$S/System/Library/KernelCollections/SystemKernelExtensions.kc
[ -f "$K" ] || { echo "golden-gate-amd-media-gl: $K missing (darwin27-kernel links it)" >&2; exit 1; }
cp -p "$K" "$K.new.$$"
"${OCLP_PYTHON:?}" -I "$H/edit_vce_irq.py" "$K.new.$$" || { rm -f "$K.new.$$"; exit 1; }
chown root:wheel "$K.new.$$"; chmod 644 "$K.new.$$"
mv -f "$K.new.$$" "$K"
shasum -a 256 "$K"
