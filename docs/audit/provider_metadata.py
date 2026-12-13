"""Python binding provider metadata and invalid-buffer behavior against the actual DLL."""
import sys
from maa_capture import CustomTarget, Manager, ScreencapCallbacks, provider_frame, set_lib_path

set_lib_path(sys.argv[1])
mutable = bytearray([10, 20, 30, 255])
snapshot = provider_frame(source_key="audit", data=mutable, width=1, height=1)
mutable[0] = 99
assert snapshot.image.data[0] == 10
print("python provider_frame copies mutable input")
try:
    provider_frame(source_key="audit", data=b"x", width=1, height=1, channels=4, step=4)
except ValueError:
    print("python short buffer rejected by provider_frame")
else:
    raise AssertionError("short buffer unexpectedly accepted")

def sample():
    return provider_frame(source_key="audit", data=bytes([10, 20, 30, 255]), width=1, height=1)

with Manager(target=CustomTarget("audit")) as manager:
    assert manager.register_custom_unit("audit", ScreencapCallbacks(sample))
    assert manager.connect(), manager.last_error()
    frame = manager.screencap()
    assert frame is not None and frame.image.data == bytes([10, 20, 30])
    source = frame.source
    print(f"python unit={source.coordinate_unit} space={source.coordinate_space} axis={source.axis} "
          f"valid={source.valid_fields} semantics={source.pixel_semantics} verification={source.verification}")
    assert (source.coordinate_unit, source.coordinate_space, source.axis) == (3, 2, 1)
    assert source.valid_fields == 0 and source.pixel_semantics == 2 and source.verification == 1
