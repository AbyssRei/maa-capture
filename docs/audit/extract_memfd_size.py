from pathlib import Path
import hashlib
import sys


def constructor(path, expected, namespace):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    begin = source.index('MemfdBuffer::MemfdBuffer(int width, int height, int stride)')
    end = source.index('\nMemfdBuffer::~MemfdBuffer()', begin)
    body = source[begin:end].replace('MemfdBuffer::MemfdBuffer(', 'MemfdProbe::MemfdProbe(')
    return f'namespace {namespace} {{\n{body}\n}}\n'


upper, local, output = sys.argv[1:]
Path(output).write_text(
    constructor(upper, '19e06f0065150f8c34c02c510a4cb270eab399a7', 'upper_probe') +
    constructor(local, 'dc134e384730f0b6fb38a7dcc43e1dfcb869c6be', 'local_probe'),
    encoding='utf-8', newline='\n')
