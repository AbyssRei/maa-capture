from pathlib import Path
import hashlib
import sys


def checked(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    return data.decode('utf-8')


def destructor(source, namespace):
    begin = source.index('MemfdBuffer::~MemfdBuffer()')
    end = source.index('\nbool MemfdBuffer::create_buffer()', begin)
    body = source[begin:end].replace('MemfdBuffer::~MemfdBuffer()', 'MemfdProbe::~MemfdProbe()')
    return f'namespace {namespace} {{\n{body}\n}}\n'


upper_source, local_source, upper_header, local_header, output = sys.argv[1:]
upper = checked(upper_source, '19e06f0065150f8c34c02c510a4cb270eab399a7')
local = checked(local_source, 'dc134e384730f0b6fb38a7dcc43e1dfcb869c6be')
checked(upper_header, '64c96787f85e65e2159ff22340353bee3191f8ad')
checked(local_header, '0b3ea2ace4a66102c5a8277f8d608d4721d25124')
Path(output).write_text(destructor(upper, 'upper_probe') + destructor(local, 'local_probe'), encoding='utf-8', newline='\n')
