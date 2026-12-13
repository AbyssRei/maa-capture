from pathlib import Path
import hashlib
import sys


def read(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    return data.decode('utf-8')


upstream, local, out = sys.argv[1:]
u = read(upstream, '488fa9c11382479776dab52d50ab385d86ca6a96')
l = read(local, 'b8d417216ede95a5ee0a7a99d78e9d4d9e71d5a6')


def extract(text, signature, end):
    start = text.index(signature)
    return text[start:text.index(end, start)]


ubody = extract(u, 'std::optional<cv::Mat> DesktopDupScreencap::screencap_impl()', '\nMAA_CTRL_UNIT_NS_END')
lbody = extract(l, 'std::optional<Image> DesktopDupScreencap::screencap_impl()', '\nMWS_NS_END')
Path(out).write_text(f'namespace upstream_probe {{\n{ubody}\n}}\nnamespace local_probe {{\n{lbody}\n}}\n',
                     encoding='utf-8', newline='\n')
