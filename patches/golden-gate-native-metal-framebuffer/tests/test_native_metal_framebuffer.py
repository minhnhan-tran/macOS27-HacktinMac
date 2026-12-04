"""golden-gate-native-metal-framebuffer: recipe, row and hook agree, and the hook installs both files as declared."""
import json, os, pathlib, subprocess, sys, tempfile, unittest

TOP = pathlib.Path(__file__).resolve().parents[3]
HERE = TOP / 'patches/golden-gate-native-metal-framebuffer'
PATHS = ('usr/lib/m27/native/libmetal-framebuffer.dylib', 'usr/lib/m27/native/libmetal-framebuffer.programs')


class Recipe(unittest.TestCase):
    def setUp(self):
        self.recipe = json.loads((HERE / 'patch.json').read_text())

    def test_files_come_from_the_row(self):
        self.assertEqual([f['path'] for f in self.recipe['files']], list(PATHS))
        for f in self.recipe['files']:
            self.assertEqual(f['origin']['row'], 'native_metal_framebuffer')
            self.assertEqual(f['install'], {'mode': '0644', 'owner': 'root:wheel'})
        self.assertEqual(self.recipe['inputs'], ['native_metal_framebuffer'])
        self.assertEqual(self.recipe['requires']['gpu'], ['amd-polaris'])

    def test_after_the_runtime_in_the_macpro71_set(self):
        names = [l.split()[0] for l in (TOP / 'pipeline/sets/macpro71.txt').read_text().splitlines()
                 if l.strip() and not l.startswith('#')]
        self.assertIn('golden-gate-native-metal-framebuffer', names)
        self.assertLess(names.index('macos27tool-runtime'), names.index('golden-gate-native-metal-framebuffer'))

    def test_row_is_pinned_for_26B131(self):
        row = (TOP / 'pipeline/inputs/golden/26B131/native_metal_framebuffer').read_text().splitlines()
        sha, path = [l for l in row if l and not l.startswith('#')][-1].split()
        self.assertRegex(sha, r'^[0-9a-f]{64}$')
        self.assertTrue(path.startswith('store/artifacts/native-metal-framebuffer-26B131-'))

    def test_fix_revision_matches_the_fix(self):
        # the row records the metal-framebuffer revision it was made from; keep it at the fix's current one
        import re
        rev = int(re.search(r'#define FB_REVISION "(\d+)"',
                            (TOP / 'patches/golden-gate-metal-framebuffer/build/src/encoder.m').read_text()).group(1))
        self.assertIn(f'r{rev}', (TOP / 'pipeline/inputs/golden/26B131/native_metal_framebuffer').read_text())



class Programs(unittest.TestCase):
    DOCKHELPER = '/System/Library/CoreServices/Dock.app/Contents/XPCServices/DockHelper.xpc/Contents/MacOS/DockHelper'
    CONTROLCENTER = '/System/Library/CoreServices/ControlCenter.app/Contents/MacOS/ControlCenter'
    NOTIFICATIONCENTER = '/System/Library/CoreServices/NotificationCenter.app/Contents/MacOS/NotificationCenter'
    MAPS = '/System/Applications/Maps.app/Contents/MacOS/Maps'

    def entries(self):
        lines = (HERE / 'src/libmetal-framebuffer.programs').read_text().splitlines()
        return [l for l in lines if l and not l.startswith('#')]

    def test_lists_icon_service_dock_helper_control_center_notification_center_and_maps(self):
        # The Dock menu window belongs to DockHelper, whose RenderBox glass reads the framebuffer:
        # without the library there the menu has no background on the RX 580 (issue #15).
        # ControlCenter draws the menu-bar Wi-Fi and Bluetooth icons the same way; without it they are blank.
        # NotificationCenter draws the desktop widgets the same way; without it they are empty grey tiles.
        # Maps draws its Map Modes popover glass the same way; without it the background is missing.
        self.assertEqual(self.entries()[:5], ['/System/Library/CoreServices/iconservicesagent', self.DOCKHELPER,
                                              self.CONTROLCENTER, self.NOTIFICATIONCENTER, self.MAPS])

    def test_lists_the_system_apps(self):
        # r6: the apps' Liquid Glass popovers read the framebuffer as well (Calendar's Add Event popover had no
        # background); every arm64e app in /System/Applications{,/Utilities} on 26B131 is listed, once each.
        e = self.entries()
        self.assertEqual(len(e), len(set(e)))
        apps = [x for x in e if x.startswith('/System/Applications/')]
        self.assertGreaterEqual(len(apps), 60)
        for x in ('/System/Applications/Calendar.app/Contents/MacOS/Calendar',
                  '/System/Applications/Utilities/Terminal.app/Contents/MacOS/Terminal',
                  '/System/Applications/System Settings.app/Contents/MacOS/System Settings'):
            self.assertIn(x, apps)
        for x in apps:
            self.assertRegex(x, r'^/System/Applications/(Utilities/)?[^/]+\.app/Contents/MacOS/[^/]+$')

    def test_entries_are_absolute_system_paths(self):
        for e in self.entries():
            # programs on the sealed system volume only (Maps is under /System/Applications)
            self.assertTrue(e.startswith(('/System/Library/', '/System/Applications/')), e)
            self.assertEqual(e, e.strip(), e)

class Hook(unittest.TestCase):
    def run_hook(self, with_runtime=True):
        t = pathlib.Path(tempfile.mkdtemp())
        sysm, h = t / 'sys', t / 'hook'
        (sysm / 'usr/lib/m27').mkdir(parents=True)
        if with_runtime: (sysm / 'usr/lib/m27/libm27.dylib').write_bytes(b'm27')
        src = h / 'inputs/native_metal_framebuffer/root/usr/lib/m27/native'; src.mkdir(parents=True)
        (src / 'libmetal-framebuffer.dylib').write_bytes(b'fix')
        (src / 'libmetal-framebuffer.programs').write_text((HERE / 'src/libmetal-framebuffer.programs').read_text())
        hook = h / 'kc-hook.sh'; hook.write_text((HERE / 'src/kc-hook.sh').read_text())
        # chown to root:wheel needs root: run it with a stand-in chown on PATH
        bin_ = t / 'bin'; bin_.mkdir(); (bin_ / 'chown').write_text('#!/bin/sh\nexit 0\n'); os.chmod(bin_ / 'chown', 0o755)
        env = dict(os.environ, PATH=f'{bin_}:{os.environ["PATH"]}')
        return subprocess.run(['sh', str(hook), str(sysm)], capture_output=True, text=True, env=env), sysm

    def test_installs_both_files(self):
        r, sysm = self.run_hook()
        self.assertEqual(r.returncode, 0, r.stderr)
        for p in PATHS:
            self.assertTrue((sysm / p).is_file(), p)
            self.assertEqual(oct((sysm / p).stat().st_mode & 0o777), '0o644')
        self.assertEqual(oct((sysm / 'usr/lib/m27/native').stat().st_mode & 0o777), '0o755')

    def test_refuses_without_the_runtime(self):
        r, sysm = self.run_hook(with_runtime=False)
        self.assertNotEqual(r.returncode, 0)
        self.assertFalse((sysm / PATHS[0]).exists())


if __name__ == '__main__':
    unittest.main()
