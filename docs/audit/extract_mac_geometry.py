from pathlib import Path
import hashlib
import sys


def checked(path, expected):
    data = Path(path).read_bytes().replace(b'\r\n', b'\n')
    actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
    if actual != expected:
        raise SystemExit(f'Unexpected source blob for {path}: {actual}')
    return data.decode('utf-8')


capture_path, snapshot_path, output = sys.argv[1:]
capture = checked(capture_path, '258181a381310d05219a12e48ef52dc9e3f006b4')
snapshot = checked(snapshot_path, 'fa951ed6cfdb7afedaf5552ce3c335657af77cc7')
start = capture.index('if (!std::isfinite(scale)')
end = capture.index(') {', start)
condition = capture[start + 4:end]
start = snapshot.index('i.pixel_width = std::llround(r.size.width * i.scale_x);')
end = snapshot.index('\n', start)
assignment = snapshot[start:end]
Path(output).write_text(
    'bool rejects_geometry(Rect r, double scale) { return ' + condition + '; }\n'
    + 'void assign_pixels(Rect r, Info& i) { ' + assignment + ' }\n',
    encoding='utf-8', newline='\n')
