import sys
from maa_capture import CaptureException, CaptureOptions, CapturePolicy, CustomTarget, Manager, MonitorTarget


def age_cases(key, method, cases, *, check_range):
    def run(name, flags=0, library_age=0, native_age=0):
        try:
            with Manager(CaptureOptions(
                    target=CustomTarget(key) if name == 'custom' else MonitorTarget(key),
                    methods=0 if name == 'custom' else method,
                    policy=CapturePolicy(dxgi_cache=bool(flags & 2), fresh_only=bool(flags & 8),
                                         max_sample_age_ns=library_age, max_native_sample_age_ns=native_age))) as manager:
                if not manager.connect():
                    raise AssertionError(manager.last_error())
                sample = manager.screencap().sample
                print('AGE', name, sample.session_id, sample.delivered_at_ns,
                      sample.sampled_at_ns, sample.native_sampled_at_ns)
        except CaptureException as error:
            print('AGE', name, 'native', error.error.code, error.error.stage, error.error.message)
        except (RuntimeError, ValueError) as error:
            print('AGE', name, type(error).__name__, error)

    for case in cases:
        name, *values = case.split(':')
        run(name, *map(int, values))
    if check_range:
        run('negative-native', native_age=-1)
        run('negative-library', library_age=-1)
        run('overflow-native', native_age=1 << 64)
        run('overflow-library', library_age=1 << 64)


key, method, mode_or_count, *cases = sys.argv[1:]
mode = 'age' if mode_or_count == 'age' else 'mask'
if mode == 'age':
    age_cases(key, int(method), cases, check_range=True)
else:
    with Manager(CaptureOptions(target=MonitorTarget(key), methods=int(method))) as manager:
        if not manager.connect():
            raise RuntimeError(manager.last_error())
        frame_count = int(mode_or_count)
        for _ in range(frame_count):
            sample = manager.screencap().sample
            print('MASK', sample.session_id, sample.sample_id, int(sample.protected_content_status))
