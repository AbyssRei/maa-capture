from pathlib import Path
import hashlib
import sys


def read(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    return data.decode('utf-8')


def readback(source, signature, result):
    start = source.index('    auto surface = frame.Surface();', source.index(signature))
    end = source.index('\n}', start)
    return f'std::optional<{result}> FramePoolScreencap::readback(const FakeFrame& frame)\n{{\n{source[start:end]}\n}}\n'


def dxgi_staging(source):
    start = source.index('bool DesktopDupScreencap::init_texture(')
    return source[start:source.index('\nvoid DesktopDupScreencap::uninit()', start)]


upstream, local, upstream_dxgi, local_dxgi, output = sys.argv[1:]
u = readback(read(upstream, 'ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198'),
             'std::optional<cv::Mat> FramePoolScreencap::screencap()', 'cv::Mat')
l = readback(read(local, 'eee8134306aba1ebdb326d9b201da016e1694cca'),
             'std::optional<Image> FramePoolScreencap::capture_on_worker()', 'Image')
u += dxgi_staging(read(upstream_dxgi, '488fa9c11382479776dab52d50ab385d86ca6a96'))
l += dxgi_staging(read(local_dxgi, 'b8d417216ede95a5ee0a7a99d78e9d4d9e71d5a6'))
Path(output).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n', encoding='utf-8', newline='\n')
