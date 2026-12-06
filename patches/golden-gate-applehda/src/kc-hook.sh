#!/bin/sh
# golden-gate-applehda (kc-hook, macpro71 pack): analog audio on the PC's Realtek ALC892 without OCLP root patching.
# Tahoe 25G3xx and Golden Gate ship no x86 AppleHDA.kext, so AppleALC (layout-id 1, opencore-macpro71) has nothing to
# patch and only HDMI audio (AppleGFXHDA) appears. This installs Apple's own AppleHDA.kext 600.2 from Kernel Debug Kit
# 25A5279m (row applehda, built by make; Apple-signed and untouched, unlike OCLP's copy) and relinks the System kernel
# collection darwin27-kernel linked, so AppleHDA and its plug-ins (IOHDAFamily, AppleHDAController, DspFuncLib,
# AppleHDAHardwareConfigDriver, AppleMikeyDriver) are SystemKC members. The BootKC and its elides are left alone:
# AppleHDA is not a boot kext. The relink runs before any recipe that edits the SystemKC in place (set order:
# golden-gate-amd-media-gl follows), and links exactly the way darwin27-kernel does, with the same Tahoe kmutil.
# A kit whose darwin27-kernel installs prelinked collections (the stick's Recovery cannot link) carries a SystemKC the
# builder VM linked with this recipe applied too (golden-image.py captures it after this recipe), so nothing relinks.
#   kc-hook.sh SYSTEM_MOUNT     env OCLP_PYTHON
set -eu
SYS=$1; H=$(cd "$(dirname "$0")" && pwd)
IN=$H/inputs/applehda/root/System/Library/Extensions/AppleHDA.kext
KC=System/Library/KernelCollections; B=/.darwin27-kc-build
E=$SYS/System/Library/Extensions/AppleHDA.kext
[ -f "$IN/Contents/MacOS/AppleHDA" ] || { echo "golden-gate-applehda: no AppleHDA.kext in row applehda" >&2; exit 1; }
[ -f "$SYS/$KC/BootKernelExtensions.kc" ] && [ -f "$SYS/$KC/BootKernelExtensions.kc.elides" ] ||
    { echo "golden-gate-applehda: no BootKC from darwin27-kernel (set order: it runs first)" >&2; exit 1; }
# Install the bundle whole (a left-over copy from a failed run is replaced), as the installer would: root:wheel.
rm -rf "$E"
ditto "$IN" "$E"
chown -R root:wheel "$E"; chmod -R go-w "$E"
if "$OCLP_PYTHON" -I "$H/members.py" "$SYS/$KC/SystemKernelExtensions.kc" | grep -qx com.apple.driver.AppleHDA; then
    # A prelinked kit: darwin27-kernel installed the SystemKC a builder VM linked with this recipe applied
    # (pipeline/prelinked_kc.py keys it on this hook and row applehda too); the stick's Recovery cannot link.
    echo "golden-gate-applehda: installed AppleHDA.kext; the SystemKC already links it" >&2
    exit 0
fi
W=$(mktemp -d); trap 'rm -rf "$W" "$SYS$B"' EXIT
cp "$H/inputs/tahoe_kmutil" "$W/kmutil"; chmod 755 "$W/kmutil"
if [ "$(uname -m)" = arm64 ] && ! arch -x86_64 /usr/bin/true 2>/dev/null; then
    softwareupdate --install-rosetta --agree-to-license >&2 || :
    arch -x86_64 /usr/bin/true || { echo "golden-gate-applehda: no Rosetta in the builder; cannot run the x86_64 kmutil" >&2; exit 32; }
fi
# Tahoe's libKernelCollectionBuilder (Golden Gate's refuses x86_64), loaded by a thin x86_64 kmutil: as darwin27-kernel.
install -m 644 "$H/inputs/tahoe_kc_builder" "$W/kcbuilder.dylib"; codesign -s - -f "$W/kcbuilder.dylib"
"$OCLP_PYTHON" -I "$H/kmutil_builder.py" "$W/kmutil" @executable_path/kcbuilder.dylib
codesign -s - -f "$W/kmutil"
# The same build path as darwin27-kernel: the System collection links against the BootKC linked there.
rm -rf "$SYS$B"; mkdir "$SYS$B"
cp "$SYS/$KC/BootKernelExtensions.kc" "$SYS/$KC/BootKernelExtensions.kc.elides" "$SYS$B/"
"$W/kmutil" create -n sys -a x86_64 --allow-missing-kdk -R "$SYS" -k "$SYS/System/Library/Kernels/kernel" -V release \
    -B "$B/BootKernelExtensions.kc" -S "$B/SystemKernelExtensions.kc" \
    $(sed 's/^/--elide-identifier /' "$SYS$B/BootKernelExtensions.kc.elides")
"$OCLP_PYTHON" -I "$H/members.py" "$SYS$B/SystemKernelExtensions.kc" > "$W/members"
for id in com.apple.driver.AppleHDA com.apple.iokit.IOHDAFamily com.apple.driver.AppleHDAController com.apple.driver.DspFuncLib; do
    grep -qx "$id" "$W/members" || { echo "golden-gate-applehda: the relinked SystemKC has no $id" >&2; exit 1; }
done
cmp -s "$SYS$B/BootKernelExtensions.kc" "$SYS/$KC/BootKernelExtensions.kc" ||
    { echo "golden-gate-applehda: kmutil changed the BootKC" >&2; exit 1; }
install -o root -g wheel -m 644 "$SYS$B/SystemKernelExtensions.kc" "$SYS/$KC/SystemKernelExtensions.kc"
echo "golden-gate-applehda: installed AppleHDA.kext 600.2 and relinked the SystemKC ($(wc -l < "$W/members" | tr -d ' ') members)" >&2
