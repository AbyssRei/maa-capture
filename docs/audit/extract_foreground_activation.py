from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    start = text.index('inline void ensure_foreground_and_topmost(HWND hwnd)')
    return text[start:text.index('\ninline bool ensure_foreground_with_cooldown', start)]


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'fa98eaa18e4a69b0cc87b139bc8803c8206ec6e6')
l = extract(local, '52c0032cf1547b0580542da5632ab639216e181a')
Path(output).write_text(f'namespace upstream {{\n{u}\n}}\nnamespace local {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
