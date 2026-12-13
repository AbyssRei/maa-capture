from pathlib import Path
import hashlib
import sys


def extract(path, expected, end):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected blob for {path}: {actual}')
    source = data.decode('utf-8')
    start = source.index('bool WlrScreencap::check_buffer(')
    return source[start:source.index(end, start)]


upstream, local, output = sys.argv[1:]
u = extract(upstream, '12be788298c3f384e0b1fd7c20339d0ca22609a9', '\nMAA_CTRL_UNIT_NS_END')
l = extract(local, 'da12de6a7424df4a8e1e796470735fc8a2c180e7', '\nMWS_NS_END')
Path(output).write_text(f'namespace upstream {{\n{u}\n}}\nnamespace local {{\n{l}\n}}\n',
                        encoding='utf-8', newline='\n')
