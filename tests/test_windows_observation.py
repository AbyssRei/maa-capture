"""Offline only: replace the entire process boundary, including on Windows."""
import contextlib
import io
from pathlib import Path
import runpy
import subprocess
import unittest
from unittest.mock import patch

main = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'scripts/run-windows-observation.py'))['main']
confirm = '--confirm-dedicated-desktop'


@patch('subprocess.run')
class Launcher(unittest.TestCase):
    def test_refuses(self, run):
        for args in ([], ['dummy', 'focus'], ['dummy', 'soak', '--confirm'], ['dummy', 'bad', confirm],
                     ['dummy', 'desktop-on'], ['dummy', 'desktop-off', '--confirm'], ['dummy', 'desktop', confirm]):
            with self.assertRaises(SystemExit) as error, contextlib.redirect_stderr(io.StringIO()):
                main(args)
            self.assertEqual(error.exception.code, 2)
        run.assert_not_called()

    def test_modes(self, run):
        for mode in ('focus', 'soak', 'geometry', 'close', 'desktop-on', 'desktop-off'):
            for code in (0, 1, 77):
                run.return_value.returncode = code
                self.assertEqual(main(['dummy', mode, confirm]), code)
                for call in run.call_args_list:
                    if mode != 'focus':
                        self.assertEqual(call.args[0][1], '--' + mode)
                    self.assertEqual(call.kwargs['timeout'], 420)
                    self.assertEqual(call.args[0][-1], confirm)
                    self.assertEqual(call.args[0][0], Path('dummy').resolve() / 'Release/maa_capture_observation.exe')
                run.reset_mock()

    def test_focus_isolation(self, run):
        run.return_value.returncode = 0
        self.assertEqual(main(['dummy', 'focus', confirm]), 0)
        self.assertEqual([c.args[0][1] for c in run.call_args_list],
                         ['--gdi', '--framepool', '--print', '--screen', '--roi', '--auto', '--strict', '--minimized'])

    def test_failure_wins(self, run):
        run.side_effect = [subprocess.CompletedProcess([], c) for c in (77, 1)]
        self.assertEqual(main(['dummy', 'focus', confirm]), 1)
        self.assertEqual(run.call_count, 2)

    def test_timeout(self, run):
        run.side_effect = subprocess.TimeoutExpired('dummy', 420)
        for mode in ('focus', 'soak', 'geometry', 'close', 'desktop-on', 'desktop-off'):
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(main(['dummy', mode, confirm]), 124)
