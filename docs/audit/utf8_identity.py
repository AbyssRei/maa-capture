"""Actual Python binding and native DLL; inspect key conversion and controls."""
import sys
from maa_capture import CustomTarget, Manager, ScreencapCallbacks, provider_frame, set_lib_path

set_lib_path(sys.argv[1])
try:
    Manager(target=CustomTarget("\ud800"))
except UnicodeEncodeError:
    print("invalid_surrogate=UnicodeEncodeError")
else:
    raise AssertionError("invalid surrogate accepted")

for key in ("\ufffd", "\U0001f600"):
    with Manager(target=CustomTarget(key)) as manager:
        frame = provider_frame(source_key=key, data=bytes([10, 20, 30, 255]), width=1, height=1)
        assert manager.register_custom_unit(key, ScreencapCallbacks(lambda: frame))
        assert manager.connect()
        returned = manager.screencap()
        assert returned is not None and returned.source.source_key == key
        print(f"valid={key!a} returned={returned.source.source_key!a}")

with Manager(target=CustomTarget("audit")) as manager:
    try:
        manager.register_custom_unit("audit\0suffix", ScreencapCallbacks(lambda: None))
    except ValueError:
        print("embedded_nul=ValueError")
    else:
        raise AssertionError("embedded NUL unexpectedly accepted")
