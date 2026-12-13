from pathlib import Path
import hashlib
import sys


def extract(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    source = data.decode('utf-8')
    close_start = source.index('void WaylandClient::close()')
    close_end = source.index('\nbool WaylandClient::bind_protocol()', close_start)
    bind_start = source.index('bool WaylandClient::bind_protocol()')
    bind_end = source.index('\nbool WaylandClient::process_requests()', bind_start)
    return source[close_start:close_end] + '\n' + source[bind_start:bind_end]


upstream, local, output = sys.argv[1:]
u = extract(upstream, 'cc40610d6769363854eba0e4a2733050171b3f9a')
l = extract(local, '64232bceaeb43044e03eafba234c391d8ed5d048')
Path(output).write_text(f'namespace upstream {{\n{u}\n}}\nnamespace local {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
