"""Extract only the two fixed sources' original PipeWire format builders."""
from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    start = text.index('static const struct spa_pod* make_video_format_pod(')
    end = text.index('\n// ===========================================================================', start)
    return text[start:end]


upstream, local, out = sys.argv[1:]
u = extract(upstream, 'c147ca4a1a16d60770527f7fb2ae77d1fa510e5f')
l = extract(local, 'bb24c3338026e4b1ee81f35ce145ce609d1c8fec')
Path(out).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n', encoding='utf-8', newline='\n')
