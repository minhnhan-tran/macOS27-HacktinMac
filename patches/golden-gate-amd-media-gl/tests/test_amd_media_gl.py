"""golden-gate-amd-media-gl: the kc-hook installs exactly the files patch.json declares, from the row, and refuses a
System without the AMD bundles or OpenCL/OpenGL framework layout; the row's GL driver and OpenCL/3425AMD binaries are
relabelled x86_64, its cache-cut libraries are x86_64, and CVMServer is Tahoe's untouched universal binary; only the
macpro71 set holds the recipe (x86_64h code: AVX2/BMI, never Ivy Bridge); src/edit_vce_irq.py and edits/system-kc.json
write the same bytes into AMDSupport's member of the System kernel collection, and the helper refuses what it must.
python3 -m unittest discover -s patches/golden-gate-amd-media-gl/tests"""
import json
import os
import pathlib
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
HOOK = UNIT / 'src/kc-hook.sh'
ROW_FILES = [f for f in PATCH['files'] if 'origin' in f]
BUNDLES = ('AMDRadeonVADriver2.bundle', 'AMDRadeonVADriver.bundle', 'AMDRadeonX4000GLDriver.bundle')
FRAMEWORK_DIRS = (
    'System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries',
    'System/Library/Frameworks/OpenCL.framework/Versions/A/Resources',
    'System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries',
    'System/Library/LaunchAgents',
)
GL = 'System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/AMDRadeonX4000GLDriver'
CVMS = 'System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/CVMServer'
SYS_KC = 'System/Library/KernelCollections/SystemKernelExtensions.kc'
X86_64_BINARIES = [
    'System/Library/Extensions/AMDRadeonVADriver2.bundle/Contents/MacOS/AMDRadeonVADriver2',
    'System/Library/Extensions/AMDRadeonVADriver.bundle/Contents/MacOS/AMDRadeonVADriver',
    GL,
    'System/Library/Extensions/AMDRadeonX4000GLDriver.bundle/Contents/MacOS/ATIRadeonX4000SCLib.dylib',
    'System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries/libCLVMAMDilPlugin.dylib',
    'System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries/AMDil.dylib',
    'System/Library/Frameworks/OpenCL.framework/Versions/A/Libraries/3425AMD/libcl2module.dylib',
    'System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/3425AMD/CVMCompiler',
    'System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/3425AMD/libCoreVMClient.mono.dylib',
    'System/Library/Frameworks/OpenGL.framework/Versions/A/Libraries/3425AMD/libLLVMContainer.dylib',
]

sys.path.insert(0, str(TOP / 'tools/edit-engine/src'))
sys.path.insert(0, str(TOP / 'tools/edit-engine/tests'))
import engine   # noqa: E402
import fixture   # noqa: E402
import spec as S   # noqa: E402

KC_SPEC = S.load(UNIT / 'edits/system-kc.json')
ED = runpy.run_path(str(UNIT / 'src/edit_vce_irq.py'))
ENABLE = '__ZN14AtiFbInterrupt6enableEPv'


def row_folder(rel):
    for line in (TOP / rel).read_text().splitlines():
        s = line.strip()
        if s and not s.startswith('#'):
            return TOP / s.split()[1]
    raise AssertionError(f'no entry in {rel}')


def collection(code=None, member='com.apple.kext.AMDSupport', twice=False):
    """A small System collection: an unrelated kext carrying the same bytes first, then AMDSupport whose
    AtiFbInterrupt::enable(void*) holds CODE (the flag check, unedited by default) at +0xb7."""
    code = ED['FIND'] if code is None else code
    body = {0x40b7: code}
    if twice:
        body[0x4900] = code
    return fixture.fileset([
        ('com.apple.kext.Other', 0x1000, 0x2000, 0x800, {ENABLE: 0x2000}, {0x20b7: ED['FIND']}),
        (member, 0x1800, 0x4000, 0x1000, {ENABLE: 0x4000}, body)], size=0x10000)


class Hook(unittest.TestCase):
    def setUp(self):
        self.tmp = pathlib.Path(tempfile.mkdtemp(prefix='amd-media-gl.'))
        self.addCleanup(shutil.rmtree, self.tmp, True)
        self.system = self.tmp / 'System'
        self.hook = self.tmp / 'hook'
        (self.hook / 'inputs').mkdir(parents=True)
        shutil.copy2(HOOK, self.hook / 'kc-hook.sh')
        shutil.copy2(UNIT / 'src/edit_vce_irq.py', self.hook / 'edit_vce_irq.py')
        self.stubs = self.tmp / 'bin'
        self.stubs.mkdir()
        for tool in ('chown', 'chflags'):
            p = self.stubs / tool
            p.write_text(f'#!/bin/sh\necho "{tool} $*" >> "{self.tmp}/calls"\n')
            p.chmod(0o755)

    def populate_system(self, *, with_kc=True, with_cvm=True):
        for bundle in BUNDLES:
            contents = self.system / 'System/Library/Extensions' / bundle / 'Contents'
            contents.mkdir(parents=True, exist_ok=True)
            (contents / 'Info.plist').write_text('<plist/>')
        (self.system / GL).parent.mkdir(parents=True, exist_ok=True)
        (self.system / GL).write_bytes(b'x86_64h')
        for d in FRAMEWORK_DIRS:
            (self.system / d).mkdir(parents=True, exist_ok=True)
        if with_cvm:
            (self.system / CVMS).write_bytes(b'26B131-cvmserver')
        if with_kc:
            kc = self.system / SYS_KC
            kc.parent.mkdir(parents=True, exist_ok=True)
            kc.write_bytes(collection())
            kc.chmod(0o644)
            return kc
        return None

    def run_hook(self):
        env = {**os.environ, 'PATH': f'{self.stubs}:{os.environ["PATH"]}', 'OCLP_PYTHON': sys.executable}
        return subprocess.run(['sh', str(self.hook / 'kc-hook.sh'), str(self.system)],
                              env=env, capture_output=True, text=True)

    def test_refuses_a_system_without_the_bundles(self):
        r = self.run_hook()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('missing (extensions layer)', r.stderr)

    def test_refuses_a_system_without_cvmserver(self):
        self.populate_system(with_cvm=False)
        r = self.run_hook()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('CVMServer missing', r.stderr)

    def test_installs_the_row_files_and_edits_the_collection(self):
        art = row_folder('pipeline/inputs/25G342/amd_media_gl')
        if not art.is_dir():
            self.skipTest(f'row amd_media_gl is not in the store ({art})')
        self.assertEqual(len(ROW_FILES), 27)
        os.symlink(art, self.hook / 'inputs/amd_media_gl')
        kc = self.populate_system()
        r = self.run_hook()
        self.assertEqual(r.returncode, 0, r.stderr)
        calls = (self.tmp / 'calls').read_text().splitlines()
        self.assertEqual(kc.read_bytes(), engine.apply(KC_SPEC, collection())[0])
        self.assertEqual(kc.stat().st_mode & 0o7777, 0o644)
        self.assertTrue(any(c.startswith(f'chown root:wheel {kc}.new.') for c in calls))
        for f in ROW_FILES:
            dest = self.system / f['path']
            self.assertEqual(dest.read_bytes(), (art / 'root' / f['path']).read_bytes(), f['path'])
            self.assertEqual(dest.stat().st_mode & 0o7777, int(f['install']['mode'], 8), f['path'])
            self.assertTrue(any(c.startswith(f'chown root:wheel {dest}.new.') for c in calls), f['path'])
            self.assertIn(f'chflags restricted {dest}', calls)
        self.assertIn(f'chflags norestricted {self.system / GL}', calls)
        self.assertIn(f'chflags norestricted {self.system / CVMS}', calls)
        installed = sorted(str(p.relative_to(self.system)) for p in self.system.rglob('*')
                           if p.is_file() and p.name != 'Info.plist')
        self.assertEqual(installed, sorted(f['path'] for f in PATCH['files']))

    def test_refuses_a_system_without_the_collection(self):
        art = row_folder('pipeline/inputs/25G342/amd_media_gl')
        if not art.is_dir():
            self.skipTest(f'row amd_media_gl is not in the store ({art})')
        os.symlink(art, self.hook / 'inputs/amd_media_gl')
        self.populate_system(with_kc=False)
        r = self.run_hook()
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('darwin27-kernel links it', r.stderr)


class VceInterrupt(unittest.TestCase):
    """edits/system-kc.json declares what src/edit_vce_irq.py does; both refuse what they must."""

    def test_spec_validates(self):
        self.assertEqual(S.validate(KC_SPEC), [])
        self.assertEqual(KC_SPEC['path'], SYS_KC)
        self.assertIn({'path': SYS_KC, 'edits': 'edits/system-kc.json', 'install': {'mode': '0644', 'owner': 'root:wheel'}},
                      PATCH['files'])

    def test_script_and_spec_write_the_same_bytes(self):
        data = collection()
        out, at = ED['edit'](data)
        self.assertEqual(out, engine.apply(KC_SPEC, data)[0])
        self.assertEqual((at, out[at:at + 2]), (0x40b7 + 19, b'\x90\x90'))
        self.assertEqual(out[0x20b7:0x20b7 + len(ED['FIND'])], ED['FIND'], 'only AMDSupport is edited')
        self.assertEqual(sum(a != b for a, b in zip(data, out)), 2)

    def test_already_edited_is_left_alone(self):
        data = collection(ED['DONE'])
        self.assertEqual(ED['edit'](data), (data, None))

    def test_refusals(self):
        for data, why in ((collection(b'\xcc' * 26), 'matches'), (collection(twice=True), 'matches'),
                          (collection(member='com.apple.kext.AMDOther'), 'has no com.apple.kext.AMDSupport'),
                          (fixture.dylib(), 'not a kernel collection')):
            with self.assertRaises(SystemExit) as x:
                ED['edit'](data)
            self.assertIn(why, str(x.exception))


class RowAndSet(unittest.TestCase):
    def test_row_macho_headers_and_gl_driver(self):
        art = row_folder('pipeline/inputs/25G342/amd_media_gl')
        ext = row_folder('pipeline/inputs/golden/26B131/tahoe_extensions_donors')
        if not art.is_dir() or not ext.is_dir():
            self.skipTest('row amd_media_gl or tahoe_extensions_donors not in the store')
        for rel in X86_64_BINARIES:
            dst = (art / 'root' / rel).read_bytes()
            magic, cputype, subtype = struct.unpack_from('<III', dst, 0)
            self.assertEqual((magic, cputype, subtype & 0xffffff), (0xfeedfacf, 0x01000007, 3), rel)
        cvm = (art / 'root' / CVMS).read_bytes()
        self.assertEqual(struct.unpack_from('>I', cvm, 0)[0], 0xcafebabe, 'CVMServer must stay universal fat Mach-O')
        # The relabelled GL driver keeps Tahoe's exact code bytes (differs from source only in header subtype + signature).
        src = (ext / 'payload/extensions' / GL).read_bytes()
        dst = (art / 'root' / GL).read_bytes()
        self.assertEqual(struct.unpack_from('<I', src, 8)[0] & 0xffffff, 8)
        self.assertEqual(src[4096:4096 + 65536], dst[4096:4096 + 65536])

    def test_only_macpro71_set_carries_this_recipe(self):
        """Haswell-only code must never land on an Ivy Bridge image."""
        sets = sorted((TOP / 'pipeline/sets').glob('*.txt'))
        holders = [p.name for p in sets if NAME in p.read_text().split()]
        self.assertEqual(holders, ['macpro71.txt'])

    def test_runs_after_metal_polaris_in_macpro71(self):
        names = [line.split('#')[0].strip() for line in (TOP / 'pipeline/sets/macpro71.txt').read_text().splitlines()]
        self.assertLess(names.index('golden-gate-amd-metal-polaris'), names.index(NAME))


if __name__ == '__main__':
    unittest.main()
