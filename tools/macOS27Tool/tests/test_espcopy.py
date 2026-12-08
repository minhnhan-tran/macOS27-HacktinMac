"""copy-esp: checks both EFI partitions, moves the target's files aside, copies, compares, blesses."""
import os
import plistlib
import shutil
import subprocess
import sys
import tempfile
import types
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'src'))
import espcopy as E   # noqa: E402


class Console:
    def __init__(self, answer='COPY'):
        self.lines, self.answer = [], answer

    def item(self, text, level='steps', ok=None, **_):
        self.lines.append((text, ok))

    def ask(self, prompt):
        return self.answer

    def text(self):
        return '\n'.join(t for t, _ in self.lines)


class Host:
    """diskutil info/mount/unmount, ditto and bless over two folders standing for EFI partitions."""
    def __init__(self, root, internal=True, removable=False, same_disk=False):
        self.calls = []
        self.points = {'disk4s1': root / 'stick', 'disk0s1': root / 'internal'}
        self.mounted = set()
        self.disks = {'disk4': dict(Internal=False, Removable=True, MediaName='USB stick'),
                      'disk0': dict(Internal=internal, Removable=removable, MediaName='WD SN770')}
        self.same = same_disk

    def run(self, argv, check=True, timeout=120):
        self.calls.append(argv)
        out = b''
        if argv[:3] == ['diskutil', 'info', '-plist']:
            d = argv[3]
            if d in self.disks:
                info = dict(self.disks[d], WholeDisk=True, DeviceIdentifier=d)
            elif d in self.points:
                parent = 'disk4' if self.same else d[:-2]
                info = dict(WholeDisk=False, Content='EFI', ParentWholeDisk=parent, DeviceIdentifier=d,
                            WritableVolume=True)
                if d in self.mounted:
                    info['MountPoint'] = str(self.points[d])
            else:
                info = dict(WholeDisk=False, Content='Apple_APFS', ParentWholeDisk=d[:5], DeviceIdentifier=d)
            out = plistlib.dumps(info)
        elif argv[:2] == ['diskutil', 'mount']:
            self.mounted.add(argv[-1])
        elif argv[:2] == ['diskutil', 'unmount']:
            self.mounted.discard(argv[-1])
        elif argv[0] == 'ditto':
            shutil.copytree(argv[-2], argv[-1], dirs_exist_ok=True)
        return subprocess.CompletedProcess(argv, 0, out, b'')


def opencore(root):
    oc = root / 'EFI' / 'OC'
    (oc / 'Kexts' / 'Lilu.kext').mkdir(parents=True)
    (oc / 'OpenCore.efi').write_bytes(b'oc')
    (oc / 'config.plist').write_bytes(b'<plist/>')
    (oc / 'Kexts' / 'Lilu.kext' / 'Info.plist').write_bytes(b'lilu')
    (root / 'EFI' / 'BOOT').mkdir()
    (root / 'EFI' / 'BOOT' / 'BOOTx64.efi').write_bytes(b'boot')


def args(**kw):
    return types.SimpleNamespace(**dict(dict(source='disk4', target='disk0', dry_run=False, no_bless=False,
                                             confirm=None), **kw))


class CopyEsp(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp()); self.addCleanup(shutil.rmtree, self.tmp)
        (self.tmp / 'stick').mkdir(); (self.tmp / 'internal').mkdir()
        opencore(self.tmp / 'stick')

    def test_copies_compares_and_blesses_an_empty_internal_efi(self):
        host, c = Host(self.tmp), Console()
        self.assertEqual(E.copy_esp(args(), c, host), 0)
        self.assertEqual(E.files(self.tmp / 'stick'), E.files(self.tmp / 'internal'))
        ditto = [x for x in host.calls if x[0] == 'ditto'][0]
        self.assertEqual(ditto[:4], ['ditto', '--norsrc', '--noextattr', '--noacl'])
        bless = [x for x in host.calls if x[0] == 'bless'][0]
        self.assertEqual(bless, ['bless', '--mount', str(self.tmp / 'internal'), '--setBoot', '--file',
                                 str(self.tmp / 'internal/EFI/OC/OpenCore.efi')])
        self.assertIn(['diskutil', 'mount', 'readOnly', 'disk4s1'], host.calls)   # the stick only read
        self.assertEqual(host.mounted, set())                                      # both unmounted again
        self.assertIn('4 files, same sha256', c.text())   # OpenCore.efi, config.plist, Lilu, BOOTx64

    def test_what_the_target_holds_is_moved_aside_never_removed(self):
        (self.tmp / 'internal' / 'EFI' / 'OC').mkdir(parents=True)
        (self.tmp / 'internal' / 'EFI' / 'OC' / 'config.plist').write_bytes(b'old')
        (self.tmp / 'internal' / 'notes.txt').write_bytes(b'n')
        self.assertEqual(E.copy_esp(args(), Console(), Host(self.tmp), now=lambda f: '20261208-120000'), 0)
        aside = self.tmp / 'internal' / 'EFI-before-copy-20261208-120000'
        self.assertEqual((aside / 'EFI' / 'OC' / 'config.plist').read_bytes(), b'old')
        self.assertEqual((aside / 'notes.txt').read_bytes(), b'n')
        self.assertEqual((self.tmp / 'internal/EFI/OC/config.plist').read_bytes(), b'<plist/>')

    def test_dry_run_and_no_bless(self):
        host = Host(self.tmp)
        self.assertEqual(E.copy_esp(args(dry_run=True), Console(), host), 0)
        self.assertFalse(list((self.tmp / 'internal').iterdir()))
        self.assertFalse([x for x in host.calls if x[0] in ('ditto', 'bless')])
        host = Host(self.tmp)
        self.assertEqual(E.copy_esp(args(no_bless=True), Console(), host), 0)
        self.assertFalse([x for x in host.calls if x[0] == 'bless'])

    def test_refuses(self):
        for host, why in ((Host(self.tmp, internal=False), 'not on an internal, fixed disk'),
                          (Host(self.tmp, removable=True), 'not on an internal, fixed disk'),
                          (Host(self.tmp, same_disk=True), 'same disk')):
            c = Console()
            self.assertEqual(E.copy_esp(args(), c, host), 2)
            self.assertIn(why, c.text())
            self.assertFalse([x for x in host.calls if x[0] in ('ditto', 'bless') or x[:2] == ['diskutil', 'mount']])
        c = Console()
        self.assertEqual(E.copy_esp(args(target='disk0s2'), c, Host(self.tmp)), 2)
        self.assertIn('not an EFI partition', c.text())

    def test_not_confirmed_writes_nothing(self):
        host = Host(self.tmp)
        self.assertEqual(E.copy_esp(args(), Console(answer='yes'), host), 1)
        self.assertFalse(list((self.tmp / 'internal').iterdir()))
        self.assertFalse([x for x in host.calls if x[0] in ('ditto', 'bless')])

    def test_a_source_without_opencore_is_refused(self):
        os.remove(self.tmp / 'stick/EFI/OC/OpenCore.efi')
        c = Console()
        self.assertEqual(E.copy_esp(args(), c, Host(self.tmp)), 2)
        self.assertIn('not an OpenCore EFI', c.text())

    def test_failures_after_the_checks_are_reported_not_raised(self):
        for failing, code, why in (('ditto', 3, 'ditto failed'), ('bless', 4, 'bless failed'),
                                   ('mount', 2, 'did not mount')):
            host = Host(self.tmp)
            real = host.run
            def run(argv, check=True, timeout=120, failing=failing, real=real):
                if argv[0] == failing or (failing == 'mount' and argv[:2] == ['diskutil', 'mount']):
                    host.calls.append(argv)
                    return subprocess.CompletedProcess(argv, 1, b'', b'boom')
                return real(argv, check, timeout)
            host.run = run
            c = Console()
            self.assertEqual(E.copy_esp(args(), c, host), code, failing)
            self.assertIn(why, c.text())
            self.assertEqual(host.mounted, set())

    def test_a_difference_after_copying_stops_before_bless(self):
        host = Host(self.tmp)
        real = host.run
        def run(argv, check=True, timeout=120):
            r = real(argv, check, timeout)
            if argv[0] == 'ditto':
                (Path(argv[-1]) / 'OC' / 'config.plist').write_bytes(b'short')
            return r
        host.run = run
        c = Console()
        self.assertEqual(E.copy_esp(args(), c, host), 3)
        self.assertIn('EFI/OC/config.plist', c.text())
        self.assertFalse([x for x in host.calls if x[0] == 'bless'])


if __name__ == '__main__':
    unittest.main()
