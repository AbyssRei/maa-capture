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


read = between('cv::Mat ControllerAgent::cached_image() const', '\nstd::string ControllerAgent::cached_shell_output() const')
write = between('bool ControllerAgent::postproc_screenshot(const cv::Mat& raw)', '\nbool ControllerAgent::calc_target_image_size()')
Path(output_path).write_text(read + '\n' + write, encoding='utf-8', newline='\n')
