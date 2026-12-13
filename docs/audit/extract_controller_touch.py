from pathlib import Path
import hashlib
import sys


source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if actual != 'f17428126f057b678a07a4a8c9dcdf41af683fee':
    raise SystemExit(f'Unexpected source blob for {source_path}: {actual}')
source = data.decode('utf-8')


def between(start, end):
    a = source.index(start)
    return source[a:source.index(end, a)]


methods = [
    between('bool ControllerAgent::handle_click(const ClickParam& param)', '\nbool ControllerAgent::handle_long_press('),
    between('cv::Point ControllerAgent::preproc_touch_point(const cv::Point& p)', '\nbool ControllerAgent::postproc_screenshot('),
    between('bool ControllerAgent::calc_target_image_size()', '\nvoid ControllerAgent::clear_target_image_size()'),
    between('void ControllerAgent::clear_target_image_size()', '\nbool ControllerAgent::request_uuid()'),
    between('bool ControllerAgent::set_image_target_long_side(', '\nbool ControllerAgent::set_image_target_expand('),
]
Path(output_path).write_text('\n'.join(methods), encoding='utf-8', newline='\n')
