from pathlib import Path
import hashlib
import sys

source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if digest != 'f4288432cbfab493d96c299519a758e0ae38149a':
    raise SystemExit(f'Unexpected AsyncRunner source blob: {digest}')
source = data.decode('utf-8')
names = ['working()', 'post(Item item, bool block)', 'wait(Id id) const', 'clear()']
parts = []
for name in names:
    signature = f'AsyncRunner<Item>::{name}'
    pos = source.index(signature)
    begin = source.rfind('template <typename Item>\n', 0, pos)
    end = source.index('\ntemplate <typename Item>', pos)
    parts.append(source[begin:end])
Path(output_path).write_text('\n\n'.join(parts) + '\n', encoding='utf-8', newline='\n')
