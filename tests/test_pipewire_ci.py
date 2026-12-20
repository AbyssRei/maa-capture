"""Offline tests: no PipeWire daemon or installed bindings required."""
import contextlib
import io
import os
from pathlib import Path
import runpy
import tempfile
import unittest
from unittest.mock import patch
import xml.etree.ElementTree as ET

ci = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'scripts/pipewire-ci.py'))
MIB = ci['MIB']


class Checks(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.report = Path(tmp.name)
        self.xml = self.report / 'state.xml'
        self.names = sorted(ci['STATES'])

    def suite(self):
        suite = ET.Element('testsuite', tests=str(len(self.names)), failures='0', disabled='0', skipped='0')
        for name in self.names:
            ET.SubElement(suite, 'testcase', name=name, status='run')
        return suite

    def validate(self, suite):
        ET.ElementTree(suite).write(self.xml)
        ci['validate_junit'](self.xml, ci['STATES'])

    def test_valid(self):
        self.validate(self.suite())

    def test_ctest_totals(self):
        suite = self.suite()
        suite.set('errors', '0')
        self.validate(suite)
        for key in ('tests', 'failures', 'disabled', 'skipped'):
            suite = self.suite()
            del suite.attrib[key]
            with self.subTest(missing=key), self.assertRaises(ValueError):
                self.validate(suite)

    def test_missing_empty_malformed(self):
        with self.assertRaises(ValueError):
            ci['validate_junit'](self.xml, ci['STATES'])
        self.xml.write_text('<testsuite>')
        with self.assertRaises(ET.ParseError):
            ci['validate_junit'](self.xml, ci['STATES'])
        with self.assertRaises(ValueError):
            self.validate(ET.Element('testsuite', tests='0'))

    def test_extra_cases_including_nonpassing(self):
        for tag in ('skipped', 'failure', 'error', None):
            suite = self.suite()
            extra = ET.SubElement(suite, 'testcase', name='extra', status='run')
            if tag:
                ET.SubElement(extra, tag)
            suite.set('tests', str(len(suite)))
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                self.validate(suite)

    def test_skipped_failed_disabled_and_inconsistent(self):
        for tag in ('skipped', 'failure', 'error'):
            suite = self.suite()
            ET.SubElement(suite[0], tag)
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                self.validate(suite)
        for attr, value in [('disabled', '1'), ('tests', '0'), ('errors', '1'), ('failures', '1')]:
            suite = self.suite()
            suite.set(attr, value)
            with self.subTest(attr=attr), self.assertRaises(ValueError):
                self.validate(suite)
        suite = self.suite()
        suite[0].set('status', 'notrun')
        with self.assertRaises(ValueError):
            self.validate(suite)

    def test_duplicate_and_missing(self):
        suite = self.suite()
        suite[0].set('name', self.names[1])
        with self.assertRaises(ValueError):
            self.validate(suite)
        suite.remove(suite[0])
        with self.assertRaises(ValueError):
            self.validate(suite)

    def test_independent_inventory(self):
        actual = ci['executor_names']()
        self.assertEqual(len(actual), 68)
        ci['require_exact'](actual, ci['SCENARIOS'])
        for bad in (actual[:-1], actual[:-1] + actual[:1], actual + ['extra']):
            with self.assertRaises(ValueError):
                ci['require_exact'](bad, ci['SCENARIOS'])

    def test_policy_inventory(self):
        actual = ci['executor_names']('--list-policy')
        self.assertEqual(len(actual), 34)
        self.assertTrue(ci['POLICY'].isdisjoint(ci['SCENARIOS'] | ci['LIFECYCLE']))
        ci['require_exact'](actual, ci['POLICY'])

    def test_lifecycle_inventory(self):
        actual = ci['executor_names']('--list-lifecycle')
        self.assertEqual(len(actual), 4)
        self.assertTrue(ci['LIFECYCLE'].isdisjoint(ci['SCENARIOS']))
        ci['require_exact'](actual, ci['LIFECYCLE'])

    def test_head_tail_and_limits(self):
        for read in (ci['bounded_log'], ci['bounded_stream']):
            for size in (0, 64, 65536, 65537, 3 * MIB):
                data = b'a' * (size // 2) + b'b' * (size - size // 2)
                result = read(io.BytesIO(data), 65536)
                if size <= 65536:
                    self.assertEqual(result, data)
                else:
                    self.assertEqual(len(result), 65536)
                    self.assertIn(f'original={size} bytes'.encode(), result)
                    self.assertTrue(result.startswith(b'aaa') and result.endswith(b'bbb'))

    @unittest.skipUnless(os.name == 'posix', 'Linux runner uses private /tmp sessions')
    def test_failure_budget_and_allowlist(self):
        with tempfile.TemporaryDirectory(prefix='pwt-', dir='/tmp') as root:
            (self.report / 'runtime.txt').write_text(root)
            scenario = Path(root) / 'normal'
            scenario.mkdir()
            for name in ('producer.log', 'graph.json', 'unexpected'):
                (scenario / name).write_bytes(b'x' * (2 * MIB))
            (scenario / 'dump.log').symlink_to(scenario / 'unexpected')
            (self.report / 'secret').write_text('not for upload')
            for name in ('state.xml', 'protocol.xml', 'build.log', 'protocol.log', 'configure.log'):
                with (self.report / name).open('wb') as stream:
                    stream.truncate(6 * MIB)
            with contextlib.redirect_stdout(io.StringIO()):
                ci['collect'](self.report, 'normal')
            dest = self.report / 'upload'
            self.assertEqual((dest / 'producer.log').stat().st_size, MIB)
            self.assertEqual((dest / 'graph.json.truncated.txt').stat().st_size, MIB // 2)
            self.assertEqual(self.xml.stat().st_size, 6 * MIB)
            self.assertEqual((dest / 'state.xml.truncated.txt').stat().st_size, 4 * MIB)
            self.assertEqual(sum(p.stat().st_size for p in dest.iterdir()), 16 * MIB)
            for name in ('secret', 'dump.log', 'unexpected', 'runtime.txt'):
                self.assertFalse((dest / name).exists())

    def test_bad_controls_preserve_independent_diagnostics(self):
        faults = ['oversize', 'encoding']
        if os.name == 'posix':
            faults.append('symlink')
        for name in ('passed.txt', 'current.txt', 'runtime.txt'):
            for fault in faults:
                with self.subTest(name=name, fault=fault):
                    report = self.report / f'{name}-{fault}'
                    report.mkdir()
                    if name != 'current.txt':
                        (report / 'current.txt').write_text('normal')
                    control = report / name
                    if fault == 'symlink':
                        control.symlink_to(report / 'build.log')
                    else:
                        control.write_bytes(b'x' * 65537 if fault == 'oversize' else b'\xff')
                    for log in ('build.log', 'state.xml', 'protocol.log'):
                        (report / log).write_text(log)
                    with self.assertRaises(ValueError):
                        ci['lines'](control)
                    output = io.StringIO()
                    with patch.dict(os.environ, MWS_PW_FAILED='true'), contextlib.redirect_stdout(output):
                        ci['summarize'](report)
                    self.assertIn(name, output.getvalue())
                    if name == 'passed.txt':
                        self.assertIn('completion count unavailable', output.getvalue())
                        self.assertNotIn('First incomplete scenario', output.getvalue())
                    for log in ('build.log', 'state.xml', 'protocol.log'):
                        self.assertEqual((report / 'upload' / log).read_text(), log)
                    if fault == 'symlink':
                        self.assertFalse((report / 'upload' / name).exists())

    def test_damaged_completion_lists_never_select_a_scenario(self):
        for group, scenario in [('lifecycle', 'lifecycle-grant'), ('policy', 'cache-first')]:
            with self.subTest(group=group):
                report = self.report / group
                report.mkdir()
                (report / 'current.txt').write_text(scenario)
                (report / f'{group}.txt').write_bytes(b'\xff')
                output = io.StringIO()
                with patch.dict(os.environ, MWS_PW_FAILED='true'), contextlib.redirect_stdout(output), \
                        patch.dict(ci['summarize'].__globals__, collect=lambda _, name: self.assertIsNone(name)):
                    ci['summarize'](report)
                self.assertIn('completion count unavailable', output.getvalue())
                self.assertNotIn('First incomplete scenario', output.getvalue())

    def test_completion_list_semantics(self):
        for file, current, valid, foreign in (
                ('passed', 'normal', 'fresh', 'cache-first'),
                ('policy', 'cache-first', 'cache-cycle', 'normal'),
                ('lifecycle', 'lifecycle', 'lifecycle-grant', 'cache-cycle')):
            (self.report / 'current.txt').write_text(current)
            for names, expected in (([], current), ([valid], current), ([current], None),
                                    ([valid, valid], None), (['unknown-case'], None), ([foreign], None)):
                with self.subTest(file=file, names=names):
                    (self.report / f'{file}.txt').write_text(''.join(n + '\n' for n in names))
                    selected = []
                    with patch.dict(os.environ, MWS_PW_FAILED='true'), contextlib.redirect_stdout(io.StringIO()), \
                            patch.dict(ci['summarize'].__globals__, collect=lambda _, name: selected.append(name)):
                        ci['summarize'](self.report)
                    self.assertEqual(selected, [expected])

    def test_invalid_runtime_directory(self):
        (self.report / 'runtime.txt').write_text('/tmp/other-run')
        self.assertNotIn('producer.log', {p.name for p, _ in ci['diagnostic_files'](self.report, 'normal')})

    def test_success_no_artifacts(self):
        with patch.dict(os.environ, MWS_PW_FAILED='false'), contextlib.redirect_stdout(io.StringIO()):
            ci['summarize'](self.report)
        self.assertFalse((self.report / 'upload').exists())


if __name__ == '__main__':
    unittest.main()
