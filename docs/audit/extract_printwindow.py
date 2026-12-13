from pathlib import Path
import hashlib
import sys

def body(path, expected, signature, end):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    begin = text.index(signature)
    return text[begin:text.index(end, begin)]

upstream, local, out = sys.argv[1:]
u = body(upstream, '21253f91f58134a05e66c2871d95e803fde99beb',
         'std::optional<cv::Mat> PrintWindowScreencap::capture_window(', '\nMAA_CTRL_UNIT_NS_END')
entry = body(upstream, '21253f91f58134a05e66c2871d95e803fde99beb',
             'std::optional<cv::Mat> PrintWindowScreencap::screencap()',
             '\nstd::optional<cv::Mat> PrintWindowScreencap::capture_window(')
l = body(local, 'ce93fc4785c691e8e8a1d59f44a5b98661a521a4',
         'std::optional<Image> PrintWindowScreencap::capture_window(', '\nMWS_NS_END')
Path(out).write_text(f'namespace upstream_probe {{\n{entry}\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n', encoding='utf-8', newline='\n')
