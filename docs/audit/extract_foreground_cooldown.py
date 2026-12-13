from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index('inline bool ensure_foreground_with_cooldown(HWND hwnd)')
    return source[start:source.index('\n}\n', start) + 2]


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'fa98eaa18e4a69b0cc87b139bc8803c8206ec6e6')
l = extract(local, '52c0032cf1547b0580542da5632ab639216e181a')
Path(output).write_text(''.join(f'namespace {name} {{\n{body}\n}}\n' for name, body in
    [('upstream_seq', u), ('local_seq', l), ('upstream_order', u), ('local_order', l)]),
    encoding='utf-8', newline='\n')
