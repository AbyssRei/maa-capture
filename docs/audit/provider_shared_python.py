"""Two serial-per-manager calls sharing one Python callback object.

Manager A's forwarding callback is paused after the real Python capture has
populated its output. Manager B then runs to completion. In the shared case A
returns failure afterward so native code never dereferences invalidated data;
the separate-object control allows A to return successfully.
"""
import gc
import sys
import threading
import weakref

from maa_capture import CustomTarget, Manager, ScreencapCallbacks, provider_frame, set_lib_path
from maa_capture._core import _CAPTURE

set_lib_path(sys.argv[1])
def capture():
    return provider_frame(source_key="audit", data=bytes([10, 20, 30, 255]), width=1, height=1)


def probe(shared):
    ready, resume = threading.Event(), threading.Event()
    observations = {}
    callbacks_a = ScreencapCallbacks(capture)
    callbacks_b = callbacks_a if shared else ScreencapCallbacks(capture)
    original_capture = callbacks_a._capture

    @_CAPTURE
    def forwarding_capture(ctx, out, error):
        result = original_capture(ctx, out, error)
        if threading.current_thread().name == "manager-a":
            observations["capture_result"] = result
            observations["buffer"] = weakref.ref(callbacks_a._pixels)
            ready.set()
            if not resume.wait(10):
                observations["timed_out"] = True
            # Do not let native code dereference the invalid shared buffer.
            return 0 if shared else result
        return result

    callbacks_a._native.screencap = forwarding_capture
    with Manager(target=CustomTarget("audit")) as a, Manager(target=CustomTarget("audit")) as b:
        assert a.register_custom_unit("audit", callbacks_a)
        assert b.register_custom_unit("audit", callbacks_b)
        thread = threading.Thread(target=lambda: observations.update(a_connect=a.connect()), name="manager-a")
        thread.start()
        try:
            assert ready.wait(10), "manager A did not enter forwarding callback"
            assert observations["capture_result"] == 1
            assert observations["buffer"]() is not None
            assert b.connect(), b.last_error()
            frame = b.screencap()
            assert frame is not None and frame.image.data == bytes([10, 20, 30])
            gc.collect()
            alive = observations["buffer"]() is not None
            print(f"shared={shared} manager_b_connect=1 first_buffer_alive_after_b={alive}")
            assert alive is not shared
        finally:
            resume.set()
            thread.join(10)
        assert not thread.is_alive() and not observations.get("timed_out")
        assert observations["a_connect"] is not shared
        if not shared:
            frame_a = a.screencap()
            assert frame_a is not None and frame_a.image.data == bytes([10, 20, 30])


probe(shared=False)
probe(shared=True)
print("PASS: shared callback freed the first buffer; no stale pointer dereferenced")
