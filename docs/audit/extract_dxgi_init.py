from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index('bool DesktopDupScreencap::init()')
    return source[start:source.index('\nbool DesktopDupScreencap::init_d3d_device()', start)]


upstream, local, output = sys.argv[1:]
u = extract(upstream, '488fa9c11382479776dab52d50ab385d86ca6a96')
l = extract(local, 'b8d417216ede95a5ee0a7a99d78e9d4d9e71d5a6')
Path(output).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
