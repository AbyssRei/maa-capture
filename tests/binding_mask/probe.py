import sys
from maa_capture import CaptureOptions, Manager, MonitorTarget

key, method, count = sys.argv[1:]
with Manager(CaptureOptions(target=MonitorTarget(key), methods=int(method))) as manager:
    if not manager.connect():
        raise RuntimeError(manager.last_error())
    for _ in range(int(count)):
        sample = manager.screencap().sample
        print("MASK", sample.session_id, sample.sample_id, int(sample.protected_content_status))
