import runpy
import unittest
from pathlib import Path

classify = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'scripts/classify-framepool-close.py'))['classify']


def trial(cache, early=1, backend=1, observer=1):
    return (f'cache={cache} destroyed=1 Closed_before_poll={early} backend_Closed={backend} '
            f'observer_Closed={observer} wait_ms=500 pending=0/9 ordinary=0/5 raw=0/9 retained_pixels=1\n')


class ClosedLog(unittest.TestCase):
    def test_success_requires_both(self):
        self.assertEqual(classify(0, trial(0) + trial(1)), 'verified')
        self.assertEqual(classify(0, trial(1)), 'incomplete_log')
        self.assertEqual(classify(0, trial(0) * 2), 'inconsistent_log')

    def test_strict_unmet(self):
        lines = trial(0, 0, 0, 0) + trial(1, 0, 1, 1)
        self.assertEqual(classify(10, lines), 'strict_unmet cache_0=not_triggered cache_1=partial_or_late')
        self.assertEqual(classify(0, lines), 'inconsistent_log')

    def test_second_failure_not_masked_by_first_ten(self):
        first = trial(0, 0, 0, 0)
        self.assertEqual(classify(10, first + trial(1, 0, 0, 1)), 'backend_missed_event')
        self.assertEqual(classify(10, first + trial(1).replace('raw=0/9', 'raw=1/0')), 'rejection_failure')
        self.assertEqual(classify(10, first), 'incomplete_log')

    def test_contradiction_precedes_missing_observer(self):
        for observer in (0, 1):
            impossible = trial(1, 1, 0, observer)
            self.assertEqual(classify(10, trial(0) + impossible), 'inconsistent_log')
            self.assertEqual(classify(8, impossible), 'inconsistent_log')
        self.assertEqual(classify(10, trial(0, 0, 0, 1) + trial(1, 1, 0, 1)), 'inconsistent_log')

    def test_exit_codes(self):
        self.assertEqual(classify(77, ''), 'environment_blocked')
        self.assertEqual(classify(6, trial(0).replace('pending=0/9', 'pending=1/0')), 'rejection_failure')
        self.assertEqual(classify(7, ''), 'rejection_failure')
        self.assertEqual(classify(8, ''), 'backend_missed_event')
        self.assertEqual(classify(9, ''), 'failure')
