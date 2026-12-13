from pathlib import Path
import hashlib
import sys

source, destination = sys.argv[1:]
data = Path(source).read_bytes().replace(b'\r\n', b'\n')
actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if actual != 'd0229fb46f83c3a1c3a095d0921a0ba99b2450dc':
    raise SystemExit(f'Unexpected upstream blob: {actual}')
text = data.decode('utf-8')
methods = []
for start, end in [
    ('void PseudoMinimizeHelper::stop()', '\nvoid PseudoMinimizeHelper::ensure_not_minimized()'),
    ('void PseudoMinimizeHelper::ensure_not_minimized()', '\nvoid PseudoMinimizeHelper::monitor_thread_func()'),
    ('void PseudoMinimizeHelper::apply_pseudo_minimize()', '\nvoid PseudoMinimizeHelper::revert_pseudo_minimize()'),
    ('void PseudoMinimizeHelper::revert_pseudo_minimize()', '\nMAA_CTRL_UNIT_NS_END'),
]:
    begin = text.index(start)
    methods.append(text[begin:text.index(end, begin)])
monitor_start = text.index('        if (pseudo_minimized_ && GetForegroundWindow() == hwnd_) {')
monitor_end = text.index('\n        }', monitor_start) + len('\n        }')
methods.append('void PseudoMinimizeHelper::monitor_once()\n{\n' + text[monitor_start:monitor_end] + '\n}')
Path(destination).write_text('\n'.join(methods), encoding='utf-8', newline='\n')
