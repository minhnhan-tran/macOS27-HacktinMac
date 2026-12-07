"""ntfs.fs's Info.plist with autodiskmount = false on every FSMediaTypes entry, so DiskArbitration does not auto-mount
NTFS volumes (#20).

  noauto.py SYSTEM OUT

Writes OUT from SYSTEM/PLIST in the file's own format and key order, as tools/edit-engine's plist.set writes it
(edits/ntfs-info.json); the result must be the spec's expected file, or the build stops. The bundle must still be the
FSKit-only (UserFS) NTFS with the three media types this was made for."""
import hashlib
import json
import plistlib
import sys
from pathlib import Path

PLIST = 'System/Library/Filesystems/ntfs.fs/Contents/Info.plist'
TYPES = ('EBD0A0A2-B9E5-4433-87C0-68B6B72699C7', 'Partitionless', 'Windows_NTFS')
SPEC = Path(__file__).resolve().parent.parent / 'edits' / 'ntfs-info.json'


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
    expect = json.loads(SPEC.read_text())['expect']
    have = hashlib.sha256(data).hexdigest()
    if have in expect.values():                         # already applied
        Path(out).write_bytes(data)
        return
    if have not in expect:
        raise SystemExit('ntfs-noauto: %s is %s, not a file this recipe was made for' % (PLIST, have))
    edited = noauto(data)
    if hashlib.sha256(edited).hexdigest() != expect[have]:
        raise SystemExit('ntfs-noauto: the edited %s does not match edits/ntfs-info.json' % PLIST)
    Path(out).write_bytes(edited)


if __name__ == '__main__':
    main(*sys.argv[1:3])
