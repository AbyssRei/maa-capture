from pathlib import Path
import hashlib
import sys

source = Path(sys.argv[1]).read_bytes().replace(b'\r\n', b'\n')
actual = hashlib.sha1(b'blob ' + str(len(source)).encode() + b'\0' + source).hexdigest()
expected = '35383e4c3b6c0b82f717feb6c431cfbf8fcdedd7'
if actual != expected:
    raise SystemExit(f'Unexpected manager blob: {actual}')
text = source.decode('utf-8')
start = text.index('bool Win32ControlUnitMgr::connect()')
end = text.index('\nstd::unordered_map<Win32ControlUnitMgr::ScreencapMethod', start)
Path(sys.argv[2]).write_text('namespace upstream_probe {\n' + text[start:end] + '\n}\n',
                             encoding='utf-8', newline='\n')
