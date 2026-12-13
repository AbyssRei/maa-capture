from pathlib import Path
import hashlib
import sys


def extract(path, expected, start, end):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    begin = source.index(start)
    return source[begin:source.index(end, begin)]


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'ec4c2f0c2dc6b047351cf2be9d6d58b0239c0198',
            '    if (border_left < 0) {', '\n    cv::Rect client_roi')
l = extract(local, 'eee8134306aba1ebdb326d9b201da016e1694cca',
            '    if (border_left < 0 || border_top < 0', '\n    Rect client_roi')
Path(output).write_text(
    'std::optional<ROI> upstream(Raw raw, int border_left, int border_top, int client_width, int client_height) {\n'
    + u + '\n    return ROI{border_left, border_top, client_width, client_height};\n}\n'
    + 'std::optional<ROI> local(Raw raw, int border_left, int border_top, int client_width, int client_height) {\n'
    + l + '\n    return ROI{border_left, border_top, client_width, client_height};\n}\n',
    encoding='utf-8', newline='\n')
