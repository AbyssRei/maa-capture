from pathlib import Path
import hashlib
import sys

source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if digest != '64232bceaeb43044e03eafba234c391d8ed5d048':
    raise SystemExit(f'Unexpected WaylandClient source blob: {digest}')
source = data.decode('utf-8')
start = source.index('bool WaylandClient::process_requests() const')
end = source.index('\nstd::shared_ptr<zwlr_screencopy_manager_v1>', start)
Path(output_path).write_text(source[start:end] + '\n', encoding='utf-8', newline='\n')
