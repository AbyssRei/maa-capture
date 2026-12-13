"""Capture the --serve fixture through the public Python binding."""
import sys

from maa_capture import Manager, WindowTarget, set_lib_path

hwnd, pid, library = int(sys.argv[1]), int(sys.argv[2]), sys.argv[3]
set_lib_path(library)
with Manager(target=WindowTarget(hwnd, 1, pid), methods=Manager.METHOD_DXGI_DESKTOP_DUP_WINDOW) as manager:
    if not manager.connect():
        raise RuntimeError(manager.last_error())
    first = manager.screencap()
    frame = manager.screencap()
    if first is None or frame is None:
        raise RuntimeError(manager.last_error())
# Both native frames and the Manager have been released by this point.
for label, captured, flags in [('first', first, 5), ('new', frame, 1)]:
    image = captured.image
    print(f'python {label}: step={image.step} bytes={len(image.data)} flags={captured.sample.flags}')
    if ((image.width, image.height, image.channels, image.step, len(image.data)) != (100, 80, 3, 300, 24000)
            or captured.sample.flags != flags or captured.source.native_id != hwnd or captured.source.process_id != pid):
        raise RuntimeError(f'{label}: unexpected layout, flags or source')
    if image.data != bytes([0, 0, 255]) * 8000:
        raise RuntimeError(f'{label}: unexpected fixture pixels')
if first.sample.session_id == 0 or frame.sample.session_id != first.sample.session_id or frame.sample.sample_id <= first.sample.sample_id:
    raise RuntimeError('unexpected sample sequence')
