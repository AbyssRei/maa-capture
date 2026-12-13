from pathlib import Path
import hashlib
import sys

source, output = sys.argv[1:]
data = Path(source).read_bytes().replace(b'\r\n', b'\n')
actual = hashlib.sha1(b'blob ' + str(len(data)).encode() + b'\0' + data).hexdigest()
if actual != 'eee8134306aba1ebdb326d9b201da016e1694cca':
    raise SystemExit(f'Unexpected local FramePool blob: {actual}')
text = data.decode('utf-8')


def section(start, end):
    begin = text.index(start)
    return text[begin:text.index(end, begin)]


capture = section('std::optional<Image> FramePoolScreencap::capture_image()',
                  '\nstd::optional<Image> FramePoolScreencap::capture_on_worker()')
entry = section('std::optional<Image> FramePoolScreencap::capture_on_worker()',
                '    winrt::Windows::Graphics::Capture::Direct3D11CaptureFrame frame = nullptr;')
registration = section('    frame_ready_ = std::make_shared<std::atomic_bool>(false);',
                       '\n    try {\n        cap_session_ = cap_frame_pool_.CreateCaptureSession')
resize = section('bool FramePoolScreencap::check_and_handle_size_changed()',
                 '\nbool FramePoolScreencap::init_texture(')
Path(output).write_text(capture + '\n' + entry + '    return Image{};\n}\n' +
                        '\nvoid FramePoolScreencap::register_arrival()\n{\n' + registration + '\n}\n' + resize,
                        encoding='utf-8', newline='\n')
