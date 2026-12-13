from pathlib import Path
import hashlib
import sys


def extract(path, expected, signature, end):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index(signature)
    return source[start:source.index(end, start)]


upper_gdi, upper_screen, local_gdi, local_screen, output = sys.argv[1:]
blocks = [
    ('upstream_probe', extract(upper_gdi, 'efafefbe0fea9c15239c7ac4c4cfaa315f0ea039',
                               'std::optional<cv::Mat> GdiScreencap::screencap()', '\nMAA_CTRL_UNIT_NS_END')),
    ('upstream_probe', extract(upper_screen, '6f4da0f85c92c975912854fba66ce0e799f3de99',
                               'std::optional<cv::Mat> ScreenDCScreencap::screencap()', '\nMAA_CTRL_UNIT_NS_END')),
    ('local_probe', extract(local_gdi, '546e5abb538d7d0d61e115fb239f623c494d1379',
                            'std::optional<Image> GdiScreencap::capture_image()', '\nMWS_NS_END')),
    ('local_probe', extract(local_screen, 'b9e46370daf3314c08b8ffabbeea3339387d6c48',
                            'std::optional<Image> ScreenDCScreencap::capture_image()', '\nMWS_NS_END')),
]
Path(output).write_text(''.join(f'namespace {ns} {{\n{body}\n}}\n' for ns, body in blocks),
                        encoding='utf-8', newline='\n')
