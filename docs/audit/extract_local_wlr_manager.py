from pathlib import Path
import hashlib
import sys

source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if digest != '70b4c6ba8baf279e4af8eaaf2e079ef9c5d3eeb0':
    raise SystemExit(f'Unexpected local Manager blob: {digest}')
source = data.decode('utf-8')
windows_branch = '#if defined(_WIN32)'
linux_header = '#include "maa-capture/Linux/WlrScreencap.h"'
if source.count(windows_branch) != 3 or source.count(linux_header) != 1:
    raise SystemExit('Unexpected platform-selection layout')
source = source.replace(windows_branch, '#if defined(MWS_AUDIT_WINDOWS_BUILTINS)')
source = source.replace(linux_header, '#include "wlr_manager_fake.hpp"')
Path(output_path).write_text(source, encoding='utf-8', newline='\n')
