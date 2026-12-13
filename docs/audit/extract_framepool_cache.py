from pathlib import Path
import hashlib
import sys


def read(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    return data.decode('utf-8')


def between(text, start, end):
    a = text.index(start)
    return text[a:text.index(end, a)]


upstream, local, output = sys.argv[1:]
u = read(upstream, 'ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198')
l = read(local, 'eee8134306aba1ebdb326d9b201da016e1694cca')
blocks = []
for name, source in [('upstream_probe', u), ('local_probe', l)]:
    uninit = between(source, 'void FramePoolScreencap::uninit()', '\nbool FramePoolScreencap::check_and_handle_size_changed()')
    noframe = between(source, '    if (!frame) {\n', '\n    auto surface = frame.Surface();')
    blocks.append(f'namespace {name} {{\n{uninit}\nstd::optional<Image> FramePoolScreencap::no_frame() {{\n'
                  f'    const bool frame = false;\n{noframe}\n    return {{}};\n}}\n}}\n')
Path(output).write_text(''.join(blocks), encoding='utf-8', newline='\n')
