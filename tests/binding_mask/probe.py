import sys
from maa_capture import CaptureException, CaptureOptions, CapturePolicy, CustomTarget, Manager, MonitorTarget


def legacy_identity(key):
    import ctypes as C
    import hashlib
    import json
    from maa_capture import _ffi as F, _loader

    # Query the binding's cached handle after Manager ran, not a second CDLL
    # opened from MAA_WS_LIB (which could hide a wrong load by Manager).
    lib = _loader._lib
    if lib is None:
        raise RuntimeError('Manager did not cache its native handle')
    get_path = C.WinDLL('kernel32', use_last_error=True).GetModuleFileNameW
    get_path.argtypes = [C.c_void_p, C.c_wchar_p, C.c_uint32]
    get_path.restype = C.c_uint32
    path = C.create_unicode_buffer(32768)
    if not 0 < get_path(lib._handle, path, len(path)) < len(path):
        raise C.WinError(C.get_last_error())
    with open(path.value, 'rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    info = F.MaaWSRuntimeInfo(struct_size=C.sizeof(F.MaaWSRuntimeInfo))
    if not lib.MaaWSGetRuntimeInfo(C.byref(info)):
        raise RuntimeError('legacy runtime query failed')
    print('LEGACY', json.dumps(dict(path=path.value, sha256=digest, abi=lib.MaaWSGetAbiVersion(),
                                    runtime_abi=info.abi_version, features=lib.MaaWSGetApiFeatures(),
                                    runtime_features=info.features, methods=lib.MaaWSManagerGetAvailableMethods(),
                                    **{name: getattr(info, name).decode() for name in
                                       ('version', 'commit', 'platform', 'architecture')})))

    options = F.MaaWSCaptureOptions(struct_size=C.sizeof(F.MaaWSCaptureOptions))
    options.target.struct_size = C.sizeof(options.target)
    options.target.type, options.target.scope, options.target.source_key = 5, 8, key.encode()
    options.policy.max_native_sample_age_ns = 747
    error = F.MaaWSError(struct_size=C.sizeof(F.MaaWSError))
    manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
    if manager:
        lib.MaaWSManagerDestroy(manager)
        raise RuntimeError('legacy native create unexpectedly accepted a nonzero native age')
    print('LEGACY-WIRE', error.code, error.stage, error.message.decode())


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
mode = mode_or_count if mode_or_count in ('age', 'legacy-age') else 'mask'
if mode != 'mask':
    age_cases(key, int(method), cases, check_range=mode == 'age')
    if mode == 'legacy-age':
        legacy_identity(key)
else:
    with Manager(CaptureOptions(target=MonitorTarget(key), methods=int(method))) as manager:
        if not manager.connect():
            raise RuntimeError(manager.last_error())
        frame_count = int(mode_or_count)
        for _ in range(frame_count):
            sample = manager.screencap().sample
            print('MASK', sample.session_id, sample.sample_id, int(sample.protected_content_status))
