"""golden-gate-ntfs-noauto: the edit spec, the hook's python and the recipe agree.
NTFS_INFO_PLIST=FILE also checks the 26B131 ntfs.fs Info.plist against the spec's expect."""
import hashlib
import json
import os
import plistlib
import sys
import unittest
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE / 'src'))
import noauto  # noqa: E402

SPEC = json.loads((HERE / 'edits' / 'ntfs-info.json').read_text())
PATCH = json.loads((HERE / 'patch.json').read_text())


def sample(fmt=plistlib.FMT_BINARY, types=noauto.TYPES, impl=('UserFS',)):
    media = {t: {'FSMediaProperties': {'Content Hint': t}, 'FSProbeExecutable': 'ntfs.util'} for t in types}
    return plistlib.dumps({'FSImplementation': list(impl), 'FSMediaTypes': media, 'CFBundleIdentifier': 'com.apple.filesystems.ntfs'},
                          fmt=fmt, sort_keys=False)


class Spec(unittest.TestCase):
    def test_one_set_per_media_type(self):
        keys = [tuple(e['args']['key']) for e in SPEC['edits']]
        self.assertEqual(keys, [('FSMediaTypes', t, 'autodiskmount') for t in noauto.TYPES])
        self.assertTrue(all(e['op'] == 'plist.set' and e['args']['value'] is False for e in SPEC['edits']))

    def test_patch_names_the_spec_and_the_file(self):
        f, = PATCH['files']
        self.assertEqual((f['path'], f['edits']), (noauto.PLIST, 'edits/ntfs-info.json'))
        self.assertEqual(SPEC['path'], noauto.PLIST)
        self.assertEqual(PATCH['stage'], 'oclp-hook')

    def test_hook_expect_is_the_spec_expect(self):
        self.assertEqual(noauto.EXPECT, SPEC['expect'])

    def test_hook_needs_only_src(self):
        # the builder stages a recipe's src/ alone (hooks/NN-name/), so nothing in src may reach outside it
        for f in (HERE / 'src').iterdir():
            text = f.read_text()
            self.assertNotIn('parent.parent', text, f.name)
            self.assertNotIn('edits/', text.replace('(edits/ntfs-info.json)', ''), f.name)


class Noauto(unittest.TestCase):
    def test_sets_false_on_every_type_and_keeps_format_and_order(self):
        for fmt in (plistlib.FMT_BINARY, plistlib.FMT_XML):
            data = sample(fmt)
            out = noauto.noauto(data)
            self.assertEqual(out.startswith(b'bplist00'), fmt == plistlib.FMT_BINARY)
            root = plistlib.loads(out)
            self.assertEqual(list(root), list(plistlib.loads(data)))
            for t in noauto.TYPES:
                self.assertIs(root['FSMediaTypes'][t]['autodiskmount'], False)

    def test_refuses_another_bundle(self):
        with self.assertRaises(SystemExit):
            noauto.noauto(sample(types=noauto.TYPES[:2]))
        with self.assertRaises(SystemExit):
            noauto.noauto(sample(impl=('kext', 'UserFS')))      # an ntfs.kext came back: this recipe is not needed

    def test_main_refuses_a_file_not_in_expect(self):
        tmp = Path(os.environ.get('TMPDIR', '/tmp')) / ('ntfs-noauto-test-%d' % os.getpid())
        (tmp / Path(noauto.PLIST).parent).mkdir(parents=True, exist_ok=True)
        (tmp / noauto.PLIST).write_bytes(sample())
        with self.assertRaises(SystemExit):
            noauto.main(str(tmp), str(tmp / 'out'))
        self.assertFalse((tmp / 'out').exists())

    @unittest.skipUnless(os.environ.get('NTFS_INFO_PLIST'), 'set NTFS_INFO_PLIST to the 26B131 ntfs.fs Info.plist')
    def test_26B131_file_matches_expect(self):
        data = Path(os.environ['NTFS_INFO_PLIST']).read_bytes()
        (before, after), = SPEC['expect'].items()
        self.assertEqual(hashlib.sha256(data).hexdigest(), before)
        self.assertEqual(hashlib.sha256(noauto.noauto(data)).hexdigest(), after)


if __name__ == '__main__':
    unittest.main()
