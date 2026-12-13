"""Run callback exception cases through the real Python binding and DLL.

ctypes does not promise a return value after an uncaught callback exception;
the probe records the native error but deliberately does not require a
particular error for KeyboardInterrupt or SystemExit.
"""
import contextlib
import io
import sys

from maa_capture import CustomTarget, Manager, ScreencapCallbacks, set_lib_path

set_lib_path(sys.argv[1])

for exception_type in (RuntimeError, KeyboardInterrupt, SystemExit):
    calls = [0]

    def capture():
        calls[0] += 1
        raise exception_type("injected callback exception")

    stderr = io.StringIO()
    outcomes = []
    with contextlib.redirect_stderr(stderr):
        with Manager(target=CustomTarget("audit")) as manager:
            assert manager.register_custom_unit("audit", ScreencapCallbacks(capture))
            for _ in range(5):
                result = manager.connect()
                error = manager.last_error()
                outcomes.append((result, error.code))
                assert not result
    ignored = stderr.getvalue().count("Exception ignored")
    assert calls[0] == 5
    if exception_type is RuntimeError:
        assert ignored == 0 and all(code == 13 for _, code in outcomes)
    else:
        assert ignored == 5
    print(f"{exception_type.__name__} outcomes={outcomes} ctypes_ignored={ignored}")
