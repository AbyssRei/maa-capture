from pathlib import Path
import hashlib
import sys


def extract(path, expected, end_marker):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    start = text.index('bool PipeWireScreencap::wait_for_frame_locked(int timeout_sec)')
    return text[start:text.index(end_marker, start)]


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'c147ca4a1a16d60770527f7fb2ae77d1fa510e5f',
            '\nbool PipeWireScreencap::screencap(')
l = extract(local, 'bb24c3338026e4b1ee81f35ce145ce609d1c8fec',
            '\n// ===========================================================================\n// PipeWire setup')
Path(output).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
