from pathlib import Path
import hashlib
import sys

source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
digest = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if digest != 'f17428126f057b678a07a4a8c9dcdf41af683fee':
    raise SystemExit(f'Unexpected ControllerAgent source blob: {digest}')
source = data.decode('utf-8')
spans = [
    ('MaaCtrlId ControllerAgent::post_screencap()', '\nMaaCtrlId ControllerAgent::post_touch_down('),
    ('MaaStatus ControllerAgent::status(', '\nbool ControllerAgent::connected()'),
    ('void ControllerAgent::post_stop()', '\nbool ControllerAgent::running()'),
    ('MaaCtrlId ControllerAgent::post(Action action)', '\nbool ControllerAgent::handle_connect()'),
    ('bool ControllerAgent::handle_screencap()', '\nbool ControllerAgent::handle_start_app('),
]
Path(output_path).write_text('\n\n'.join(source[source.index(a):source.index(b, source.index(a))]
                                       for a, b in spans) + '\n', encoding='utf-8', newline='\n')
