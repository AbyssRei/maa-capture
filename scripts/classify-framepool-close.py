"""Classify a saved --require-closed trial log, never start the desktop probe."""
import argparse
from pathlib import Path
import re


TRIAL = re.compile(
    r'^cache=([01]) destroyed=([01]) Closed_before_poll=([01]) backend_Closed=([01]) '
    r'observer_Closed=([01]) wait_ms=\d+ pending=([01])/(\d+) ordinary=([01])/(\d+) '
    r'raw=([01])/(\d+) retained_pixels=([01])$'
)


def classify(code, text):
    # The probe executable keeps the first non-skip error. A later cache
    # trial can therefore fail even if the aggregate exit code is 10.
    if code == 77:
        return 'environment_blocked'
    if code in (6, 7):
        return 'rejection_failure'
    if code not in (0, 8, 10):
        return 'failure'
    outcomes = {}
    missed = code == 8
    for line in text.splitlines():
        match = TRIAL.fullmatch(line.strip())
        if not match:
            continue
        cache, destroyed, early, backend, observer, pending, p, ordinary, o, raw, r, retained = map(int, match.groups())
        if not destroyed or not retained or pending or ordinary or raw or any(c not in (5, 9) for c in (p, o, r)):
            return 'rejection_failure'
        if cache in outcomes or (early and not backend):
            return 'inconsistent_log'
        # A later line can disprove the event diagnosis. Inspect both first.
        missed = missed or (observer and not backend)
        outcomes[cache] = ('observed' if early and observer else
                           'not_triggered' if not backend and not observer else 'partial_or_late')
    if missed:
        return 'backend_missed_event'
    if len(outcomes) != 2:
        return 'incomplete_log'
    if all(v == 'observed' for v in outcomes.values()):
        return 'verified' if code == 0 else 'inconsistent_log'
    if code != 10:
        return 'inconsistent_log'
    return 'strict_unmet ' + ' '.join(f'cache_{k}={outcomes[k]}' for k in (0, 1))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('code', type=int, help='original exit code from the strict probe')
    parser.add_argument('log', type=Path, help='UTF-8 stdout of a single invocation, both cache trials')
    args = parser.parse_args()
    result = classify(args.code, args.log.read_text(encoding='utf-8-sig'))
    print(f'probe_exit={args.code} classification={result}')
    return args.code if args.code else int(result != 'verified')


if __name__ == '__main__':
    raise SystemExit(main())
