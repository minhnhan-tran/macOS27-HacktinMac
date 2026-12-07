"""pipeline/stick-update: which runs, drives and checkouts it refuses before writing, and the stick.json it writes."""
import contextlib, datetime, importlib.machinery, importlib.util, io, json, os, subprocess, tempfile, unittest
from pathlib import Path

TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
_loader = importlib.machinery.SourceFileLoader('stick_update', os.path.join(TOP, 'pipeline', 'stick-update'))
_spec = importlib.util.spec_from_loader('stick_update', _loader)
assert _spec is not None
SU = importlib.util.module_from_spec(_spec)
_loader.exec_module(SU)

A, B = 'a' * 64, 'b' * 64


class StickUpdate(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.top = Path(self.tmp.name)
        row = self.top / 'pipeline' / 'inputs' / 'golden' / '26B131' / 'm27_runtime'
        row.parent.mkdir(parents=True)
        row.write_text('# m27 runtime payload\n- store/artifacts/m27-runtime-x/payload\n%s store/artifacts/m27-runtime-x/payload\n' % A)
        self.rid = 'golden-26B131-20261206-184759-0a4e5c'

    def tearDown(self):
        self.tmp.cleanup()

    def make_run(self, status='committed', runtime=A, work=True):
        r = self.top / 'store' / 'runs' / self.rid
        r.mkdir(parents=True, exist_ok=True)
        w = self.top / 'store' / 'tmp' / self.rid
        (w / 'share').mkdir(parents=True, exist_ok=True)
        (w / 'share' / 'kit.json').write_text(json.dumps({'assembly': 'macpro71-26B131'}))
        (r / 'build.json').write_text(json.dumps({'status': status, 'work': str(w) if work else None}))
        (r / 'inputs.json').write_text(json.dumps({'m27_runtime': {'sha256': runtime}}))
        return w / 'share'

    def test_a_committed_run_gives_its_share(self):
        share = self.make_run()
        build, got = SU.run_share(self.top, self.rid)
        self.assertEqual(got, share)
        self.make_run(work=False)            # no work recorded: the default store/tmp/RUN/share
        self.assertEqual(SU.run_share(self.top, self.rid)[1], share)

    def test_a_run_that_did_not_commit_is_refused(self):
        self.make_run(status='failed')
        with self.assertRaisesRegex(SU.Refused, 'not committed'):
            SU.run_share(self.top, self.rid)

    def test_a_run_without_a_kit_is_refused(self):
        share = self.make_run()
        (share / 'kit.json').unlink()
        with self.assertRaisesRegex(SU.Refused, 'no kit'):
            SU.run_share(self.top, self.rid)

    def test_the_pinned_runtime_is_the_rows_sealed_hash(self):
        self.make_run()
        build, _ = SU.run_share(self.top, self.rid)
        self.assertEqual(SU.pinned_runtime(self.top, build), A)
        self.assertEqual(SU.run_runtime(self.top, self.rid), A)
        self.make_run(runtime=B)             # a run from before the re-pin carries another payload
        self.assertNotEqual(SU.run_runtime(self.top, self.rid), SU.pinned_runtime(self.top, build))

    def test_an_unsealed_row_is_refused(self):
        row = self.top / 'pipeline' / 'inputs' / 'golden' / '26B131' / 'm27_runtime'
        row.write_text('# m27 runtime\n- store/artifacts/m27-runtime-x/payload\n')
        with self.assertRaisesRegex(SU.Refused, 'not sealed'):
            SU.pinned_runtime(self.top, {})

    def test_only_a_mounted_external_volume_that_is_not_hacktinvm_is_accepted(self):
        with tempfile.TemporaryDirectory() as m:
            ok = {'MountPoint': m, 'Internal': False, 'RemovableMediaOrExternalDevice': True, 'VolumeName': 'M27'}
            SU.check_drive(ok, m)
            for bad, why in ((dict(ok, Internal=True, RemovableMediaOrExternalDevice=False), 'internal'),
                             (dict(ok, VolumeName='HacktinVM'), 'HacktinVM'),
                             (dict(ok, MountPoint='/Volumes/Other'), 'not a mounted volume')):
                with self.assertRaisesRegex(SU.Refused, why):
                    SU.check_drive(bad, m)

    def test_a_drive_that_is_not_plugged_in_is_refused(self):
        with tempfile.TemporaryDirectory() as m:
            with self.assertRaisesRegex(SU.Refused, 'not a mounted volume'):
                SU.volume(Path(m) / 'M27')

    def test_the_record_keeps_the_drive_and_drops_what_write_kit_recomputes(self):
        old = {'assembly': 'macpro71-26B131', 'boot_rewritten': '2026-11-24T10:51:04', 'created': '2026-11-22T21:35:50',
               'kit_bytes': 1, 'hard_links': [], 'kit_json_sha256': 'x', 'schema': 3}
        rec = SU.new_record(old, self.rid, 'macpro71g-20261206b 8d49f8d', 'dev, unproven',
                            now=datetime.datetime(2026, 12, 6, 19, 20, 1))
        self.assertEqual(rec['boot_rewritten'], '2026-11-24T10:51:04')
        self.assertEqual(rec['created'], '2026-11-22T21:35:50')
        for k in ('kit_bytes', 'hard_links', 'kit_json_sha256', 'schema'):
            self.assertNotIn(k, rec)
        self.assertEqual(rec['kit_updated'], '2026-12-06T19:20:01')
        self.assertEqual(rec['kit_source'], self.rid + ', image macpro71g-20261206b 8d49f8d (dev, unproven)')

    def test_main_refuses_a_stale_runtime_before_writing(self):
        self.make_run(runtime=B)
        with tempfile.TemporaryDirectory() as m:
            Path(m, 'stick.json').write_text(json.dumps({'assembly': 'macpro71-26B131'}))
            Path(m, 'kit').mkdir()
            info = {'MountPoint': m, 'Internal': False, 'RemovableMediaOrExternalDevice': True, 'VolumeName': 'M27',
                    'ParentWholeDisk': 'disk99', 'DeviceIdentifier': 'disk99s3'}
            SU.volume, old_volume = (lambda mount: info), SU.volume
            err = io.StringIO()
            try:
                with contextlib.redirect_stderr(err), contextlib.redirect_stdout(io.StringIO()):
                    rc = SU.main([self.rid, '--mount', m], top=self.top)
            finally:
                SU.volume = old_volume
            self.assertEqual(rc, SU.REFUSED)
            self.assertIn('the row pins', err.getvalue())
            self.assertTrue(Path(m, 'kit').is_dir())     # nothing removed


class RuntimeStubs(unittest.TestCase):
    """The kit's m27_runtime copies must give an install launchd's and xpcproxy's x86_64 stubs."""

    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.top = Path(self.tmp.name)
        (self.top / 'store' / 'tmp').mkdir(parents=True)
        self.share = self.top / 'share'
        self.mom = SU.make_on_mac(TOP)
        self.addCleanup(setattr, SU, 'userspace_folder', SU.userspace_folder)

    def tearDown(self):
        self.tmp.cleanup()

    def copy(self, step, files, required=('sbin/launchd', 'usr/libexec/xpcproxy'), stubs=()):
        c = self.share / 'hooks' / step / 'inputs' / 'm27_runtime'
        (c / 'embed' / 'stubs').mkdir(parents=True)
        (c / 'embed' / 'manifest.json').write_text(json.dumps(
            {'required': list(required), 'files': [{'path': p, 'stub': 'stubs/%d' % i} for i, p in enumerate(files)]}))
        for i, p in enumerate(files):
            if p in stubs:
                (c / 'embed' / 'stubs' / str(i)).write_bytes(b'stub')
        return c

    def test_a_no_embed_payload_is_refused_before_anything_is_made(self):
        self.copy('03-macos27tool-runtime', [], required=())
        with self.assertRaises(SU.Refused) as e:
            SU.complete_runtimes(self.top, self.share, mom=self.mom)
        self.assertIn('--no-embed', str(e.exception))
        self.assertIn('embed mode', str(e.exception))

    def test_a_payload_without_launchd_in_required_is_refused(self):
        p = ['sbin/launchd', 'usr/libexec/xpcproxy']
        self.copy('03-macos27tool-runtime', p, required=('usr/libexec/xpcproxy',), stubs=p)
        with self.assertRaises(SU.Refused) as e:
            SU.complete_runtimes(self.top, self.share, mom=self.mom)
        self.assertIn('sbin/launchd is not in embed/manifest.json required', str(e.exception))

    def test_complete_copies_are_left_alone(self):
        p = ['sbin/launchd', 'usr/libexec/xpcproxy']
        self.copy('02-golden-gate-userspace', p, stubs=p)
        self.copy('03-macos27tool-runtime', p, stubs=p)
        calls = []
        self.mom.complete_runtime = lambda *a: calls.append(a)
        got = SU.complete_runtimes(self.top, self.share, mom=self.mom)
        self.assertEqual([s for _, s in got], ['complete', 'complete'])
        self.assertEqual(calls, [])

    def test_an_unfilled_copy_runs_make_on_macs_runtime_step_and_is_checked_after(self):
        p = ['sbin/launchd', 'usr/libexec/xpcproxy']
        c = self.copy('03-macos27tool-runtime', p)
        calls = []

        def fill(r, tool, archive, manifest, userspace, view):
            pay = archive / 'payload'
            calls.append((tool.name, pay.is_symlink(), manifest == pay / 'embed/manifest.json',
                          (archive / 'build').is_symlink(), (archive / 'tools').is_symlink()))
            for i in range(len(p)):
                (pay / 'embed' / 'stubs' / str(i)).write_bytes(b'stub')
            (pay / 'replace').mkdir()
            (pay / 'replace' / 'dyld').write_bytes(b'dyld')
        self.mom.complete_runtime = fill
        SU.userspace_folder = lambda top: Path('/nowhere/userspace')
        got = SU.complete_runtimes(self.top, self.share, mom=self.mom)
        self.assertEqual(got, [(c, 'completed')])
        self.assertEqual(calls, [('m27-runtime-on-mac', False, True, True, True)])   # a real payload copy
        self.assertEqual(self.mom.stub_problems(c), [])                                # stubs copied back
        self.assertEqual((c / 'replace' / 'dyld').read_bytes(), b'dyld')

    def test_a_copy_still_missing_its_stubs_after_completion_is_refused(self):
        self.copy('03-macos27tool-runtime', ['sbin/launchd', 'usr/libexec/xpcproxy'])
        self.mom.complete_runtime = lambda *a: None
        SU.userspace_folder = lambda top: Path('/nowhere/userspace')
        with self.assertRaises(SU.Refused) as e:
            SU.complete_runtimes(self.top, self.share, mom=self.mom)
        self.assertIn('still lacks PID 1 stubs', str(e.exception))

    def test_dry_run_makes_nothing(self):
        self.copy('03-macos27tool-runtime', ['sbin/launchd', 'usr/libexec/xpcproxy'])
        self.mom.complete_runtime = lambda *a: self.fail('dry run completed a copy')
        got = SU.complete_runtimes(self.top, self.share, dry=True, mom=self.mom)
        self.assertEqual([s for _, s in got], ['would complete'])


if __name__ == '__main__':
    unittest.main()
