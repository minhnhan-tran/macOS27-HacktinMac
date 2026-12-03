#!/bin/sh
# golden-gate-amd-media-gl (kc-hook, macpro71 pack): the RX 580's VideoToolbox (AMDRadeonVADriver2, AMDRadeonVADriver),
# OpenGL (AMDRadeonX4000GLDriver relabelled x86_64, ATIRadeonX4000SCLib), and OpenCL GPU (3425AMD LLVM/CL2 libraries,
# libCLVMAMDilPlugin, AMDil, 3425AMD/CVMCompiler + libCoreVMClient.mono, Tahoe CVMServer, 14 AMD .pch/.bc resources, and
# com.apple.cvmsCompAgent3425AMD_x86_64{,_1} LaunchAgents) from Tahoe 25G342. Runs after golden-gate-amd-metal-polaris
# and before golden-gate-native-metal-framebuffer.
# Then the System kernel collection darwin27-kernel linked: AMDSupport's AtiFbInterrupt::enable(void*) always re-runs
# doEnable(), so the first hardware encode after a cold boot gets the VCE timestamp interrupt (src/edit_vce_irq.py).
# The code uses AVX2/BMI (a Haswell cache), so the recipe is in the macpro71 pack only. No CPU check here: the hook may
# run on a builder whose CPU is not the target's.
set -eu
S=${1:?System mount}; H=$(cd "$(dirname "$0")" && pwd)
IN=$H/inputs/amd_media_gl/root
E=$S/System/Library/Extensions
for b in AMDRadeonVADriver2.bundle AMDRadeonVADriver.bundle AMDRadeonX4000GLDriver.bundle; do
    [ -f "$E/$b/Contents/Info.plist" ] || { echo "golden-gate-amd-media-gl: $E/$b missing (extensions layer)" >&2; exit 1; }
done
for d in \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources \
    System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries \
    System/Library/LaunchAgents
do
    [ -d "$S/$d" ] || { echo "golden-gate-amd-media-gl: $S/$d missing (OpenCL/OpenGL framework layout)" >&2; exit 1; }
done
[ -f "$S/System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/CVMServer" ] || {
    echo "golden-gate-amd-media-gl: $S/System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/CVMServer missing" >&2
    exit 1
}

put() {   # put MODE SOURCE DEST: root:wheel MODE, restricted, as patch.json declares (the Recovery has no install(1))
    mode=$1; src=$2; dst=$3; dir=$(dirname "$dst")
    if [ ! -d "$dir" ]; then
        mkdir -p "$dir"
        chown root:wheel "$dir"
        chmod 755 "$dir"
    fi
    if [ -e "$dst" ]; then chflags norestricted "$dst"; fi
    cp "$src" "$dst.new.$$"
    chown root:wheel "$dst.new.$$"
    chmod "$mode" "$dst.new.$$"
    mv -f "$dst.new.$$" "$dst"
    chflags restricted "$dst"
}

for f in \
    System/Library/Extensions/AMDRadeonVADriver2.bundle/Contents/MacOS/AMDRadeonVADriver2 \
    System/Library/Extensions/AMDRadeonVADriver.bundle/Contents/MacOS/AMDRadeonVADriver \
    System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/AMDRadeonX4000GLDriver \
    System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/ATIRadeonX4000SCLib.dylib \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries/libCLVMAMDilPlugin.dylib \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries/AMDil.dylib \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries/3425AMD/libcl2module.dylib \
    System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/3425AMD/CVMCompiler \
    System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/3425AMD/libCoreVMClient.mono.dylib \
    System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/3425AMD/libLLVMContainer.dylib \
    System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/CVMServer
do
    put 755 "$IN/$f" "$S/$f"
done

for f in \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd.dbl.fmath.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd.dbl.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd.fmath.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd64.dbl.fmath.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd64.dbl.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd64.fmath.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/cl_kernel.amd64.pch \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/runtime.amdil64_ci.bc \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/runtime.amdil64_gfx10.bc \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/runtime.amdil64_si.bc \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/runtime.amdil_ci.bc \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/runtime.amdil_gfx10.bc \
    System/Library/Frameworks/OpenCL.framework/Versions/A/Resources/runtime.amdil_si.bc \
    System/Library/LaunchAgents/com.apple.cvmsCompAgent3425AMD_x86_64.plist \
    System/Library/LaunchAgents/com.apple.cvmsCompAgent3425AMD_x86_64_1.plist
do
    put 644 "$IN/$f" "$S/$f"
done

echo "golden-gate-amd-media-gl: installed 27 Tahoe 25G342 AMD VideoToolbox, OpenGL, and OpenCL 3425AMD/CVMServer files"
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
