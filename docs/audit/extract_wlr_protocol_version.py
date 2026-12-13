from pathlib import Path
import hashlib
import re
import sys

upper, local, output = sys.argv[1:]
versions = []
for path in (upper, local):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if digest != '63d56c6138e7446bea356d8141d126ffa67d23d7':
        raise SystemExit(f'Unexpected protocol blob for {path}: {digest}')
    match = re.search(rb'zwlr_screencopy_manager_v1_interface\s*=\s*\{\s*"zwlr_screencopy_manager_v1",\s*(\d+)', data)
    if not match:
        raise SystemExit(f'Cannot find screencopy interface version in {path}')
    versions.append(int(match.group(1)))
Path(output).write_text(f'constexpr unsigned upstream_wlr_version = {versions[0]};\n'
                        f'constexpr unsigned local_wlr_version = {versions[1]};\n', encoding='utf-8', newline='\n')
