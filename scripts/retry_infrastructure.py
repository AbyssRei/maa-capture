"""Retry only unassigned hosted macOS jobs of the latest main push."""
import json
import os
import re
import subprocess
import time

BACKOFF = {1: 60, 2: 180}  # Keyed by GitHub run_attempt, including manual attempts.
MAX_ATTEMPTS = max(BACKOFF) + 1
BUDGET_SECONDS = 80 * 60
MAC_JOBS = {
    'build (macos-latest, macos-arm64, build/libmaa-capture.dylib)',
    'source-rebuild (macos-latest)',
    'final-wheel (macos-latest, 3.12)',
    'final-wheel (macos-latest, 3.x)',
}
NOT_ACQUIRED = 'The job was not acquired by Runner of type hosted even after multiple attempts'


def report(message):
    print(message, flush=True)
    if os.getenv('GITHUB_STEP_SUMMARY'):
        with open(os.environ['GITHUB_STEP_SUMMARY'], 'a', encoding='utf-8') as summary:
            print(f'- {message}', file=summary)


def eligible_jobs(api, run_id, attempt):
    page = api(f'actions/runs/{run_id}/attempts/{attempt}/jobs?per_page=100')
    jobs = page['jobs']
    # Never make a run-wide POST with a partial view of the failures.
    if page['total_count'] != len(jobs):
        return []
    affected = []
    for job in jobs:
        if job.get('status') != 'completed':
            return []
        if job.get('conclusion') in ('success', 'skipped'):
            continue
        if not (job.get('conclusion') == 'cancelled' and job.get('name') in MAC_JOBS
                and job.get('labels') == ['macos-latest'] and job.get('runner_name') == ''
                and job.get('runner_id') == 0 and job.get('steps') == []):
            return []
        annotations = api(f"check-runs/{int(job['id'])}/annotations?per_page=100")
        failures = [a.get('message') for a in annotations if a.get('annotation_level') == 'failure']
        if failures != [NOT_ACQUIRED] or len(annotations) >= 100:
            return []
        affected.append(job['name'])
    return affected


def current_failure(api, run, repository, attempt):
    if not (run['run_attempt'] == attempt and run['status'] == 'completed'
            and run['conclusion'] == 'failure' and run['event'] == 'push'
            and run['path'] == '.github/workflows/build.yml' and run['head_branch'] == 'main'
            and (run.get('head_repository') or {}).get('full_name') == repository):
        return False
    latest = api('actions/workflows/build.yml/runs?branch=main&event=push&per_page=1')['workflow_runs']
    if not latest or latest[0]['id'] != run['id'] or api('branches/main')['commit']['sha'] != run['head_sha']:
        return False
    # Read the mutable attempt last: a manual rerun may start during either lookup.
    # GitHub offers no atomic compare-and-rerun across this GET and the POST.
    current = api(f"actions/runs/{run['id']}")
    return (current['run_attempt'] == attempt and current['status'] == 'completed'
            and current['conclusion'] == 'failure' and current['head_sha'] == run['head_sha'])


API_ERRORS = (OSError, subprocess.SubprocessError, ValueError, KeyError, TypeError)


class BudgetExhausted(TimeoutError):
    """The controller stopped before starting a new API request."""


def request_rerun(api, path, attempt):
    try:
        api(f'{path}/rerun-failed-jobs', post=True)
    except BudgetExhausted:
        report('Stopped: controller time budget exhausted before POST; no additional retry requested.')
        raise
    except API_ERRORS as error:
        # gh --include emits the HTTP status line on stdout. Never copy response
        # bodies, command arguments or stderr into the workflow summary.
        output = getattr(error, 'stdout', None) or b''
        status = re.match(rb'HTTP/\S+ (4\d\d)\b', output)
        if status:
            code = int(status[1])
            reason = 'conflict' if code == 409 else 'rejected'
            report(f'POST {reason} (HTTP {code}) for attempt {attempt}; not resending.')
        else:
            try:
                observed = api(path)
                detail = f"observed attempt {observed['run_attempt']} ({observed['status']})"
            except BudgetExhausted:
                detail = 'time budget exhausted; read-only status check skipped'
            except API_ERRORS:
                detail = 'read-only status check failed'
            report(f'POST outcome unknown for attempt {attempt}; {detail}. Not resending; inspect the source run.')
        raise


def wait_for_attempt(api, path, attempt, sleep, deadline):
    # GitHub can report the previous attempt number while the new run queues.
    for _ in range(160):
        try:
            run = api(path)
            if run['run_attempt'] > attempt:
                report('Stopped: a newer attempt has taken over.')
                return None
            if run['run_attempt'] == attempt and run['status'] == 'completed':
                report(f"Attempt {attempt}/{MAX_ATTEMPTS} concluded: {run['conclusion']}.")
                return run
        except BudgetExhausted:
            break
        except API_ERRORS:
            report(f'Polling failed for attempt {attempt}; inspect the source run. No additional retry requested.')
            raise
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            break
        sleep(min(30, remaining))
    report(f'Polling timed out for attempt {attempt}; inspect the source run. No additional retry requested.')
    raise TimeoutError('Source run has not finished')


def control(transport, repository, run_id, attempt, sleep=time.sleep):
    path = f'actions/runs/{run_id}'
    # Keep time to report a timeout before the workflow hard limit, across both retries.
    deadline = time.monotonic() + BUDGET_SECONDS

    def api(endpoint, *, post=False):
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            raise BudgetExhausted('Controller time budget exhausted')
        return transport(endpoint, post=post, timeout=min(60, remaining))

    try:
        run = api(path)
        sha = run['head_sha']
    except API_ERRORS:
        report(f'Query failed for source run {run_id}; no retry requested.')
        raise
    report(f'Source run {run_id}, commit `{sha}`, event attempt {attempt}.')
    while attempt in BACKOFF:
        try:
            if not current_failure(api, run, repository, attempt):
                report('Stopped: source run is no longer an eligible main failure.')
                return
            affected = eligible_jobs(api, run_id, attempt)
            if not affected:
                report('Stopped: no exclusive, confirmed macOS runner acquisition failure.')
                return
            delay = BACKOFF[attempt]
            if time.monotonic() + delay >= deadline:
                raise TimeoutError('Insufficient time for another attempt')
            report(f"Hosted runner not acquired: {', '.join(affected)}. Waiting {delay}s before attempt {attempt + 1}/{MAX_ATTEMPTS}.")
            sleep(delay)
            if not current_failure(api, run, repository, attempt):
                report('Stopped: branch, run or attempt changed during backoff.')
                return
        except API_ERRORS:
            report(f'Query failed or time budget exhausted for attempt {attempt}; no additional retry requested.')
            raise
        attempt += 1
        request_rerun(api, path, attempt)
        report(f'Requested attempt {attempt}/{MAX_ATTEMPTS}.')
        run = wait_for_attempt(api, path, attempt, sleep, deadline)
        if not run or run['conclusion'] != 'failure':
            return
    report('Stopped: run attempt limit reached. Inspect the source workflow.')


if __name__ == '__main__':
    repository = os.environ['GITHUB_REPOSITORY']

    def github(path, *, post, timeout):
        command = ['gh', 'api', f'repos/{repository}/{path}']
        if post:
            subprocess.run([*command, '--method', 'POST', '--include'], stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, check=True, timeout=timeout)
        else:
            return json.loads(subprocess.check_output(command, timeout=timeout))

    control(github, repository, int(os.environ['SOURCE_RUN_ID']), int(os.environ['SOURCE_ATTEMPT']))
