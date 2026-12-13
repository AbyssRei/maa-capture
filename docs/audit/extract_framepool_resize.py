from pathlib import Path
import hashlib
import sys

def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    start = text.index('bool FramePoolScreencap::check_and_handle_size_changed()')
    end = text.index('\nbool FramePoolScreencap::init_texture(', start)
    return text[start:end]

upstream, local, out = sys.argv[1:]
u = extract(upstream, 'ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198')
l = extract(local, 'eee8134306aba1ebdb326d9b201da016e1694cca')
Path(out).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n', encoding='utf-8', newline='\n')
