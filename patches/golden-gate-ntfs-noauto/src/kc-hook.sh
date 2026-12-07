#!/bin/sh
# golden-gate-ntfs-noauto (kc-hook): NTFS volumes are not auto-mounted. macOS 27 mounts NTFS only through FSKit (lifs),
# and that mount never returns here, so DiskArbitration, which runs its requests one at a time, stalls every later
# disk request behind it, the RAM disk Setup Assistant needs included (#20). The plist is put back root:wheel 0644
# restricted.
set -eu
S=${1:?System mount}; H=$(cd "$(dirname "$0")" && pwd)
F=$S/System/Library/Filesystems/ntfs.fs/Contents/Info.plist
W=$(mktemp /private/var/tmp/ntfs-noauto.XXXXXX)
"${OCLP_PYTHON:?}" -I "$H/noauto.py" "$S" "$W"
chflags noschg,nouchg,norestricted "$F"
rm -f "$F"
install -o root -g wheel -m 644 "$W" "$F"
chflags restricted "$F"
rm -f "$W"
echo "golden-gate-ntfs-noauto: $(shasum -a 256 "$F" | cut -c1-16) $F"
