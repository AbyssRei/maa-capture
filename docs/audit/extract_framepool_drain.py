from pathlib import Path
import hashlib
import sys


def extract(path, expected, name):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index('    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame = nullptr;', source.index(name))
    end = source.index('\n    if (!frame) {', start)
    return source[start:end]


upstream, local, output = sys.argv[1:]
blocks = [
    ('upstream_probe', extract(upstream, 'ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198',
                               'std::optional<cv::Mat> FramePoolScreencap::screencap()')),
    ('local_probe', extract(local, 'eee8134306aba1ebdb326d9b201da016e1694cca',
                            'std::optional<Image> FramePoolScreencap::capture_on_worker()')),
]
generated = ''.join(
    f'namespace {ns} {{\nstd::optional<int> FramePoolProbe::run()\n{{\n{body}\n'
    '    return frame ? std::optional<int>(1) : std::nullopt;\n}\n}\n'
    for ns, body in blocks
)
Path(output).write_text(generated, encoding='utf-8', newline='\n')
