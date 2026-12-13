from pathlib import Path
import hashlib
import sys

source_path, output_path = sys.argv[1:]
data = Path(source_path).read_bytes().replace(b'\r\n', b'\n')
actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if actual != '411ea98920c0cc33212be53546338cadbcf3cb97':
    raise SystemExit(f'Unexpected upstream source blob: {actual}')
source = data.decode('utf-8')
begin = source.index('cv::Mat image_from_sample_buffer(')
end = source.index('\nstd::optional<cv::Mat> ScreenCaptureKitScreencap::screencap()', begin)
Path(output_path).write_text(source[begin:end] + '\n', encoding='utf-8', newline='\n')
