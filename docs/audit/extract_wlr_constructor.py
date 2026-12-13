from pathlib import Path
import hashlib
import sys


def checked(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if digest != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {digest}')
    return data.decode('utf-8')


upper_h, local_h, upper_cpp, local_cpp, upper_capture, local_capture, output = sys.argv[1:]
entries = [
    ('upstream', checked(upper_h, '079c74a803f7d2a54d5816e6e1d5b6f8e0bc1638'),
     checked(upper_cpp, 'cc40610d6769363854eba0e4a2733050171b3f9a'), 'get_output()',
     checked(upper_capture, '12be788298c3f384e0b1fd7c20339d0ca22609a9'), 'return true;'),
    ('local', checked(local_h, 'a46bbaa68a2d38a55c65f03b65baad01eb3614ce'),
     checked(local_cpp, '64232bceaeb43044e03eafba234c391d8ed5d048'), 'get_output(std::size_t index)',
     checked(local_capture, 'da12de6a7424df4a8e1e796470735fc8a2c180e7'), 'return std::nullopt;'),
]
result = []
for namespace, header, source, output_signature, capture_source, fake_return in entries:
    begin = header.index('    explicit WlrScreencap(')
    end = header.index('\n    virtual ~WlrScreencap()', begin)
    constructor = header[begin:end].replace('explicit WlrScreencap(', 'OriginalCapture::OriginalCapture(', 1)
    getters = []
    for signature in ('get_screencopy_manager()', 'get_shm()', output_signature):
        pos = source.index('WaylandClient::' + signature)
        begin = source.rfind('\n', 0, pos) + 1
        end = source.index('\n}', pos) + 2
        getters.append(source[begin:end])
    capture_start = capture_source.index('WlrScreencap::screencap(' if namespace == 'upstream' else 'WlrScreencap::capture_image(')
    begin = capture_source.rfind('\n', 0, capture_start) + 1
    end = capture_source.index('\n', capture_source.index('screencopy_frame.reset(', capture_start))
    capture_prefix = capture_source[begin:end].replace('WlrScreencap::', 'OriginalCapture::', 1)
    result.append('namespace ' + namespace + ' {\n' + '\n'.join(getters) + '\n' + constructor + '\n' +
                  capture_prefix + '\n    ' + fake_return + '\n}\n}\n')
Path(output).write_text('\n'.join(result), encoding='utf-8', newline='\n')
