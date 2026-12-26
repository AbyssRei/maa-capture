"""Run one explicitly authorized desktop observation under an external deadline."""
import argparse
from pathlib import Path
import subprocess


def main(argv=None):
    parser = argparse.ArgumentParser(allow_abbrev=False)
    parser.add_argument('build', type=Path)
    parser.add_argument('mode', choices=('focus', 'soak', 'geometry', 'close', 'desktop-on', 'desktop-off'),
                        help='desktop-on/off: per-output DXGI probe against the matching FramePool build')
    parser.add_argument('--confirm-dedicated-desktop', action='store_true', required=True,
                        help='confirm all outputs are dedicated to testing and contain no sensitive content')
    args = parser.parse_args(argv)
    release = args.build.resolve() / 'Release'
    modes = ('gdi', 'framepool', 'print', 'screen', 'roi', 'auto', 'strict', 'minimized') if args.mode == 'focus' else (args.mode,)
    result = 0
    for mode in modes:
        command = [release / 'maa_capture_observation.exe', '--' + mode, '--confirm-dedicated-desktop']
        try:
            code = subprocess.run(command, cwd=release, timeout=420).returncode
        except subprocess.TimeoutExpired:
            print(f'event=watchdog mode={mode} timeout_s=420 verdict=124')
            return 124
        print(f'event=child mode={mode} code={code}', flush=True)
        if code not in (0, 77):
            return code
        if code == 77:
            result = 77
    return result


if __name__ == '__main__':
    raise SystemExit(main())
