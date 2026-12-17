"""Offline workflow-controller regressions. No GitHub tokens or network required."""
from pathlib import Path
import subprocess
import sys
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
import retry_infrastructure as retry


# Reduced from runs 49302811989 and 50034873649; do not derive from controller constants.
BUILD = 'build (macos-latest, macos-arm64, build/libmaa-capture.dylib)'
SOURCE = 'source-rebuild (macos-latest)'
WHEEL = 'final-wheel (macos-latest, 3.x)'
MINIMUM = 'final-wheel (macos-latest, 3.12)'
FAILURE = 'The job was not acquired by Runner of type hosted even after multiple attempts'


class GitHub:
    def __init__(self):
        self.run = dict(id=42, path='.github/workflows/build.yml', event='push', head_branch='main',
                        head_repository={'full_name': 'owner/repo'}, head_sha='a'*40,
                        run_attempt=1, status='completed', conclusion='failure')
        self.head = self.run['head_sha']
        self.latest = 42
        self.jobs = [self.cancelled(BUILD), dict(status='completed', conclusion='skipped', name='release')]
        self.annotations = [dict(annotation_level='failure', message=FAILURE)]
        self.posts = []
        self.waits = []
        self.after_post = lambda: self.finish('success')

    def cancelled(self, name, job_id=101):
        return dict(id=job_id, name=name, labels=['macos-latest'], runner_name='', runner_id=0,
                    steps=[], status='completed', conclusion='cancelled')

    def finish(self, conclusion):
        self.run.update(run_attempt=self.run['run_attempt'] + 1, conclusion=conclusion)

    def __call__(self, path, *, post=False, timeout=60):
        if post:
            self.posts.append(path)
            self.after_post()
        elif path == 'actions/runs/42':
            return self.run.copy()
        elif path == f"actions/runs/42/attempts/{self.run['run_attempt']}/jobs?per_page=100":
            return dict(total_count=len(self.jobs), jobs=self.jobs)
        elif path in ('check-runs/101/annotations?per_page=100', 'check-runs/102/annotations?per_page=100'):
            return self.annotations
        elif path == 'branches/main':
            return {'commit': {'sha': self.head}}
        elif path == 'actions/workflows/build.yml/runs?branch=main&event=push&per_page=1':
            return {'workflow_runs': [{'id': self.latest}]}
        else:
            raise AssertionError(path)


class WorkflowTests(unittest.TestCase):
    workflow = (Path(__file__).resolve().parents[1] / '.github/workflows/retry-infrastructure.yml').read_text(encoding='utf-8')

    def test_attempt_gate_matches_backoff(self):
        self.assertEqual(list(retry.BACKOFF), list(range(1, retry.MAX_ATTEMPTS)))
        self.assertIn(f'github.event.workflow_run.run_attempt < {retry.MAX_ATTEMPTS}\n', self.workflow)

    def test_checkout_failure_has_own_summary(self):
        self.assertIn("failure() && steps.checkout.outcome == 'failure'", self.workflow)
        self.assertIn('>> "$GITHUB_STEP_SUMMARY"', self.workflow)

    def test_checkout_and_controller_leave_cleanup_margin(self):
        self.assertIn('    timeout-minutes: 90\n', self.workflow)
        self.assertIn('        timeout-minutes: 5\n', self.workflow.split('uses: actions/checkout@')[1].split('with:')[0])
        self.assertEqual(retry.BUDGET_SECONDS, 80 * 60)


class RetryTests(unittest.TestCase):
    def execute(self, api, sleep=None, attempt=1):
        self.summary = []
        with patch.object(retry, 'report', self.summary.append):
            retry.control(api, 'owner/repo', 42, attempt, sleep or api.waits.append)

    def test_runner_not_acquired(self):
        for name in (BUILD, SOURCE, MINIMUM, WHEEL):
            with self.subTest(name=name):
                api = GitHub()
                api.jobs[0]['name'] = name
                self.execute(api)
                self.assertEqual(api.posts, ['actions/runs/42/rerun-failed-jobs'])
                self.assertEqual(api.waits, [60])

    def test_two_unassigned_wheels_one_request(self):
        api = GitHub()
        api.jobs = [api.cancelled(WHEEL), api.cancelled(MINIMUM, 102)]
        api.run['run_attempt'] = 2
        self.execute(api, attempt=2)
        self.assertEqual(api.posts, ['actions/runs/42/rerun-failed-jobs'])
        self.assertEqual(api.waits, [180])

    def test_reject_unrelated_events_and_prior_attempts(self):
        for change in [dict(event='pull_request'), dict(event='workflow_dispatch'), dict(head_branch='v4.0.0'),
                       dict(path='.github/workflows/other.yml'), dict(head_repository={'full_name': 'fork/repo'}),
                       dict(conclusion='cancelled'), dict(conclusion='success'), dict(status='queued'),
                       dict(run_attempt=2), dict(head_sha='b'*40)]:
            with self.subTest(change=change):
                api = GitHub()
                api.run.update(change)
                self.execute(api)
                self.assertFalse(api.posts)

    def test_no_retry_for_executed_unrecognized_or_mixed_failures(self):
        for change in [dict(conclusion='failure', steps=[{}]*31), dict(steps=[{}]), dict(steps=None),
                       dict(runner_name='host'), dict(runner_id=123), dict(labels=['ubuntu-latest']),
                       dict(name='release'), dict(conclusion='timed_out'), dict(conclusion='action_required')]:
            with self.subTest(change=change):
                api = GitHub()
                api.jobs.append(dict(api.cancelled(SOURCE, 102), **change))
                self.execute(api)
                self.assertFalse(api.posts)

    def test_annotations_must_explicitly_identify_runner_failure(self):
        for messages in ([], [dict(annotation_level='notice', message=FAILURE)],
                         [dict(annotation_level='failure', message='Cancelled by user')]):
            api = GitHub()
            api.annotations = messages
            self.execute(api)
            self.assertFalse(api.posts)

    def test_revalidate_after_delay(self):
        for change in (lambda a: setattr(a, 'head', 'b'*40), lambda a: setattr(a, 'latest', 43),
                       lambda a: a.run.update(status='queued'), lambda a: a.finish('failure')):
            api = GitHub()
            self.execute(api, sleep=lambda _: change(api))
            self.assertFalse(api.posts)

    def test_manual_retry_during_final_branch_lookup(self):
        for status in ('queued', 'completed'):
            with self.subTest(status=status):
                api = GitHub()
                api.run['run_attempt'] = 2
                def race(path, **kwargs):
                    result = api(path, **kwargs)
                    if path == 'branches/main' and api.waits:
                        if status == 'queued':
                            api.run.update(status='queued', conclusion=None)
                        else:
                            api.finish('failure')
                    return result
                self.execute(race, sleep=api.waits.append, attempt=2)
                self.assertEqual(api.waits, [180])
                self.assertFalse(api.posts)
                self.assertIn('Stopped:', self.summary[-1])

    def test_incomplete_or_ambiguous_evidence_never_posts(self):
        api = GitHub()
        def incomplete(path, **kwargs):
            result = api(path, **kwargs)
            if '/jobs?' in path:
                result['total_count'] += 1
            return result
        self.execute(incomplete, sleep=api.waits.append)
        api.annotations.append(dict(annotation_level='failure', message='Another failure'))
        self.execute(api)
        self.assertFalse(api.posts)

    def test_ambiguous_post_error_is_not_retried(self):
        api = GitHub()
        def lost_response():
            raise TimeoutError('no response')
        api.after_post = lost_response
        with self.assertRaises(TimeoutError):
            self.execute(api)
        self.assertEqual(len(api.posts), 1)

        self.assertIn('POST outcome unknown', self.summary[-1])

    def test_lost_response_after_acceptance_only_observes_new_attempt(self):
        api = GitHub()
        def accepted():
            api.finish('failure')
            raise subprocess.TimeoutExpired('gh', 60)
        api.after_post = accepted
        with self.assertRaises(subprocess.TimeoutExpired):
            self.execute(api)
        self.assertEqual(len(api.posts), 1)
        self.assertIn('POST outcome unknown', self.summary[-1])
        self.assertIn('observed attempt 2', self.summary[-1])

    def test_http_conflict_and_rejection_do_not_resubmit(self):
        for status, expected in [(409, 'conflict'), (403, 'rejected'), (422, 'rejected')]:
            with self.subTest(status=status):
                api = GitHub()
                def reject():
                    output = f'HTTP/2.0 {status} Error\r\n\r\nprivate response'.encode()
                    raise subprocess.CalledProcessError(1, 'gh', output=output)
                api.after_post = reject
                with self.assertRaises(subprocess.CalledProcessError):
                    self.execute(api)
                self.assertEqual(len(api.posts), 1)
                self.assertIn(f'POST {expected} (HTTP {status})', self.summary[-1])
                self.assertNotIn('private response', self.summary[-1])

    def test_unknown_post_and_failed_readback_preserve_original_error(self):
        api = GitHub()
        error = subprocess.CalledProcessError(1, 'gh', output=b'HTTP/2.0 502 Bad Gateway')
        def broken(path, **kwargs):
            if api.posts:
                raise TimeoutError('readback failed')
            if kwargs.get('post'):
                api.posts.append(path)
                raise error
            return api(path, **kwargs)
        with self.assertRaises(subprocess.CalledProcessError) as result:
            self.execute(broken, sleep=api.waits.append)
        self.assertIs(result.exception, error)
        self.assertEqual(len(api.posts), 1)
        self.assertIn('read-only status check failed', self.summary[-1])

    def test_query_failure_before_and_after_post(self):
        for after_post in (False, True):
            with self.subTest(after_post=after_post):
                api = GitHub()
                def broken(path, **kwargs):
                    if bool(api.posts) == after_post:
                        raise subprocess.CalledProcessError(1, 'gh')
                    return api(path, **kwargs)
                with self.assertRaises(subprocess.CalledProcessError):
                    self.execute(broken, sleep=api.waits.append)
                self.assertEqual(len(api.posts), int(after_post))
                self.assertIn('Polling failed' if after_post else 'Query failed', self.summary[-1])

    def test_controller_deadline_blocks_post_after_slow_lookup(self):
        api = GitHub()
        now = 0
        def final_lookup(path, **kwargs):
            nonlocal now
            result = api(path, **kwargs)
            if path == 'actions/runs/42' and api.waits:
                now = retry.BUDGET_SECONDS
            return result
        with patch.object(retry.time, 'monotonic', lambda: now):
            with self.assertRaises(TimeoutError):
                self.execute(final_lookup, sleep=api.waits.append)
        self.assertFalse(api.posts)
        self.assertIn('time budget exhausted before POST', self.summary[-1])

    def test_insufficient_budget_does_not_shorten_backoff(self):
        api = GitHub()
        now = 0
        def slow_annotation(path, **kwargs):
            nonlocal now
            if path.startswith('check-runs/'):
                now = retry.BUDGET_SECONDS - 59
            return api(path, **kwargs)
        with patch.object(retry.time, 'monotonic', lambda: now):
            with self.assertRaises(TimeoutError):
                self.execute(slow_annotation, sleep=api.waits.append)
        self.assertFalse(api.posts)
        self.assertFalse(api.waits)
        self.assertIn('time budget exhausted', self.summary[-1])

    def test_slow_queries_share_budget_across_attempts(self):
        api = GitHub()
        api.after_post = lambda: api.finish('failure')
        now = 0
        timeouts = []
        def slow(path, *, timeout=60, **kwargs):
            nonlocal now
            result = api(path, **kwargs)
            if api.posts and not kwargs.get('post'):
                if not timeouts:
                    now = retry.BUDGET_SECONDS - 56
                else:
                    now += min(timeout, 55)
                timeouts.append(timeout)
            return result
        with patch.object(retry.time, 'monotonic', lambda: now):
            with self.assertRaises(TimeoutError):
                self.execute(slow, sleep=api.waits.append)
        self.assertEqual(timeouts, [60, 56, 1])
        self.assertEqual(now, retry.BUDGET_SECONDS)
        self.assertEqual(len(api.posts), 1)
        self.assertIn('time budget exhausted', self.summary[-1])

    def test_poll_sleep_limited_to_remaining_time(self):
        api = GitHub()
        now = 0
        def pending():
            nonlocal now
            now = retry.BUDGET_SECONDS - 4
        def advance(seconds):
            nonlocal now
            api.waits.append(seconds)
            now += seconds
        api.after_post = pending
        with patch.object(retry.time, 'monotonic', lambda: now):
            with self.assertRaises(TimeoutError):
                self.execute(api, sleep=advance)
        self.assertEqual(api.waits, [60, 4])
        self.assertIn('Polling timed out', self.summary[-1])

    def test_post_timeout_at_deadline_skips_readback(self):
        api = GitHub()
        now = 0
        calls = []
        def near_limit(path, *, timeout=60, **kwargs):
            nonlocal now
            if api.waits and path == 'branches/main':
                now = retry.BUDGET_SECONDS - 8
            if kwargs.get('post'):
                calls.append(('post', timeout))
                now = retry.BUDGET_SECONDS
                raise subprocess.TimeoutExpired('gh', timeout)
            if calls:
                calls.append(('get', timeout))
            return api(path, **kwargs)
        with patch.object(retry.time, 'monotonic', lambda: now):
            with self.assertRaises(subprocess.TimeoutExpired):
                self.execute(near_limit, sleep=api.waits.append)
        self.assertEqual(calls, [('post', 8)])
        self.assertIn('POST outcome unknown', self.summary[-1])
        self.assertIn('budget exhausted', self.summary[-1])

    def test_poll_timeout_reports_terminal_state(self):
        api = GitHub()
        api.after_post = lambda: None
        with self.assertRaises(TimeoutError):
            self.execute(api)
        self.assertEqual(len(api.posts), 1)
        self.assertIn('Polling timed out', self.summary[-1])

    def test_do_not_repeat_post_while_waiting_for_attempt_number(self):
        api = GitHub()
        api.after_post = lambda: None
        def wait(seconds):
            api.waits.append(seconds)
            if seconds == 30:
                api.finish('success')
        self.execute(api, sleep=wait)
        self.assertEqual(api.waits, [60, 30])
        self.assertEqual(len(api.posts), 1)

    def test_retry_budget_is_per_run(self):
        api = GitHub()
        api.after_post = lambda: api.finish('failure')
        self.execute(api)
        self.assertEqual(api.waits, [60, 180])
        self.assertEqual(len(api.posts), 2)
        self.execute(api, attempt=3)
        self.assertEqual(len(api.posts), 2)

    def test_wait_for_new_attempt_then_stop_on_test_failure(self):
        api = GitHub()
        api.after_post = lambda: api.run.update(status='queued', conclusion=None)
        def wait(seconds):
            api.waits.append(seconds)
            if seconds == 30:
                api.finish('failure')
                api.run.update(status='completed')
                api.jobs[0].update(conclusion='failure', steps=[{}]*31)
        self.execute(api, sleep=wait)
        self.assertEqual(api.waits, [60, 30])
        self.assertEqual(len(api.posts), 1)


if __name__ == '__main__':
    unittest.main()
