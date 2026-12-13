from pathlib import Path
import hashlib
import sys


def extract(path, expected, namespace):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index('void FramePoolScreencap::try_disable_border()')
    end = source.index('\nvoid FramePoolScreencap::try_disable_cursor()', start)
    border = source[start:end].replace('FramePoolScreencap::', 'FramePoolProbe::')
    start = source.index('    try_disable_border();', source.index('bool FramePoolScreencap::init()'))
    end = source.index('    // 记录初始窗口大小', start)
    init_tail = source[start:end]
    return f'namespace {namespace} {{\n{border}\nbool FramePoolProbe::init_tail()\n{{\n{init_tail}    return true;\n}}\n}}\n'


upstream, local, output = sys.argv[1:]
result = extract(upstream, 'ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198', 'upstream_probe')
result += extract(local, 'eee8134306aba1ebdb326d9b201da016e1694cca', 'local_probe')
Path(output).write_text(result, encoding='utf-8', newline='\n')
