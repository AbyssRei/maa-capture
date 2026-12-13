from pathlib import Path
import hashlib
import sys


def extract(path, expected, signature):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    start = text.index(signature)
    return text[start:text.index('\nbool DesktopDupScreencap::init()', start)]


upper, local, output = sys.argv[1:]
u = extract(upper, '488fa9c11382479776dab52d50ab385d86ca6a96',
            'std::optional<cv::Mat> DesktopDupScreencap::screencap()')
l = extract(local, 'b8d417216ede95a5ee0a7a99d78e9d4d9e71d5a6',
            'std::optional<Image> DesktopDupScreencap::capture_image()')
Path(output).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
