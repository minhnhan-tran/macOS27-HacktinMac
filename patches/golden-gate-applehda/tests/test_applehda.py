"""golden-gate-applehda: the hook installs AppleHDA.kext and relinks the SystemKC (kmutil stubbed), the row, the set."""
import json
import os
import pathlib
import plistlib
import runpy
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

UNIT = pathlib.Path(__file__).resolve().parent.parent
TOP = UNIT.parent.parent
NAME = UNIT.name
PATCH = json.loads((UNIT / 'patch.json').read_text())
KC = 'System/Library/KernelCollections'
HDA = 'System/Library/Extensions/AppleHDA.kext'
CHAIN = ('com.apple.driver.AppleHDA', 'com.apple.iokit.IOHDAFamily', 'com.apple.driver.AppleHDAController',
         'com.apple.driver.DspFuncLib')
P = runpy.run_path(str(TOP / 'pipeline' / 'prelinked_kc.py'))


def fileset(ids):
    """A minimal x86_64 MH_FILESET holding LC_FILESET_ENTRY commands for IDS (what members.py reads)."""
    cmds = b''
    for i in ids:
        name = i.encode() + b'\0'
        size = (32 + len(name) + 7) & ~7
        cmds += struct.pack('<IIQQII', 0x80000035, size, 0, 0, 32, 0) + name.ljust(size - 32, b'\0')
    return struct.pack('<IIIIIIII', 0xfeedfacf, 0x01000007, 3, 12, len(ids), len(cmds), 0, 0) + cmds


def row_folder(row):
    for line in (TOP / row).read_text().splitlines():
        if line and not line.startswith('#'):
            return TOP / line.split()[1]
    raise AssertionError(row)


class Hook(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix='applehda.'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.sys = self.tmp / 'System'
        self.hook = self.tmp / 'hook'
        (self.hook / 'inputs').mkdir(parents=True)
        for n in ('kc-hook.sh', 'members.py', 'kmutil_builder.py'):
            shutil.copy2(UNIT / 'src' / n, self.hook / n)
        kext = self.hook / 'inputs/applehda/root' / HDA / 'Contents'
        (kext / 'MacOS').mkdir(parents=True)
        (kext / 'MacOS/AppleHDA').write_bytes(b'applehda')
        (kext / 'Info.plist').write_bytes(plistlib.dumps({'CFBundleIdentifier': CHAIN[0], 'CFBundleVersion': '600.2'}))
        (self.hook / 'inputs/tahoe_kc_builder').write_bytes(b'dylib')
        self.bin = self.tmp / 'bin'; self.bin.mkdir()
        self.log = self.tmp / 'calls'
        def stub(name, body):
            (self.bin / name).write_text('#!/bin/sh\n' + body)
            (self.bin / name).chmod(0o755)
        for tool in ('chown', 'codesign', 'softwareupdate'):
            stub(tool, f'echo "{tool} $*" >> "{self.log}"\n')
        stub('uname', 'echo x86_64\n')
        # install -o root -g wheel: the owner needs root; keep the copy and the mode.
        stub('install', 'a=; while [ $# -gt 0 ]; do case "$1" in -o|-g) shift 2 ;; *) a="$a \"$1\""; shift ;; esac; done\n'
             'eval exec /usr/bin/install $a\n')
        # kmutil: record the call, then write the System collection the test asks for at the -S path.
        (self.hook / 'inputs/tahoe_kmutil').write_text(
            '#!/bin/sh\necho "kmutil $*" >> "%s"\nwhile [ $# -gt 0 ]; do [ "$1" = -S ] && S=$2; shift; done\n'
            'cp "%s" "$SYSROOT$S"\n' % (self.log, self.tmp / 'linked.kc'))
        self.linked(CHAIN + ('com.apple.kernel', 'com.apple.iokit.IOAudioFamily'))
        # kmutil_builder.py edits a real Mach-O; the stub kmutil is a script, so stand in for it.
        (self.hook / 'kmutil_builder.py').write_text('import sys\nprint("builder", sys.argv[1:])\n')

    def linked(self, ids):
        (self.tmp / 'linked.kc').write_bytes(fileset(ids))

    def populate(self, *, skc_ids=('com.apple.kernel', 'com.apple.iokit.IOAudioFamily')):
        k = self.sys / KC; k.mkdir(parents=True)
        (k / 'BootKernelExtensions.kc').write_bytes(b'boot')
        (k / 'BootKernelExtensions.kc.elides').write_text('com.apple.driver.AppleACPIPlatform\n')
        (k / 'SystemKernelExtensions.kc').write_bytes(fileset(skc_ids))
        (self.sys / 'System/Library/Kernels').mkdir(parents=True)
        (self.sys / 'System/Library/Kernels/kernel').write_bytes(b'kernel')
        (self.sys / 'System/Library/Extensions').mkdir(parents=True, exist_ok=True)

    def run_hook(self):
        env = {**os.environ, 'PATH': f'{self.bin}:{os.environ["PATH"]}', 'OCLP_PYTHON': sys.executable,
               'SYSROOT': str(self.sys)}
        return subprocess.run(['sh', str(self.hook / 'kc-hook.sh'), str(self.sys)], env=env, capture_output=True,
                              text=True)

    def calls(self):
        return self.log.read_text() if self.log.exists() else ''

    def test_installs_the_bundle_and_relinks_the_system_collection(self):
        self.populate()
        r = self.run_hook()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual((self.sys / HDA / 'Contents/MacOS/AppleHDA').read_bytes(), b'applehda')
        self.assertEqual((self.sys / KC / 'SystemKernelExtensions.kc').read_bytes(), (self.tmp / 'linked.kc').read_bytes())
        self.assertEqual((self.sys / KC / 'BootKernelExtensions.kc').read_bytes(), b'boot')
        kmutil = [l for l in self.calls().splitlines() if l.startswith('kmutil ')]
        self.assertEqual(len(kmutil), 1)
        for arg in ('create -n sys -a x86_64', '-R ' + str(self.sys), '-B /.darwin27-kc-build/BootKernelExtensions.kc',
                    '-S /.darwin27-kc-build/SystemKernelExtensions.kc',
                    '--elide-identifier com.apple.driver.AppleACPIPlatform'):
            self.assertIn(arg, kmutil[0])
        self.assertIn('chown -R root:wheel ' + str(self.sys / HDA), self.calls())
        self.assertFalse((self.sys / '.darwin27-kc-build').exists(), 'the build folder is removed')

    def test_a_relink_without_the_hda_chain_stops_the_hook(self):
        self.populate(); self.linked(('com.apple.kernel', 'com.apple.driver.AppleHDA'))
        before = (self.sys / KC / 'SystemKernelExtensions.kc').read_bytes()
        r = self.run_hook()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('com.apple.iokit.IOHDAFamily', r.stderr)
        self.assertEqual((self.sys / KC / 'SystemKernelExtensions.kc').read_bytes(), before)

    def test_a_system_collection_already_holding_applehda_is_not_relinked(self):
        """A prelinked kit's SystemKC (the builder VM linked it with this recipe applied)."""
        self.populate(skc_ids=CHAIN + ('com.apple.kernel',))
        before = (self.sys / KC / 'SystemKernelExtensions.kc').read_bytes()
        r = self.run_hook()
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertNotIn('kmutil ', self.calls())
        self.assertEqual((self.sys / KC / 'SystemKernelExtensions.kc').read_bytes(), before)
        self.assertTrue((self.sys / HDA / 'Contents/MacOS/AppleHDA').is_file())

    def test_refuses_a_system_without_darwin27_kernels_boot_collection(self):
        (self.sys / 'System/Library/Extensions').mkdir(parents=True)
        r = self.run_hook()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('darwin27-kernel', r.stderr)

    def test_a_left_over_bundle_is_replaced(self):
        self.populate()
        stale = self.sys / HDA / 'Contents/MacOS/Stale'; stale.parent.mkdir(parents=True); stale.write_bytes(b'old')
        self.assertEqual(self.run_hook().returncode, 0)
        self.assertFalse(stale.exists())


class Members(unittest.TestCase):
    def test_members_reads_fileset_entries(self):
        with tempfile.NamedTemporaryFile(suffix='.kc') as f:
            f.write(fileset(('b.id', 'a.id'))); f.flush()
            out = subprocess.run([sys.executable, '-I', str(UNIT / 'src/members.py'), f.name], capture_output=True,
                                 text=True, check=True).stdout.split()
        self.assertEqual(out, ['a.id', 'b.id'])

    def test_shared_helpers_match_darwin27_kernel(self):
        for n in ('members.py', 'kmutil_builder.py'):
            self.assertEqual((UNIT / 'src' / n).read_bytes(), (TOP / 'patches/darwin27-kernel/src' / n).read_bytes(), n)


class Prelinked(unittest.TestCase):
    def share(self, d, relinker):
        for name in P['SOURCES']:
            f = d / 'assembly-source' / name
            f.parent.mkdir(parents=True, exist_ok=True)
            f.mkdir(exist_ok=True) if name in ('hardware', 'tahoe-donors') else f.write_text(name)
        for folder in ('01-darwin27-kernel',) + (('05-golden-gate-applehda',) if relinker else ()):
            h = d / 'hooks' / folder; h.mkdir(parents=True, exist_ok=True)
            for name in P['HOOK_FILES']:
                (h / name).write_text(folder + name)
        return d

    def lines(self, share, relinkers=()):
        recipe = dict(inputs=dict(native='n'), oclp='o', target='macpro71')
        return P['lines'](recipe, share, lambda item: 'row %s X' % item[4:], '01-darwin27-kernel', relinkers)

    def test_a_set_with_this_recipe_keys_its_row_and_hook(self):
        with tempfile.TemporaryDirectory() as t:
            share = self.share(pathlib.Path(t), True)
            plain = self.lines(share)
            keyed = self.lines(share, [(NAME, '05-golden-gate-applehda')])
            self.assertEqual(keyed[:len(plain)], plain, 'a set without a relinker keeps its key lines')
            self.assertIn('row applehda X', keyed)
            self.assertIn('relinker ' + NAME, keyed)
            key = P['key_of'](keyed)
            (share / 'hooks/05-golden-gate-applehda/kc-hook.sh').write_text('changed')
            self.assertNotEqual(key, P['key_of'](self.lines(share, [(NAME, '05-golden-gate-applehda')])))

    def test_golden_image_captures_after_this_recipe(self):
        src = (TOP / 'pipeline/stages/golden-image.py').read_text()
        self.assertIn("KC_RELINKERS = ('golden-gate-applehda',)", src)
        self.assertEqual(set(P['RELINKERS']), {NAME})


class RowAndSet(unittest.TestCase):
    def test_patch_declares_its_rows(self):
        self.assertEqual(PATCH['inputs'], ['applehda', 'tahoe_kmutil', 'tahoe_kc_builder'])
        self.assertEqual(PATCH['pack'], 'macpro71')

    def test_row_is_apples_signed_applehda_600_2(self):
        art = row_folder('pipeline/inputs/25G342/applehda')
        if not art.is_dir():
            self.skipTest('row applehda not in the store')
        k = art / 'root' / HDA
        info = plistlib.loads((k / 'Contents/Info.plist').read_bytes())
        self.assertEqual((info['CFBundleIdentifier'], info['CFBundleVersion']), (CHAIN[0], '600.2'))
        plugins = {p.name for p in (k / 'Contents/PlugIns').iterdir()}
        self.assertLessEqual({'IOHDAFamily.kext', 'AppleHDAController.kext', 'DspFuncLib.kext',
                              'AppleHDAHALPlugIn.bundle'}, plugins)
        if shutil.which('codesign'):
            out = subprocess.run(['codesign', '-dvv', str(k)], capture_output=True, text=True).stderr
            self.assertIn('Authority=Software Signing', out)

    def test_only_macpro71_set_carries_this_recipe(self):
        sets = sorted((TOP / 'pipeline/sets').glob('*.txt'))
        holders = [p.name for p in sets if NAME in [l.split('#')[0].strip() for l in p.read_text().splitlines()]]
        self.assertEqual(holders, ['macpro71.txt'])

    def test_relinks_before_the_in_place_system_collection_edit(self):
        names = [line.split('#')[0].strip() for line in (TOP / 'pipeline/sets/macpro71.txt').read_text().splitlines()]
        self.assertLess(names.index('darwin27-kernel'), names.index(NAME))
        self.assertLess(names.index('golden-gate-userspace'), names.index(NAME))
        self.assertLess(names.index(NAME), names.index('golden-gate-amd-media-gl'))


if __name__ == '__main__':
    unittest.main()
