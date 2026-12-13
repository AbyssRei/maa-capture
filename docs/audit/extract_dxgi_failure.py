from pathlib import Path
import hashlib
import sys


def read(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    return data.decode('utf-8')


def between(source, start, end):
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


upper, local, output = sys.argv[1:]
u = read(upper, '488fa9c11382479776dab52d50ab385d86ca6a96')
l = read(local, 'b8d417216ede95a5ee0a7a99d78e9d4d9e71d5a6')
failure_start = '    if (ret == DXGI_ERROR_ACCESS_LOST) {'
failure_end = '    OnScopeLeave([&]() {'
local_cleanup = between(l, 'void DesktopDupScreencap::uninit()', '\nstd::optional<Image> DesktopDupScreencap::screencap_impl()')
blocks = []
for name, source in [('upstream', u), ('local', l)]:
    body = between(source, failure_start, failure_end)
    cleanup = local_cleanup if name == 'local' else ''
    blocks.append(f'namespace {name} {{\n{cleanup}\nstd::optional<int> DesktopDupScreencap::failure(HRESULT ret) {{\n{body}    return 1;\n}}\n}}\n')
Path(output).write_text(''.join(blocks), encoding='utf-8', newline='\n')
