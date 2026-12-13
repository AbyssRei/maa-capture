from pathlib import Path
import hashlib
import sys

def extract(path, expected, start, end):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    text = data.decode('utf-8')
    begin = text.index(start)
    return text[begin:text.index(end, begin)]

upstream, local, out, inactive_out = sys.argv[1:]
u = extract(upstream, 'c147ca4a1a16d60770527f7fb2ae77d1fa510e5f',
            'bool PipeWireScreencap::screencap(cv::Mat& image)',
            '\n// ===========================================================================\n// PipeWire setup')
l = extract(local, 'bb24c3338026e4b1ee81f35ce145ce609d1c8fec',
            'std::optional<Image> PipeWireScreencap::capture_image()',
            '\n// 需持 loop 锁调用')
Path(out).write_text(f'namespace upstream_probe {{\n{u}\n}}\nnamespace local_probe {{\n{l}\n}}\n', encoding='utf-8', newline='\n')
u_inactive = extract(upstream, 'c147ca4a1a16d60770527f7fb2ae77d1fa510e5f',
                     'void PipeWireScreencap::inactive()', '\n// ===========================================================================\n// Screencap')
l_inactive = extract(local, 'bb24c3338026e4b1ee81f35ce145ce609d1c8fec',
                     'void PipeWireScreencap::inactive()', '\n// ===========================================================================\n// Screencap')
Path(inactive_out).write_text(f'namespace upstream_probe {{\n{u_inactive}\n}}\nnamespace local_probe {{\n{l_inactive}\n}}\n', encoding='utf-8', newline='\n')
