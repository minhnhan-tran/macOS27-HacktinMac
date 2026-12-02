"""golden-gate-amd-media-gl: the kc-hook installs exactly the files patch.json declares, from the row, and refuses a
System without the AMD bundles; the row's GL driver is the extensions layer's relabelled x86_64; only the macpro71 set
holds the recipe (x86_64h code: AVX2/BMI, never Ivy Bridge).
python3 -m unittest discover -s patches/golden-gate-amd-media-gl/tests"""
import json
import os
import pathlib
import shutil
import struct
import subprocess
import tempfile
import unittest

UNIT = pathlib.Path(__file__).resolve().parents[1]
TOP = UNIT.parents[1]
NAME = UNIT.name
PATCH = json.loads((UNIT / 'patch.json').read_text())
BUNDLES = ('AMDRadeonVADriver2.bundle', 'AMDRadeonVADriver.bundle', 'AMDRadeonX4000GLDriver.bundle')
GL = 'System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/AMDRadeonX4000GLDriver'


def row_folder(path):
    """The first artifact line's store folder of a pipeline/inputs row, present or not."""
    for line in (TOP / path).read_text().splitlines():
        if line.strip() and not line.startswith('#'):
            return TOP / line.split()[1]
    raise AssertionError(f'row {path} has no artifact line')


def header(path):
    return struct.unpack_from('<IiI', path.read_bytes()[:12])


class Hook(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.tmp)
        # The test runs unprivileged: chown and chflags only record their calls.
        tools = self.tmp / 'bin'
        tools.mkdir()
        for tool in ('chown', 'chflags'):
            (tools / tool).write_text('#!/bin/sh\necho "%s $*" >> "%s"\n' % (tool, self.tmp / 'calls'))
            os.chmod(tools / tool, 0o755)
        self.env = dict(os.environ, PATH=f'{tools}:/usr/bin:/bin:/usr/sbin:/sbin')
        self.hook = self.tmp / 'hook'
        (self.hook / 'inputs').mkdir(parents=True)
        shutil.copy2(UNIT / 'src/kc-hook.sh', self.hook / 'kc-hook.sh')
        self.system = self.tmp / 'mnt'
        self.system.mkdir()

    def run_hook(self):
        return subprocess.run(['sh', '-eu', str(self.hook / 'kc-hook.sh'), str(self.system)],
                              env=self.env, capture_output=True, text=True)

    def test_refuses_a_system_without_the_bundles(self):
        r = self.run_hook()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('extensions layer', r.stderr)

    def test_installs_exactly_the_declared_files(self):
        art = row_folder('pipeline/inputs/25G342/amd_media_gl')
        if not art.is_dir():
            self.skipTest(f'row amd_media_gl is not in the store ({art})')
        os.symlink(art, self.hook / 'inputs/amd_media_gl')
        for bundle in BUNDLES:
            contents = self.system / 'System/Library/Extensions' / bundle / 'Contents'
            contents.mkdir(parents=True)
            (contents / 'Info.plist').write_text('<plist/>')
        # the extensions layer's x86_64h GL driver is there before the hook replaces it
        (self.system / GL).parent.mkdir(parents=True)
        (self.system / GL).write_bytes(b'x86_64h')
        r = self.run_hook()
        self.assertEqual(r.returncode, 0, r.stderr)
        calls = (self.tmp / 'calls').read_text().splitlines()
        for f in PATCH['files']:
            dest = self.system / f['path']
            self.assertEqual(dest.read_bytes(), (art / 'root' / f['path']).read_bytes(), f['path'])
            self.assertEqual(dest.stat().st_mode & 0o7777, int(f['install']['mode'], 8), f['path'])
            self.assertTrue(any(c.startswith(f'chown root:wheel {dest}.new.') for c in calls), f['path'])
            self.assertIn(f'chflags restricted {dest}', calls)
        self.assertIn(f'chflags norestricted {self.system / GL}', calls)
        installed = sorted(str(p.relative_to(self.system)) for p in self.system.rglob('*')
                           if p.is_file() and p.name != 'Info.plist')
        self.assertEqual(installed, sorted(f['path'] for f in PATCH['files']))


class Row(unittest.TestCase):
    def test_gl_driver_is_the_extensions_layers_relabelled_x86_64(self):
        art = row_folder('pipeline/inputs/25G342/amd_media_gl')
        src = row_folder('pipeline/inputs/golden/26B131/tahoe_extensions_donors') / 'payload/extensions' / GL
        if not art.is_dir() or not src.is_file():
            self.skipTest('row amd_media_gl or the extensions layer is not in the store')
        magic, cputype, subtype = header(art / 'root' / GL)
        self.assertEqual((magic, cputype, subtype & 0xffffff), (0xfeedfacf, 0x01000007, 3))
        self.assertEqual(header(src)[2] & 0xffffff, 8, 'the extensions layer GL driver is no longer x86_64h')
        build = json.loads((art / 'build.json').read_text())
        import hashlib
        self.assertEqual(build['gl_driver_source_sha256'], hashlib.sha256(src.read_bytes()).hexdigest())


class Sets(unittest.TestCase):
    def test_only_the_macpro71_set_holds_the_recipe(self):
        holders = sorted(p.name for p in (TOP / 'pipeline/sets').glob('*.txt')
                         if any(line.split('#')[0].split() == [NAME] for line in p.read_text().splitlines()))
        self.assertEqual(holders, ['macpro71.txt'])
        self.assertEqual(PATCH['pack'], 'macpro71')
        self.assertEqual(PATCH['requires']['gpu'], ['amd-polaris'])

    def test_runs_after_the_polaris_metal_driver(self):
        names = [line.split('#')[0].strip() for line in (TOP / 'pipeline/sets/macpro71.txt').read_text().splitlines()]
        self.assertLess(names.index('golden-gate-amd-metal-polaris'), names.index(NAME))


if __name__ == '__main__':
    unittest.main()
