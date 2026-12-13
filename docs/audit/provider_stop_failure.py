"""Real Python binding/native Manager; stop callback deliberately raises once."""
import logging
import sys
from maa_capture import CustomTarget, Manager, ScreencapCallbacks, provider_frame, set_lib_path

set_lib_path(sys.argv[1])
logger = logging.getLogger("maa_capture._core")
records = []


class Recorder(logging.Handler):
    def emit(self, record):
        records.append(record)


handler = Recorder()
logger.addHandler(handler)
state = {"dirty": True, "stops": 0, "captures": 0}


def capture():
    state["captures"] += 1
    return provider_frame(source_key="audit", data=bytes([10, 20, 30, 255]), width=1, height=1)


def inactive():
    state["stops"] += 1
    if state["stops"] == 1:
        raise RuntimeError("injected stop failure")
    state["dirty"] = False


try:
    with Manager(target=CustomTarget("audit")) as manager:
        assert manager.register_custom_unit("audit", ScreencapCallbacks(capture, inactive=inactive))
        assert manager.connect()
        assert manager.inactive() is None
        error = manager.last_error()
        assert state["stops"] == 1 and state["dirty"] and error.code == 0
        assert any(record.exc_info and "Capture callback failed" in record.getMessage() for record in records)
        manager.inactive()
        assert state["stops"] == 1
        assert manager.connect() and manager.screencap() is not None and state["dirty"]
        print(f"python: inactive_raises logged=1 error={error.code} stop_calls={state['stops']} reconnect=1 dirty=1")
    assert not state["dirty"] and state["stops"] == 2
finally:
    logger.removeHandler(handler)
