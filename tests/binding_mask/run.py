"""Run from the repo root after installing the Windows binding dependencies."""
import argparse
import ctypes as C
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
KEY = 'mask-fixture'
AGE_KEY = 'age-fixture'
METHOD = 4
LEGACY_COMMIT = '7522dcc261a91f5482659a4f8ca00549080b5e9a'
LEGACY_RAW_ERROR = 'Requested ABI 4 policy is not implemented'
RAW = (1, 2, 0, 99)
UNKNOWN = (0, 0, 0, 0)
EXPECTED = {'enabled': (1, 2, 0, 0), 'disabled': UNKNOWN}
# Values are deliberately unequal, including one above JavaScript's safe range.
AGE_CASES = {
    'library': (0, 101, 0),
    'native': (0, 0, 9007199254740993),
    'both': (0, 303, 707),
    'cache': (2, 313, 717),
    'fresh': (8, 323, 727),
    'fresh-cache': (10, 333, 737),
    'max-library': (0, (1 << 63) - 1, 0),
    'max-native': (0, 0, (1 << 63) - 1),
    'custom': (0, 0, 747),
}
AGE_UNSUPPORTED = 'fixture rejects native age on custom targets'
AGE_INVALID = 'fixture rejects unknown policy flags'
AGE_NATIVE_ERROR = {
    'Python': 'native 3 1 ', 'Node': 'Error ', 'Java': 'IllegalArgumentException ',
    'C#': 'InvalidOperationException ', 'Go': 'create: ', 'Rust': '',
}
AGE_MISSING = {
    'Python': 'RuntimeError Native sample age policy is not available yet',
    'Node': 'Error Native sample age policy is not available',
    'Java': 'UnsupportedOperationException Native library does not support native sample age limits',
    'C#': 'NotSupportedException Native library does not support native sample age limits',
    'Go': 'native library does not support native sample age limits',
    'Rust': 'Native library does not support native sample age',
}
UNSIGNED_RANGE_CASES = ('negative-native', 'negative-library', 'overflow-native', 'overflow-library')
AGE_RANGE = {
    'Python': [f'{case} ValueError Integer outside unsigned 64-bit range' for case in UNSIGNED_RANGE_CASES],
    'Node': [f'{case} RangeError Integer out of range' for case in UNSIGNED_RANGE_CASES]
            + ['unsafe-native RangeError Unsafe integer; use bigint'],
    'Java': [f'{case} IllegalArgumentException Invalid policy flags or negative duration'
             for case in ('negative-native', 'negative-library')],
    'C#': ['unknown-flags ArgumentOutOfRangeException policy'],
    'Go': [f'unknown-flags create: {AGE_INVALID}'],
    'Rust': [f'unknown-flags {AGE_INVALID}'],
}


def legacy_identity(dll, manifest):
    # This is the CMake manifest from the archived revision, not one generated
    # from the DLL passed by the caller. Check the build claims before loading.
    for field, expected in {'commit': LEGACY_COMMIT, 'version': '3.0.0', 'abi': 4,
                            'system': 'Windows', 'native_file': dll.name}.items():
        if manifest.get(field) != expected:
            raise ValueError(f'{dll}: legacy manifest {field}: expected {expected!r}, got {manifest.get(field)!r}')
    if manifest.get('architecture', '').lower() not in ('amd64', 'x64', 'x86_64'):
        raise ValueError(f'{dll}: expected Windows x64 legacy manifest')
    options = manifest['options']
    framepool = options.get('framepool')
    if framepool not in (0, 1) or any(options.get(name) != 0 for name in ('pipewire', 'wlr', 'screencapturekit')):
        raise ValueError(f'{dll}: invalid legacy Windows build options {options}')
    with dll.open('rb') as stream:
        digest = hashlib.file_digest(stream, 'sha256').hexdigest()
    if manifest.get('native_sha256') != digest:
        raise ValueError(f'{dll}: legacy manifest SHA-256 mismatch: expected {manifest.get("native_sha256")}, got {digest}')
    # Frozen D03 Windows capabilities: protected content advertised, native age
    # absent; FramePool contributes feature 16 and method 2 when compiled in.
    features = 0x2FCF | (framepool * 16)
    return dict(path=os.path.normcase(str(dll)), sha256=digest, commit=LEGACY_COMMIT,
                version='3.0.0', abi=4, runtime_abi=4, platform='windows', architecture='x64',
                features=features, runtime_features=features, methods=0x3D | (framepool * 2))


def read_legacy(dll):
    dll = dll.resolve(strict=True)
    manifest = dll.parent.parent / 'maa-capture-build-Release.json'
    try:
        metadata = json.loads(manifest.read_text(encoding='utf-8'))
        identity = legacy_identity(dll, metadata)
    except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
        raise ValueError(f'{manifest}: {error}') from error
    return dll, identity, metadata


def check_legacy_manifest_rejections(dll, metadata, disabled):
    for label, file, manifest, reason in (
            ('wrong revision', dll, dict(metadata, commit='0' * 40), 'legacy manifest commit'),
            ('wrong hash', dll, dict(metadata, native_sha256='0' * 64), 'SHA-256 mismatch'),
            ('disabled fixture', disabled, metadata, 'SHA-256 mismatch')):
        try:
            legacy_identity(file, manifest)
        except ValueError as error:
            if reason not in str(error):
                raise
        else:
            raise RuntimeError(f'legacy manifest accepted {label}')
        print(f'legacy manifest: rejected {label}: {reason}', flush=True)


class WrongLegacy(RuntimeError):
    def __init__(self, name, differences):
        super().__init__(f'{name}: wrong loaded legacy module: {differences}')
        self.differences = differences


def verify_legacy(name, lines, expected):
    rows = [json.loads(line[7:]) for line in lines if line.startswith('LEGACY ')]
    if len(rows) != 1:
        raise RuntimeError(f'{name}: expected one legacy module identity, got {rows}')
    actual = rows[0]
    actual['path'] = os.path.normcase(str(Path(actual['path']).resolve(strict=True)))
    differences = {field: (expected[field], actual.get(field)) for field in expected
                   if expected[field] != actual.get(field)}
    if differences:
        raise WrongLegacy(name, differences)
    print(f'{name} legacy: {actual["path"]} sha256={actual["sha256"]} '
          f'commit={actual["commit"]} ABI={actual["abi"]} '
          f'features={actual["features"]:#x} methods={actual["methods"]:#x}', flush=True)


def check_age(name, cmd, env, mode, session=None, *, identity=None):
    cases = {'custom': AGE_CASES['custom']} if mode == 'legacy' else dict(AGE_CASES)
    if mode != 'legacy' and name != 'Java':
        # Java deliberately exposes nonnegative signed long; the other APIs carry uint64.
        cases['uint64-max-library'] = (0, (1 << 64) - 1, 0)
        cases['uint64-max-native'] = (0, 0, (1 << 64) - 1)
    entries = [':'.join(map(str, (case, *values))) for case, values in cases.items()]
    cmd = [*cmd, AGE_KEY, str(METHOD), 'legacy-age' if mode == 'legacy' else 'age', *entries]
    result = subprocess.run(cmd, env=env, cwd=ROOT, stdout=subprocess.PIPE, encoding='utf-8',
                            timeout=180, check=True)
    lines = result.stdout.splitlines()
    rows = [line[4:] for line in lines if line.startswith('AGE ')]
    expected = []
    for case, (flags, library, native) in cases.items():
        if native and mode != 'enabled':
            outcome = AGE_MISSING[name]
        elif case == 'custom':
            outcome = AGE_NATIVE_ERROR[name] + AGE_UNSUPPORTED
        else:
            outcome = f'{session} {flags} {library} {native}'
        expected.append(f'{case} {outcome}')
    if mode != 'legacy':
        expected.extend(AGE_RANGE[name])
    if rows != expected:
        raise RuntimeError(f'{name} {mode}: age policy mismatch: expected {expected}, got {rows}')
    if mode == 'legacy':
        verify_legacy(name, lines, identity)
        if name == 'Python':
            wire = [line.removeprefix('LEGACY-WIRE ') for line in lines if line.startswith('LEGACY-WIRE ')]
            if wire != [f'3 1 {LEGACY_RAW_ERROR}']:
                raise RuntimeError(f'{name}: wrong historical raw create result: {wire}')
            print(f'{name} legacy: raw create rejected with code 3/stage 1: {LEGACY_RAW_ERROR}', flush=True)
    print(f'{name} {mode}: {len(rows)} age policy cases passed', flush=True)


class WrongABI(RuntimeError):
    def __init__(self, version):
        super().__init__(f'expected ABI 4, got {version}')
        self.version = version


def load_abi4(dll):
    from maa_capture._core import setup

    lib = C.CDLL(str(dll))
    version = lib.MaaWSGetAbiVersion
    version.argtypes, version.restype = [], C.c_uint32
    abi = version()
    if abi != 4:
        raise WrongABI(abi)
    setup(lib)
    return lib


def check_fixture(dll, mode, session):
    # Check the actual wire values independently of all six decoders. A
    # disabled fixture that zeroed the field would hide a missing feature gate.
    from maa_capture import _ffi as F

    lib = load_abi4(dll)
    features = lib.MaaWSGetApiFeatures()
    if bool(features & 8192) != (mode == 'enabled'):
        raise RuntimeError(f'{mode}: wrong feature mask {features:#x}')
    options = F.MaaWSCaptureOptions()
    options.struct_size = C.sizeof(options)
    options.target.struct_size = C.sizeof(options.target)
    options.target.type = 1
    options.target.source_key = KEY.encode()
    options.methods = METHOD
    manager = lib.MaaWSManagerCreate(C.byref(options), None)
    if not manager:
        raise RuntimeError(f'{mode}: fixture creation failed')
    try:
        if not lib.MaaWSManagerConnect(manager):
            raise RuntimeError(f'{mode}: fixture connect failed')
        for index, raw in enumerate(UNKNOWN if mode == 'zero' else RAW, 101):
            frame = C.c_void_p()
            if not lib.MaaWSManagerScreencap(manager, C.byref(frame)):
                raise RuntimeError(f'{mode}: missing fixture frame {index}')
            try:
                sample = F.MaaWSFrameSampleInfo(struct_size=C.sizeof(F.MaaWSFrameSampleInfo))
                if not lib.MaaWSFrameGetSampleInfo(frame, C.byref(sample)) or (
                        sample.session_id, sample.sample_id, sample.protected_content_status) != (session, index, raw):
                    raise RuntimeError(f'{mode}: invalid raw sample {index}')
            finally:
                lib.MaaWSFrameDestroy(frame)
    finally:
        lib.MaaWSManagerDestroy(manager)


def check_age_wire(dll, mode, session=None):
    from maa_capture import _ffi as F

    lib = load_abi4(dll)
    features = lib.MaaWSGetApiFeatures()
    if bool(features & 16384) != (mode == 'enabled'):
        raise RuntimeError(f'{mode}: wrong native age feature mask {features:#x}')
    options = F.MaaWSCaptureOptions(struct_size=C.sizeof(F.MaaWSCaptureOptions))
    options.target.struct_size = C.sizeof(options.target)
    options.target.type = 5
    options.target.scope = 8
    options.target.source_key = AGE_KEY.encode()
    options.policy.max_native_sample_age_ns = 747

    def expect_create_error(code, message=None):
        error = F.MaaWSError(struct_size=C.sizeof(F.MaaWSError))
        handle = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        if handle:
            lib.MaaWSManagerDestroy(handle)
        if handle or (error.code, error.stage) != (code, 1) or (message and error.message != message.encode()):
            raise RuntimeError(f'{mode}: expected create error {code}, got {error.code}/{error.stage}: {error.message!r}')

    expect_create_error(3, AGE_UNSUPPORTED)

    options.target.type, options.target.scope, options.methods = 1, 0, METHOD
    options.policy.flags = 64
    expect_create_error(1, AGE_INVALID)
    # The feature-off DLL must accept this raw call with both nonzero limits;
    # that makes any successful Manager call with native age a real gate failure.
    options.policy.flags = 10
    options.policy.max_sample_age_ns = 257
    options.policy.max_native_sample_age_ns = (1 << 64) - 9
    manager = lib.MaaWSManagerCreate(C.byref(options), None)
    if not manager:
        raise RuntimeError(f'{mode}: fixture rejected raw monitor ages')
    try:
        frame = C.c_void_p()
        if not lib.MaaWSManagerConnect(manager) or not lib.MaaWSManagerScreencap(manager, C.byref(frame)):
            raise RuntimeError(f'{mode}: fixture age capture failed')
        try:
            sample = F.MaaWSFrameSampleInfo(struct_size=C.sizeof(F.MaaWSFrameSampleInfo))
            if not lib.MaaWSFrameGetSampleInfo(frame, C.byref(sample)) or (
                    sample.session_id, sample.delivered_at_ns, sample.sampled_at_ns,
                    sample.native_sampled_at_ns) != (session, 10, 257, (1 << 64) - 9):
                raise RuntimeError(f'{mode}: fixture sent incorrect raw policy values')
        finally:
            lib.MaaWSFrameDestroy(frame)
    finally:
        lib.MaaWSManagerDestroy(manager)


class WrongFixture(RuntimeError):
    pass


def verify_delivery(name, rows, session, expected):
    if [(index, value) for _, index, value in rows] != list(enumerate(expected, 101)):
        raise RuntimeError(f'{name}: wrong sample sequence {rows}')
    if any(actual != session for actual, _, _ in rows):
        raise WrongFixture(f'{name}: expected fixture session {session}, got {rows}')


def check(name, cmd, env, mode, sessions):
    result = subprocess.run([*cmd, KEY, str(METHOD), str(len(RAW))], env=env, cwd=ROOT,
                            stdout=subprocess.PIPE, text=True, errors='replace', timeout=180, check=True)
    rows = [tuple(map(int, line.split()[1:])) for line in result.stdout.splitlines() if line.startswith('MASK ')]
    if mode == 'zero':
        # First prove the wrong DLL ran successfully. Replay its actual output
        # through the same disabled validator; only identity may reject it.
        verify_delivery(name, rows, sessions['zero'], UNKNOWN)
        try:
            verify_delivery(name, rows, sessions['disabled'], EXPECTED['disabled'])
        except WrongFixture:
            print(f'{name}: rejected all-zero stand-in for disabled')
            return
        raise RuntimeError(f'{name}: accepted wrong fixture')
    verify_delivery(name, rows, sessions[mode], EXPECTED[mode])
    print(name, mode, rows, flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path, help='dedicated standalone test build directory')
    parser.add_argument('--jna', type=Path, default=ROOT / 'bindings/java/.deps/jna.jar')
    parser.add_argument('--abi3', type=Path, help='real ABI 3 DLL for the preflight rejection check')
    parser.add_argument('--legacy-abi4', type=Path, action='append', default=[],
                        help='pre-D04 build/Release/maa-capture.dll with its CMake build manifest (repeatable)')
    args = parser.parse_args()
    try:
        legacy = [read_legacy(dll) for dll in args.legacy_abi4]
    except (OSError, ValueError) as error:
        parser.error(str(error))
    sys.path.insert(0, str(ROOT / 'bindings/python/src'))
    if args.abi3:
        from unittest.mock import patch
        try:
            with patch('maa_capture._core.setup', side_effect=AssertionError('configured ABI 4 on ABI 3')):
                check_fixture(args.abi3.resolve(strict=True), 'disabled', None)
        except WrongABI as exc:
            if exc.version != 3:
                raise
            print('ABI 3 rejected before ABI 4 setup')
        else:
            raise RuntimeError('ABI 3 fixture was accepted')
    build = args.build.resolve()
    cache = build / 'CMakeCache.txt'
    if cache.exists():
        source = next((line.split('=', 1)[1] for line in cache.read_text(encoding='utf-8').splitlines()
                       if line.startswith('CMAKE_HOME_DIRECTORY:INTERNAL=')), None)
        if not source or Path(source).resolve() != HERE:
            parser.error('use a separate fixture build directory')
    classes = build / 'classes'
    subprocess.run(['cmake', '-S', HERE, '-B', build, '-A', 'x64'], check=True)
    subprocess.run(['cmake', '--build', build, '--config', 'Release', '--parallel'], check=True)
    subprocess.run(['javac', '-encoding', 'UTF-8', '-d', classes, '-cp', args.jna.resolve(),
                    'bindings/java/NativeTypes.java', 'bindings/java/MaaCapture.java', HERE / 'MaskProbe.java'],
                   cwd=ROOT, check=True)
    subprocess.run(['dotnet', 'build', HERE / 'MaskProbe.csproj', '-c', 'Release',
                    '--artifacts-path', build / 'dotnet', '-o', build / 'cs'], check=True)
    cargo = build / 'cargo'
    subprocess.run(['cargo', 'build', '--locked', '--offline', '--manifest-path',
                    'bindings/rust/Cargo.toml', '--target-dir', cargo], cwd=ROOT, check=True)
    subprocess.run(['rustc', '--edition=2024', HERE / 'probe.rs', '--extern',
                    f'maa_capture={cargo / "debug/libmaa_capture.rlib"}', '-L', build / 'enabled/Release',
                    '-o', build / 'probe.exe'], check=True)
    build_id = (build / 'fixture-id.txt').read_text(encoding='ascii')
    sessions = {mode: int(prefix + build_id) for mode, prefix in
                [('enabled', '1'), ('disabled', '2'), ('zero', '3')]}

    def probe_env(dll):
        return dict(os.environ, MAA_WS_LIB=str(dll), PYTHONPATH=str(ROOT / 'bindings/python/src'),
                    PATH=str(dll.parent) + os.pathsep + os.environ['PATH'], CGO_ENABLED='0')

    def probes(native):
        return {
            'Python': [sys.executable, '-B', HERE / 'probe.py'],
            'Node': ['node', HERE / 'probe.js'],
            'Java': ['java', '--enable-native-access=ALL-UNNAMED', f'-Djna.library.path={native}',
                     '-cp', f'{classes}{os.pathsep}{args.jna.resolve()}', 'maa.capture.MaskProbe'],
            'C#': ['dotnet', build / 'cs/MaskProbe.dll'],
            'Go': ['go', '-C', 'bindings/golang', 'run', HERE / 'probe.go'],
            'Rust': [build / 'probe.exe'],
        }

    for mode, session in sessions.items():
        native = build / mode / 'Release'
        dll = (native / 'maa-capture.dll').resolve(strict=True)
        check_fixture(dll, mode, session)
        # Do not pass the expected identity to the probes. It must come from
        # the DLL through the public Manager, not from the parent preflight.
        for name, cmd in probes(native).items():
            check(name, cmd, probe_env(dll), mode, sessions)

    for directory, mode, session in [('age', 'enabled', int('4' + build_id)),
                                     ('disabled', 'disabled', sessions['disabled'])]:
        native = build / directory / 'Release'
        dll = (native / 'maa-capture.dll').resolve(strict=True)
        check_age_wire(dll, mode, session)
        for name, cmd in probes(native).items():
            check_age(name, cmd, probe_env(dll), mode, session)

    disabled = (build / 'disabled/Release/maa-capture.dll').resolve(strict=True)
    for dll, identity, metadata in legacy:
        check_legacy_manifest_rejections(dll, metadata, disabled)
        for name in ('Python', 'Node'):
            cmd = probes(dll.parent)[name]
            check_age(name, cmd, probe_env(dll), 'legacy', identity=identity)
            # Keep the expected historical identity but deliberately give the
            # child the fixture. Its public age gate gives the same result.
            try:
                check_age(name, cmd, probe_env(disabled), 'legacy', identity=identity)
            except WrongLegacy as error:
                if not {'path', 'sha256', 'commit', 'features', 'methods'} <= error.differences.keys():
                    raise
                print(f'{name} legacy: rejected actual disabled module (path, hash, commit, capabilities)', flush=True)
            else:
                raise RuntimeError(f'{name}: accepted disabled fixture as real legacy DLL')


if __name__ == '__main__':
    main()
