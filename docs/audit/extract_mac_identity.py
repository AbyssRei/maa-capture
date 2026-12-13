from pathlib import Path
import hashlib
import sys


source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if actual != 'fa951ed6cfdb7afedaf5552ce3c335657af77cc7':
    raise SystemExit(f'Unexpected source blob for {source_path}: {actual}')
source = data.decode('utf-8')
start = source.index('                const uint64_t birth=')
end = source.index('                // Reject every mixed-scale intersection', start)
body = source[start:end]
Path(output_path).write_text(
    'bool check_identity(const Target& t, uint64_t pid, const Process& process, uint64_t& identity, MaaWSError& e) {\n'
    + body + '    return true;\n}\n', encoding='utf-8', newline='\n')
