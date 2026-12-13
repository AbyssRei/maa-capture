from pathlib import Path
import hashlib
import sys


def extract(path, expected, start):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected blob for {path}: {actual}')
    source = data.decode('utf-8')
    begin = source.index(start)
    end = source.index('\nbool WlrScreencap::check_buffer(', begin)
    return source[begin:end]


upstream, local, output = sys.argv[1:]
blocks = [
    ('upstream', extract(upstream, '12be788298c3f384e0b1fd7c20339d0ca22609a9',
                         'bool WlrScreencap::screencap(cv::Mat& image)')),
    ('local', extract(local, 'da12de6a7424df4a8e1e796470735fc8a2c180e7',
                      'std::optional<Image> WlrScreencap::capture_image()')),
]
Path(output).write_text(''.join(f'namespace {name} {{\n{body}\n}}\n' for name, body in blocks),
                        encoding='utf-8', newline='\n')
