#!/usr/bin/env python3
"""Real PipeWire protocol regressions. Run inside dbus-run-session.

Arguments: absolute producer executable, isolated library, Python binding directory.
Every scenario retains its private runtime directory and child logs under /tmp.
"""
import ctypes as C
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time

if not __debug__:
    raise SystemExit("protocol checks require assertions")
if len(sys.argv) != 4 or not all(Path(p).is_absolute() for p in sys.argv[1:]):
    raise SystemExit("usage: regression.py ABS_PRODUCER ABS_LIBRARY ABS_BINDINGS")
PRODUCER, LIBRARY, BINDINGS = sys.argv[1:]
if not os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
    raise SystemExit("run with dbus-run-session -- python3 -B ...")
sys.path.insert(0, BINDINGS)
os.environ["MAA_WS_LIB"] = LIBRARY
from maa_capture import _ffi as F, _loader
from maa_capture._core import _new

# Raw ABI constants: the generated ctypes module only exports layouts.
TARGET_PIPEWIRE, PLATFORM_LINUX, SCOPE_SOURCE = 3, 4, 4
METHOD_PIPEWIRE = 1 << 6
POLICY_FRESH_ONLY, POLICY_DIAGNOSTICS = 8, 16
NEW, REUSED, CONNECT_PENDING = 1, 2, 4
LAYOUT_CHANGED, TARGET_CHANGED, CAPTURE_FAILED = 8, 9, 13
CANCELLED, DEADLINE_EXCEEDED, STALE = 15, 16, 17

lib = _loader.load()
assert lib.MaaWSGetAbiVersion() == 4
assert lib.MaaWSManagerGetAvailableMethods() & METHOD_PIPEWIRE


def wait_until(predicate, description, timeout=6):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        result = predicate()
        if result:
            return result
        time.sleep(0.02)
    raise AssertionError("timed out waiting for " + description)


class Scenario:
    def __init__(self, name):
        self.name = name
        self.directory = Path(tempfile.mkdtemp(prefix="maa-pipewire-" + name + "-"))
        print("SCENARIO", name, "logs:", self.directory, flush=True)
        self.env = os.environ.copy()
        self.env.update(XDG_RUNTIME_DIR=str(self.directory), PIPEWIRE_RUNTIME_DIR=str(self.directory),
                        PIPEWIRE_REMOTE="pipewire-0", XDG_STATE_HOME=str(self.directory / "state"),
                        XDG_CONFIG_HOME=str(self.directory / "config"),
                        XDG_CACHE_HOME=str(self.directory / "cache"))
        self.env.pop("DISPLAY", None)
        self.env.pop("WAYLAND_DISPLAY", None)
        self.children = []
        self.manager = None
        # The in-process native client must target the same private socket as the children.
        for key in ("XDG_RUNTIME_DIR", "PIPEWIRE_RUNTIME_DIR", "PIPEWIRE_REMOTE"):
            os.environ[key] = self.env[key]
        self.worker = None

    def start(self, name, args):
        log = (self.directory / (name + ".log")).open("wb")
        try:
            child = subprocess.Popen(args, cwd=self.directory, env=self.env, stdout=log,
                                     stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL)
        finally:
            log.close()
        self.children.append(child)
        return child

    def lines(self):
        path = self.directory / "producer.log"
        return path.read_text(errors="replace").splitlines() if path.exists() else []

    def alive(self, child):
        assert child.poll() is None, f"child exited {child.returncode}; logs: {self.directory}"
        return True

    def graph(self):
        output = subprocess.check_output(["pw-dump"], env=self.env, timeout=3,
                                         stderr=subprocess.STDOUT)
        (self.directory / "graph.json").write_bytes(output)
        return json.loads(output)

    def setup(self, fresh=False, age=0, timeout=0, wrong_order=False):
        self.daemon = self.start("pipewire", ["pipewire"])
        wait_until(lambda: self.alive(self.daemon) and (self.directory / "pipewire-0").exists(),
                   "private PipeWire socket")
        self.policy = self.start("wireplumber", ["wireplumber", "-p", "policy"])
        def policy_ready():
            self.alive(self.policy)
            try:
                return "wireplumber" in json.dumps(self.graph()).lower()
            except (subprocess.SubprocessError, json.JSONDecodeError):
                return False
        wait_until(policy_ready, "WirePlumber policy")
        if wrong_order:
            (self.directory / "wrong-order").touch()
        self.producer = self.start("producer", [PRODUCER])
        def target():
            self.alive(self.producer)
            return next((int(line.split("=")[1]) for line in self.lines()
                         if line.startswith("target=")), None)
        self.node = wait_until(target, "producer node")
        options = _new(F.MaaWSCaptureOptions)
        target = options.target
        target.struct_size = C.sizeof(target)
        target.type, target.platform, target.scope = TARGET_PIPEWIRE, PLATFORM_LINUX, SCOPE_SOURCE
        target.node_id, target.pipewire_fd = self.node, -1
        options.methods = METHOD_PIPEWIRE
        options.policy.flags = POLICY_DIAGNOSTICS | (POLICY_FRESH_ONLY if fresh else 0)
        options.policy.max_sample_age_ns = age
        options.policy.capture_timeout_ns = timeout
        error = _new(F.MaaWSError)
        self.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        assert self.manager, (error.code, error.message)
        assert lib.MaaWSManagerConnect(self.manager), self.error()
        def active_link():
            return any(x.get("type") == "PipeWire:Interface:Link" and
                       x.get("info", {}).get("output-node-id") == self.node and
                       x["info"].get("state") == "active" for x in self.graph())
        wait_until(active_link, "active producer link")

    def error(self):
        error = _new(F.MaaWSError)
        lib.MaaWSManagerGetLastError(self.manager, C.byref(error))
        return error.code, bytes(error.message).decode(errors="replace")

    def capture(self):
        frame = C.c_void_p()
        started = time.monotonic()
        ok = lib.MaaWSManagerScreencap(self.manager, C.byref(frame))
        elapsed = time.monotonic() - started
        if not ok:
            assert not frame.value
            result = {"error": self.error(), "elapsed": elapsed}
        else:
            assert frame.value
            try:
                image = _new(F.MaaWSImageView)
                info = _new(F.MaaWSFrameInfo)
                sample = _new(F.MaaWSFrameSampleInfo)
                assert lib.MaaWSFrameGetImage(frame, C.byref(image))
                assert lib.MaaWSFrameGetInfo(frame, C.byref(info))
                assert lib.MaaWSFrameGetSampleInfo(frame, C.byref(sample))
                assert info.method == METHOD_PIPEWIRE and image.channels == 3
                assert info.timestamp_ns == sample.sampled_at_ns
                assert sample.native_sampled_at_ns == sample.native_clock == 0
                assert info.source_key == f"pipewire:node:{self.node}".encode()
                assert image.data_size == image.width * image.height * 3
                pixels = C.string_at(image.data, image.data_size)
                seq = pixels[1] ^ 90
                assert seq > 0
                result = dict(size=(image.width, image.height), seq=seq,
                              sample_id=sample.sample_id, sampled=sample.sampled_at_ns,
                              session=sample.session_id, delivered=sample.delivered_at_ns, frame_id=info.frame_id, flags=sample.flags, elapsed=elapsed)
            finally:
                lib.MaaWSFrameDestroy(frame)
        print(self.name, result, flush=True)
        with (self.directory / "captures.log").open("a", encoding="utf-8") as log:
            print(result, file=log)
        if ok:
            result["pixels"] = pixels  # Retain for byte-exact replay checks, not the logs.
        return result

    def async_capture(self):
        result = []
        def run():
            try:
                result.append(self.capture())
            except BaseException as exc:
                result.append(exc)
        thread = threading.Thread(target=run, daemon=True)
        self.worker = thread
        thread.start()
        time.sleep(0.25)
        assert thread.is_alive(), "capture was not pending"
        return thread, result

    def finish_capture(self, pending):
        thread, results = pending
        thread.join(8)
        assert not thread.is_alive(), "capture did not unblock"
        assert len(results) == 1
        if isinstance(results[0], BaseException):
            raise results[0]
        return results[0]

    def event(self, event):
        if event == "remove":
            self.producer.terminate()
            self.producer.wait(timeout=4)
            wait_until(lambda: not any(x.get("id") == self.node and
                       x.get("type") == "PipeWire:Interface:Node" for x in self.graph()),
                       "producer removal")
        elif event == "server":
            self.daemon.terminate()
            self.daemon.wait(timeout=4)
        else:
            (self.directory / event).touch()
            expected = {"switch": "format=RGBA 64x48", "resize": "format=BGRA 96x54",
                        "restore": "format=BGRA 64x48", "limited": "format=BGRA 64x48"}[event]
            def negotiated():
                self.alive(self.producer)
                lines = self.lines()
                return (lines[-2] == expected and lines[-1].startswith("state=streaming") and
                        (event != "limited" or lines[-3] == "range=2"))
            wait_until(negotiated, "renegotiated " + event)
        time.sleep(0.3)

    def feed(self):
        (self.directory / "feed").touch()

    def close(self):
        if self.worker:
            self.worker.join()
        if self.manager:
            lib.MaaWSManagerDestroy(self.manager)
            self.manager = None
        for child in reversed(self.children):
            if child.poll() is None:
                child.terminate()
        for child in reversed(self.children):
            try:
                child.wait(timeout=4)
            except subprocess.TimeoutExpired:
                child.kill()
                child.wait(timeout=4)


class PixelMismatch(AssertionError):
    pass


def success(frame, size=(64, 48), source_format="BGRA"):
    assert "error" not in frame, frame
    assert frame["size"] == size and frame["sample_id"] and frame["sampled"] and frame["session"]
    seq = frame["seq"]
    assert source_format in ("BGRA", "RGBA")
    # Producer writes [seq, seq ^ 0x5a, index % 251, alpha]. SDK output is BGR.
    expected = bytearray()
    for i in range(size[0] * size[1]):
        outer = (seq, i % 251) if source_format == "BGRA" else (i % 251, seq)
        expected.extend((outer[0], seq ^ 0x5a, outer[1]))
    if frame["pixels"] != expected:
        raise PixelMismatch(f"{source_format} -> BGR mismatch for frame {seq}")


def failure(frame, codes=None):
    assert "error" in frame, frame
    if codes is not None:
        assert frame["error"][0] in codes, frame


def reused(first, second):
    success(second)
    assert second["pixels"] == first["pixels"], "replay pixels changed"
    assert second["flags"] == REUSED
    assert (second["sample_id"], second["sampled"], second["session"]) == \
           (first["sample_id"], first["sampled"], first["session"])
    assert second["seq"] == first["seq"]


def run(name, body, **kwargs):
    scenario = Scenario(name)
    try:
        scenario.setup(**kwargs)
        body(scenario)
    finally:
        scenario.close()


def recovery(s, before, size=(64, 48), source_format="BGRA"):
    s.feed()
    frame = s.capture()
    success(frame, size, source_format)
    assert frame["flags"] == NEW and frame["sample_id"] == before["sample_id"] + 1 and frame["seq"] > before["seq"], frame


def silence(s, mode):
    first = s.capture()
    if mode == "fresh":
        # connect already took the only frame, before the first capture operation.
        failure(first, (STALE,))
        recovery(s, dict(sample_id=1, seq=1))
        return
    success(first)
    assert first["flags"] == (NEW | CONNECT_PENDING) and first["seq"] == 1
    if mode == "age":
        time.sleep(1.6)
    second = s.capture()
    assert len([line for line in s.lines() if line.startswith("TX ")]) == 1
    assert second["elapsed"] >= 2.5, second
    if mode == "normal":
        reused(first, second)
        assert second["flags"] == REUSED and second["frame_id"] == first["frame_id"] + 1
        assert second["delivered"] > first["delivered"]
    else:
        failure(second, (STALE,))
    recovery(s, first)


def transition(s, event, phase):
    if phase != "first-pending":
        success(s.capture())
    request = s.async_capture() if phase == "waiting" else None
    s.event(event)
    result = s.finish_capture(request) if request else s.capture()
    failure(result, (TARGET_CHANGED,) if event == "server" else (LAYOUT_CHANGED, TARGET_CHANGED))
    if request:
        assert result["elapsed"] < 2.5, result
    if event in ("switch", "resize"):
        recovery(s, dict(sample_id=1, seq=1), (96, 54) if event == "resize" else (64, 48),
                 "RGBA" if event == "switch" else "BGRA")


def interruption(s, cancel):
    success(s.capture())
    if cancel:
        handle = lib.MaaWSManagerGetCancellationHandle(s.manager)
        assert handle
        try:
            request = s.async_capture()
            assert lib.MaaWSCancelRequest(handle)
            result = s.finish_capture(request)
        finally:
            lib.MaaWSCancelHandleDestroy(handle)
    else:
        result = s.capture()
    failure(result, (CANCELLED,) if cancel else (DEADLINE_EXCEEDED,))
    assert result["elapsed"] < 2.5, result


def consecutive(s):
    first = s.capture()
    success(first)
    for _ in range(3):
        reused(first, s.capture())
    failure(s.capture(), (CAPTURE_FAILED,))
    recovery(s, first)


for mode, kwargs in (("normal", {}), ("fresh", {"fresh": True}),
                     ("age", {"age": 4_000_000_000}), ("short", {"age": 1_000_000_000})):
    run(mode, lambda s: silence(s, mode), **kwargs)
for event in ("switch", "resize", "remove", "server"):
    for phase in ("before-request", "waiting", "first-pending"):
        run(event + "-" + phase, lambda s: transition(s, event, phase))


def cycle(s):
    s.event("switch")
    s.event("restore")
    failure(s.capture(), (LAYOUT_CHANGED,))
    recovery(s, dict(sample_id=1, seq=1))


def color_only(s):
    first = s.capture()
    success(first)
    s.event("limited")
    recovery(s, first)


def wrong_channels(s):
    frame = s.capture()
    assert frame.get("seq") == 1
    try:
        success(frame)
    except PixelMismatch:
        success(frame, source_format="RGBA")  # Confirm an exact reversal, not arbitrary corruption.
        return
    raise AssertionError("reversed BGRA channels escaped the pixel check")


run("wrong-order-control", wrong_channels, wrong_order=True)
run("color-only", color_only)
run("format-cycle", cycle)
run("deadline", lambda s: interruption(s, False), timeout=200_000_000)
run("cancel", lambda s: interruption(s, True))
run("consecutive", consecutive)
print("All PipeWire protocol scenarios passed", flush=True)
