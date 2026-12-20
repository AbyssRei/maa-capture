"""Run from the repo root after installing the Windows binding dependencies."""
import argparse
import ctypes as C
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
KEY = 'mask-fixture'
METHOD = 4
RAW = (1, 2, 0, 99)
UNKNOWN = (0, 0, 0, 0)
EXPECTED = {'enabled': (1, 2, 0, 0), 'disabled': UNKNOWN}


class WrongABI(RuntimeError):
    def __init__(self, version):
        super().__init__(f'expected ABI 4, got {version}')
        self.version = version


def check_fixture(dll, mode, session):
    # Check the actual wire values independently of all six decoders. A
    # disabled fixture that zeroed the field would hide a missing feature gate.
    from maa_capture import _ffi as F
    from maa_capture._core import setup

    lib = C.CDLL(str(dll))
    version = lib.MaaWSGetAbiVersion
    version.argtypes, version.restype = [], C.c_uint32
    abi = version()
    if abi != 4:
        raise WrongABI(abi)
    setup(lib)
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
    args = parser.parse_args()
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
    for mode, session in sessions.items():
        native = build / mode / 'Release'
        dll = native / 'maa-capture.dll'
        check_fixture(dll.resolve(strict=True), mode, session)
        # Do not pass the expected identity to the probes. It must come from
        # the DLL through the public Manager, not from the parent preflight.
        env = dict(os.environ, MAA_WS_LIB=str(dll), PYTHONPATH=str(ROOT / 'bindings/python/src'),
                   PATH=str(native) + os.pathsep + os.environ['PATH'], CGO_ENABLED='0')
        probes = {
            'Python': [sys.executable, '-B', HERE / 'probe.py'],
            'Node': ['node', HERE / 'probe.js'],
            'Java': ['java', '--enable-native-access=ALL-UNNAMED', f'-Djna.library.path={native}',
                     '-cp', f'{classes}{os.pathsep}{args.jna.resolve()}', 'maa.capture.MaskProbe'],
            'C#': ['dotnet', build / 'cs/MaskProbe.dll'],
            'Go': ['go', '-C', 'bindings/golang', 'run', HERE / 'probe.go'],
            'Rust': [build / 'probe.exe'],
        }
        for name, cmd in probes.items():
            check(name, cmd, env, mode, sessions)


if __name__ == '__main__':
    main()
