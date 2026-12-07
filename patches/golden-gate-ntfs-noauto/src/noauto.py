"""ntfs.fs's Info.plist with autodiskmount = false on every FSMediaTypes entry, so DiskArbitration does not auto-mount
NTFS volumes (#20).

  noauto.py SYSTEM OUT

Writes OUT from SYSTEM/PLIST in the file's own format and key order, as tools/edit-engine's plist.set writes it
(edits/ntfs-info.json); the result must be the file EXPECT names, or the build stops. EXPECT is the spec's expect
pair, kept here because the builder stages only src/ (tests/test_noauto.py keeps the two the same). The bundle must still be the
FSKit-only (UserFS) NTFS with the three media types this was made for."""
import hashlib
import plistlib
import sys
from pathlib import Path

PLIST = 'System/Library/Filesystems/ntfs.fs/Contents/Info.plist'
TYPES = ('EBD0A0A2-B9E5-4433-87C0-68B6B72699C7', 'Partitionless', 'Windows_NTFS')
EXPECT = {'3abb8a56538c605893b59c4efaa3431f83259535d09f00c8fae0038c690c6ed6':      # 26B131
          '6501f3ee811b7523d5dd6313eb823f4a078d8a9c9e1e597b5dd1c7f9c442f8dc'}


def noauto(data):
    root = plistlib.loads(data)
    media = root.get('FSMediaTypes', {})
    if sorted(media) != sorted(TYPES) or root.get('FSImplementation') != ['UserFS']:
        raise SystemExit('ntfs-noauto: %s is not the FSKit-only NTFS with media types %s' % (PLIST, ', '.join(TYPES)))
    for name in TYPES:
        media[name]['autodiskmount'] = False
    fmt = plistlib.FMT_BINARY if data.startswith(b'bplist00') else plistlib.FMT_XML
    return plistlib.dumps(root, fmt=fmt, sort_keys=False)


def main(system, out):
    data = (Path(system) / PLIST).read_bytes()
    have = hashlib.sha256(data).hexdigest()
    if have in EXPECT.values():                         # already applied
        Path(out).write_bytes(data)
        return
    if have not in EXPECT:
        raise SystemExit('ntfs-noauto: %s is %s, not a file this recipe was made for' % (PLIST, have))
    edited = noauto(data)
    if hashlib.sha256(edited).hexdigest() != EXPECT[have]:
        raise SystemExit('ntfs-noauto: the edited %s is not the expected file' % PLIST)
    Path(out).write_bytes(edited)


if __name__ == '__main__':
    main(*sys.argv[1:3])
