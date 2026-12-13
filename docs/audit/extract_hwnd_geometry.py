from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    result = []
    for signature in ('inline bool is_fullscreen(HWND hwnd)', 'inline bool ensure_window_on_screen(HWND hwnd)'):
        start = text.index(signature)
        result.append(text[start:text.index('\n}\n', start) + 2])
    return '\n\n'.join(result)


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'bf220216b4eb7487a1301ff6f14b343ba0fc6b9b')
l = extract(local, '87d4f63a8b2c2dc1b6b88baf17df4dba57e01f87')
Path(output).write_text(f'namespace upstream {{\n{u}\n}}\nnamespace local {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
