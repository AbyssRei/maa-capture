"""Run six compiled binding consumers against one owned DXGI fixture, serially."""
import argparse
import concurrent.futures
import os
from pathlib import Path
import re
import subprocess
import sys


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--fixture', type=Path, required=True)
    parser.add_argument('--dll', type=Path, required=True)
    parser.add_argument('--node', type=Path, required=True)
    parser.add_argument('--node-modules', type=Path, required=True)
    parser.add_argument('--csharp', type=Path, required=True)
    parser.add_argument('--rust', type=Path, required=True)
    parser.add_argument('--java-classes', type=Path, required=True)
    parser.add_argument('--jna', type=Path, required=True)
    parser.add_argument('--go', type=Path, required=True)
    parser.add_argument('--repeat', type=int, default=1)
    args = parser.parse_args()
    audit = Path(__file__).resolve().parent
    root = audit.parent.parent
    for path in vars(args).values():
        if isinstance(path, Path) and not path.exists():
            parser.error(f'path does not exist: {path}')
    if args.repeat < 1:
        parser.error('--repeat must be positive')

    library = args.dll.resolve()
    env = dict(os.environ, MAA_WS_LIB=str(library), NODE_PATH=str(args.node_modules.resolve()), PYTHONDONTWRITEBYTECODE='1')
    env['PATH'] = str(library.parent) + os.pathsep + env.get('PATH', '')
    with subprocess.Popen([str(args.fixture.resolve()), '--serve'], cwd=root, env=env,
                          stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL,
                          text=True, encoding='utf-8') as fixture:
        try:
            with concurrent.futures.ThreadPoolExecutor(max_workers=1) as reader:
                try:
                    ready = reader.submit(fixture.stdout.readline).result(timeout=10)
                except TimeoutError:
                    fixture.terminate()
                    raise RuntimeError('owned fixture did not become ready') from None
            matched = re.fullmatch(r'fixture_hwnd=(\d+) fixture_pid=(\d+)\s*', ready)
            if not matched or int(matched[2]) != fixture.pid or int(matched[1]) == 0:
                raise RuntimeError('owned fixture did not report a valid window and process ID')
            hwnd, pid = matched.groups()
            commands = {
                'Python': [sys.executable, '-I', '-c',
                           'import runpy, sys; sys.path.insert(0, sys.argv.pop(1)); '
                           'runpy.run_path(sys.argv.pop(1), run_name="__main__")',
                           root / 'bindings/python/src', audit / 'roi_binding.py', hwnd, pid, library],
                'Node.js': [args.node.resolve(), audit / 'roi_binding.js', hwnd, pid],
                'C#': ['dotnet', args.csharp.resolve(), hwnd, pid],
                'Rust': [args.rust.resolve(), hwnd, pid],
                'Java': ['java', '--enable-native-access=ALL-UNNAMED', f'-Djna.library.path={library.parent}',
                         '-cp', os.pathsep.join(str(p.resolve()) for p in (args.java_classes, args.jna)),
                         'maa.capture.RoiBinding', hwnd, pid],
                'Go': [args.go.resolve(), hwnd, pid, library],
            }
            passed = 0
            for attempt in range(1, args.repeat + 1):
                for language, command in commands.items():
                    if fixture.poll() is not None:
                        raise RuntimeError('owned fixture exited during the run')
                    try:
                        result = subprocess.run([str(x) for x in command], cwd=root, env=env,
                                                capture_output=True, text=True, encoding='utf-8', errors='replace', timeout=20)
                        print(result.stdout, end='', flush=True)
                        if result.returncode:
                            print(result.stderr, end='', file=sys.stderr, flush=True)
                        status = str(result.returncode)
                        passed += result.returncode == 0
                    except (OSError, subprocess.TimeoutExpired) as error:
                        status = type(error).__name__
                    print(f'{language} round {attempt}: exit={status}', flush=True)
            total = args.repeat * len(commands)
            print(f'Binding ROI checks: {passed}/{total} passed', flush=True)
            return 0 if passed == total else 1
        finally:
            if fixture.poll() is None:
                try:
                    fixture.stdin.write('\n')
                    fixture.stdin.flush()
                    fixture.wait(timeout=5)
                except (BrokenPipeError, subprocess.TimeoutExpired):
                    fixture.terminate()


if __name__ == '__main__':
    sys.exit(main())
