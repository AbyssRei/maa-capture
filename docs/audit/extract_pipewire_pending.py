from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index('void PipeWireScreencap::close_internal()')
    lifecycle = source[start:source.index('\nvoid PipeWireScreencap::close()', start)]
    start = source.index('bool PipeWireScreencap::pw_init()')
    end = source.index('// Frame processing', start)
    callbacks = source[start:source.rfind('// ===========================================================================', start, end)]
    return lifecycle + '\n' + callbacks


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'c147ca4a1a16d60770527f7fb2ae77d1fa510e5f')
l = extract(local, 'bb24c3338026e4b1ee81f35ce145ce609d1c8fec')
Path(output).write_text(f'namespace upstream {{\n{u}\n}}\nnamespace local {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
