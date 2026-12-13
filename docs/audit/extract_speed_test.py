from pathlib import Path
import hashlib
import sys

source = Path(sys.argv[1]).read_bytes()
expected = '35383e4c3b6c0b82f717feb6c431cfbf8fcdedd7'
actual = hashlib.sha1(b'blob ' + str(len(source)).encode() + b'\0' + source).hexdigest()
if actual != expected:
    raise SystemExit(f'Unexpected manager blob {actual}')
text = source.decode('utf-8')
start_marker = 'std::shared_ptr<ScreencapBase>\n    Win32ControlUnitMgr::speed_test('
end_marker = '\nbool Win32ControlUnitMgr::connected() const'
start = text.index(start_marker)
end = text.index(end_marker, start)
body = text[start:end]
header = '#include "audit_manager.hpp"\n#include "MaaUtils/Logger.h"\nnamespace upstream_audit {\n'
Path(sys.argv[2]).write_text(header + body + '\n}\n', encoding='utf-8', newline='\n')
