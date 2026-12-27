"""Offline tests for the synthetic headless portal smoke entry (no services)."""
from pathlib import Path
import runpy
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
smoke = runpy.run_path(str(ROOT / 'tests/portal/headless_smoke.py'))


class PortalSmokeHelpers(unittest.TestCase):
    def test_parse_portal_start_requires_single_stream(self):
        node, serial = smoke['parse_portal_start'](
            {'streams': [(7, {'size': (64, 48), 'pipewire-serial': 99})]})
        self.assertEqual((node, serial), (7, 99))
        self.assertEqual(smoke['parse_portal_start']({'streams': [(7, {})]}), (7, 0))
        for bad in ({}, {'streams': []}, {'streams': [(7, {})] * 2},
                    {'streams': [(0, {})]}, {'streams': [(7,)]}):
            with self.subTest(bad=bad), self.assertRaises(AssertionError):
                smoke['parse_portal_start'](bad)

    def test_bgr_pattern_and_sequence(self):
        width, height = 3, 2
        pixels = bytearray()
        for index in range(width * height):
            pixels.extend((5, 5 ^ 0x5A, index % 251))
        self.assertEqual(smoke['verify_bgr_pattern'](bytes(pixels), width, height), 5)
        bad = bytearray(pixels)
        bad[1] ^= 1
        with self.assertRaises(AssertionError):
            smoke['verify_bgr_pattern'](bytes(bad), width, height)
        with self.assertRaises(AssertionError):
            smoke['verify_bgr_pattern'](b'', width, height)
        zero = bytes([0]) * (width * height * 3)
        with self.assertRaises(AssertionError):
            smoke['verify_bgr_pattern'](zero, width, height)

    def test_restricted_portal_failure_contract(self):
        class Error:
            code = 11
            stage = 3
            message = 'No new PipeWire frame'
        self.assertEqual(smoke['require_fail_closed'](False, Error()), (11, 3))
        with self.assertRaises(AssertionError):
            smoke['require_fail_closed'](True, Error())
        for change in ({'code': 7}, {'stage': 4}):
            bad = type('Error', (), dict(vars(Error), **change))()
            with self.subTest(change=change), self.assertRaises(AssertionError):
                smoke['require_fail_closed'](False, bad)

    def test_portal_configuration_selects_scripted_backend(self):
        with tempfile.TemporaryDirectory() as tmp:
            smoke['write_portal_files'](tmp)
            portal = (Path(tmp) / 'smoke.portal').read_text(encoding='utf-8')
            self.assertIn('DBusName=org.freedesktop.impl.portal.Smoke', portal)
            self.assertIn('Interfaces=org.freedesktop.impl.portal.ScreenCast;', portal)
            self.assertIn('UseIn=smoke;', portal)
            config = (Path(tmp) / 'portals.conf').read_text(encoding='utf-8')
            self.assertIn('org.freedesktop.impl.portal.ScreenCast=smoke', config)

    def test_missing_environment_is_exit_77(self):
        self.assertEqual(smoke['blocked']('missing'), 77)
        self.assertTrue(issubclass(smoke['EnvironmentBlocked'], RuntimeError))

    def test_workflow_wires_headless_smoke(self):
        workflow = (ROOT / '.github/workflows/build.yml').read_text(encoding='utf-8')
        start = workflow.index('  portal-headless-smoke:\n')
        job = workflow[start:]
        # The next two-space top-level job header closes this block.
        for marker in ('\n  python-binding:\n',):
            job = job.split(marker, 1)[0]
        self.assertIn('runs-on: ubuntu-26.04', job)
        self.assertIn('shell: bash', job)
        self.assertIn('xdg-desktop-portal', job)
        self.assertIn('python3-dbus', job)
        self.assertIn('python3-gi', job)
        self.assertIn('tests/portal/headless_smoke.py', job)
        self.assertIn('dbus-run-session --', job)
        self.assertIn('test_portal_smoke.py', workflow)
        self.assertIn('portal-headless-smoke]', workflow.split('needs:', 1)[1])


if __name__ == '__main__':
    unittest.main()
