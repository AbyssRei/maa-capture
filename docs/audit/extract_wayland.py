from pathlib import Path
import hashlib
import sys


def extract(path, expected, start, end):
    # The repository checks out the local file with CRLF; Git stores LF blobs.
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected blob for {path}: {actual}')
    text = data.decode('utf-8').replace('\r\n', '\n')
    begin = text.index(start)
    finish = text.index(end, begin)
    return text[begin:finish]


upstream, local, manager, destination = sys.argv[1:]
blocks = [
    ('upstream_client', extract(upstream, 'cc40610d6769363854eba0e4a2733050171b3f9a',
                                'bool WaylandClient::open()', '\nvoid WaylandClient::close()')),
    ('local_client', extract(local, '64232bceaeb43044e03eafba234c391d8ed5d048',
                             'bool WaylandClient::open()', '\nvoid WaylandClient::close()')),
    ('upstream_client', extract(upstream, 'cc40610d6769363854eba0e4a2733050171b3f9a',
                                'bool WaylandClient::process_requests() const',
                                '\nstd::shared_ptr<zwlr_screencopy_manager_v1>')),
    ('local_client', extract(local, '64232bceaeb43044e03eafba234c391d8ed5d048',
                             'bool WaylandClient::process_requests() const',
                             '\nstd::shared_ptr<zwlr_screencopy_manager_v1>')),
    ('upstream_manager', extract(manager, '778ea5db1e858db6e0c81c60afb60a2a3300e4b5',
                                 'bool LinuxControlUnitMgr::create_wl_client()',
                                 '\nint LinuxControlUnitMgr::translate_key(')),
]
generated = ''.join(f'namespace {name} {{\n{body}\n}}\n' for name, body in blocks)
Path(destination).write_text(generated, encoding='utf-8', newline='\n')
