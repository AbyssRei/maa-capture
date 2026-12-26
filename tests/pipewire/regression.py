#!/usr/bin/env python3
"""Real PipeWire protocol regressions. Run inside dbus-run-session.

Arguments: absolute producer executable, isolated library, Python binding directory.
Every scenario retains its private runtime directory and child logs under /tmp.
"""
import ctypes as C
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import threading
import time

from diagnostics import bounded_log

# Raw ABI constants: the generated ctypes module only exports layouts.
TARGET_PIPEWIRE, PLATFORM_LINUX, SCOPE_SOURCE = 3, 4, 4
METHOD_PIPEWIRE = 1 << 6
POLICY_FRESH_ONLY, POLICY_DIAGNOSTICS = 8, 16
NEW, REUSED, CONNECT_PENDING = 1, 2, 4
LAYOUT_CHANGED, TARGET_CHANGED, CAPTURE_FAILED = 8, 9, 13
CANCELLED, DEADLINE_EXCEEDED, STALE = 15, 16, 17

def client_ids(graph, pid):
    return {item["id"] for item in graph if item["type"] == "PipeWire:Interface:Client"
            and str(item["info"]["props"].get("pipewire.sec.pid")) == str(pid)}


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
        self.directory = Path(sys.argv[5])
        self.env = os.environ.copy()
        self.children = []
        self.manager = None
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
        if not path.exists():
            return []
        # Never infer a frame count from a truncated log.
        with path.open("rb") as log:
            data = log.read(64 * 1024 + 1)
        if len(data) > 64 * 1024:
            raise RuntimeError("producer control log exceeded 64 KiB")
        return data.decode(errors="replace").splitlines()

    def alive(self, child):
        assert child.poll() is None, f"child exited {child.returncode}; logs: {self.directory}"
        return True

    def graph(self):
        with (self.directory / "dump.log").open("ab") as log, tempfile.TemporaryFile() as output:
            subprocess.run(["pw-dump"], env=self.env, timeout=3, stdout=output, stderr=log, check=True)
            output.seek(0)
            graph = json.load(output)
        assert any(x["type"] == "PipeWire:Interface:Core" and
                   str(x["info"]["props"].get("application.process.id")) == str(self.daemon.pid)
                   for x in graph), "unexpected PipeWire server"
        # Do not persist environment, machine identifiers or arbitrary metadata.
        summary = []
        for item in graph:
            info = item.get("info") or {}
            row = {k: info[k] for k in ("state", "input-node-id", "output-node-id") if k in info}
            row.update(id=item["id"], type=item["type"])
            summary.append(row)
        (self.directory / "graph.json").write_text(json.dumps(summary, indent=2))
        return graph

    def setup(self, fresh=False, age=0, timeout=0, wrong_order=False, fd_case=None):
        self.daemon = self.start("pipewire", ["pipewire"])
        wait_until(lambda: self.alive(self.daemon) and (self.directory / "pipewire-0").is_socket(),
                   "private PipeWire socket")
        self.policy = self.start("wireplumber", ["wireplumber", "-p", "policy"])
        def policy_ready():
            self.alive(self.policy)
            try:
                graph = self.graph()
                clients = client_ids(graph, self.policy.pid)
                return any(x["type"] == "PipeWire:Interface:Metadata" and
                           x.get("props", {}).get("metadata.name") == "sm-settings" and
                           x["props"].get("client.id") in clients for x in graph)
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
        if fd_case:
            self.fd_options = options
            self.fd_case = fd_case
            return
        error = _new(F.MaaWSError)
        self.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        assert self.manager, (error.code, error.message)
        assert lib.MaaWSManagerConnect(self.manager), self.error()
        self.verify_link()

    def verify_link(self):
        def active_link():
            self.alive(self.policy)
            self.alive(self.producer)
            graph = self.graph()
            nodes = {x["id"]: x["info"]["props"].get("client.id") for x in graph
                     if x["type"] == "PipeWire:Interface:Node"}
            assert nodes.get(self.node) in client_ids(graph, self.producer.pid), "unexpected video producer"
            receivers = client_ids(graph, os.getpid())
            return any(x["type"] == "PipeWire:Interface:Link" and
                       x["info"]["output-node-id"] == self.node and
                       nodes.get(x["info"]["input-node-id"]) in receivers and
                       x["info"]["state"] == "active" for x in graph)
        self.active_link = active_link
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
            result = {"error": self.error(), "elapsed": elapsed,
                      "children": [c.poll() for c in self.children]}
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
        previous = lib.mws_test_pw_waits()
        thread.start()
        wait_until(lambda: lib.mws_test_pw_waits() != previous or not thread.is_alive(),
                   "native frame wait", timeout=2)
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
        count = lib.mws_test_pw_disconnects if event == "server" else lib.mws_test_pw_formats
        previous = count()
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
        wait_until(lambda: count() != previous, "receiver observed " + event)
        if event not in ("remove", "server"):
            wait_until(self.active_link, "active link after " + event)

    def feed(self):
        self.alive(self.producer)
        self.alive(self.policy)
        (self.directory / "feed").touch()

    def close(self):
        if self.worker:
            self.worker.join(2)
            if self.worker.is_alive():
                raise TimeoutError("capture still running; supervisor must stop this process group")
        if self.children and self.children[0].poll() is None and sys.exc_info()[0] is not None:
            try:
                self.graph()
            except Exception as exc:
                print("last graph unavailable:", exc, flush=True)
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


def fd_ownership(s):
    # Real connected sockets, not desktop Portal grants. Never let a fallback
    # to the default daemon satisfy a successful FD capture.
    import errno
    import resource
    import socket

    def identity(fd):
        try:
            return os.fstat(fd).st_ino
        except OSError as exc:
            if exc.errno != errno.EBADF:
                raise
            return None

    def copies(token):
        return {int(fd) for fd in os.listdir('/proc/self/fd') if identity(int(fd)) == token}

    def create():
        error = _new(F.MaaWSError)
        s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        return error

    def destroy():
        lib.MaaWSManagerDestroy(s.manager)
        s.manager = None

    def exhausted():
        assert not lib.MaaWSManagerConnect(s.manager) and s.error()[0] == 2, s.error()

    case, options = s.fd_case, s.fd_options
    # A silent peer gives a deterministic post-transfer timeout. A missing
    # node on a real daemon can be rerouted by the session manager instead.
    pair = socket.socketpair() if case == 'timeout' else (socket.socket(socket.AF_UNIX), socket.socket(socket.AF_UNIX))
    with pair[0] as original, pair[1] as other:
        if case != 'timeout':
            original.connect(str(s.directory / 'pipewire-0'))
        fd = options.target.pipewire_fd = original.fileno()
        token = identity(fd)
        assert token and copies(token) == {fd}
        if case == 'errors':
            soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
            try:
                # Keep the F_DUPFD_CLOEXEC lower bound (3) legal but occupied.
                assert identity(3) is not None
                resource.setrlimit(resource.RLIMIT_NOFILE, (4, hard))
                error = create()
            finally:
                resource.setrlimit(resource.RLIMIT_NOFILE, (soft, hard))
            assert not s.manager and error.native_code == errno.EMFILE and error.stage == 1
            assert copies(token) == {fd}
            original.close()
            error = create()
            assert not s.manager and (error.code, error.stage, error.native_code) == (1, 1, errno.EBADF)
            assert error.method == METHOD_PIPEWIRE and error.native_domain == b'errno'
            return
        if case == 'rollback':
            options.policy.connect_timeout_ns = 1  # expires before candidate preparation
        if case == 'timeout':
            options.policy.connect_timeout_ns = 250_000_000
        error = create()
        assert s.manager, (error.code, error.message)
        owned = copies(token) - {fd}
        assert len(owned) == 1 and identity(fd) == token, (case, owned)
        duplicate, = owned
        assert not os.get_inheritable(duplicate)
        if case == 'destroy':
            destroy()
        elif case == 'inactive':
            lib.MaaWSManagerInactive(s.manager)
            assert copies(token) == {fd}
            lib.MaaWSManagerInactive(s.manager)
            exhausted()
            destroy()
        elif case in ('rollback', 'timeout'):
            assert not lib.MaaWSManagerConnect(s.manager), case
            assert s.error()[0] == DEADLINE_EXCEEDED, s.error()
            if case == 'timeout':
                assert other.recv(1, socket.MSG_DONTWAIT), 'PipeWire never used the duplicate'
            assert copies(token) == {fd}
            exhausted()
            destroy()
        else:
            os.environ['PIPEWIRE_REMOTE'] = 'no-fallback-daemon'
            if case == 'reuse':
                original.close()
                os.dup2(other.fileno(), fd)
            try:
                assert lib.MaaWSManagerConnect(s.manager), s.error()
                s.verify_link()
                success(s.capture())
                lib.MaaWSManagerInactive(s.manager)
                exhausted()
                destroy()
                if case == 'reuse':
                    assert identity(fd) == identity(other.fileno()) and not copies(token)
                    return
            finally:
                if case == 'reuse' and identity(fd) == identity(other.fileno()):
                    os.close(fd)
        assert copies(token) == {fd}


def scenarios():
    for mode, kwargs in (("normal", {}), ("fresh", {"fresh": True}),
                         ("age", {"age": 4_000_000_000}), ("short", {"age": 1_000_000_000})):
        yield mode, silence, (mode,), kwargs
    for event in ("switch", "resize", "remove", "server"):
        for phase in ("before-request", "waiting", "first-pending"):
            yield event + "-" + phase, transition, (event, phase), {}
    yield "wrong-order-control", wrong_channels, (), {"wrong_order": True}
    yield "color-only", color_only, (), {}
    yield "format-cycle", cycle, (), {}
    yield "deadline", interruption, (False,), {"timeout": 200_000_000}
    yield "cancel", interruption, (True,), {}
    yield "consecutive", consecutive, (), {}
    for case in ('errors', 'destroy', 'inactive', 'rollback', 'timeout', 'keep', 'reuse'):
        yield 'fd-' + case, fd_ownership, (), {'fd_case': case}


def supervise(name, directory):
    directory.mkdir(mode=0o700)
    if len(os.fsencode(directory / "pipewire-0.lock")) >= 108:
        raise ValueError("PipeWire socket path too long")
    env = {k: v for k, v in os.environ.items() if not k.startswith(("PIPEWIRE_", "WIREPLUMBER_", "SPA_"))
           and k not in ("DISPLAY", "WAYLAND_DISPLAY")}
    env.update(XDG_RUNTIME_DIR=str(directory), PIPEWIRE_RUNTIME_DIR=str(directory),
               PIPEWIRE_REMOTE="pipewire-0", XDG_STATE_HOME=str(directory / "state"),
               XDG_CONFIG_HOME=str(directory / "config"), XDG_CACHE_HOME=str(directory / "cache"))
    with (directory / "scenario.log").open("wb") as log:
        child = subprocess.Popen([sys.executable, "-Bu", *sys.argv, name, str(directory)],
                                 env=env, start_new_session=True, stdout=log, stderr=subprocess.STDOUT)
        try:
            status = child.wait(timeout=35)
        finally:
            # A stuck native call must never race Manager destruction. Only this
            # scenario's private process group is targeted, including on crash.
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            child.wait(timeout=3)
            try:
                with (directory / "scenario.log").open("rb") as source:
                    sys.stdout.buffer.write(bounded_log(source, 64 * 1024))
                    sys.stdout.buffer.flush()
            except OSError as exc:
                print(f"Cannot read scenario log: {exc}", file=sys.stderr)
    if status:
        raise RuntimeError(f"{name} exited {status}")


if sys.argv[1:] == ["--list-scenarios"]:
    for name, *_ in scenarios():
        print(name)
    sys.exit(0)


if not __debug__:
    raise SystemExit("protocol checks require assertions")
if len(sys.argv) not in (4, 6) or not all(Path(p).is_absolute() for p in sys.argv[1:4]):
    raise SystemExit("usage: regression.py ABS_PRODUCER ABS_LIBRARY ABS_BINDINGS")
PRODUCER, LIBRARY, BINDINGS = sys.argv[1:4]
if not os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
    raise SystemExit("run with dbus-run-session -- python3 -B ...")
sys.path.insert(0, BINDINGS)
os.environ["MAA_WS_LIB"] = LIBRARY
from maa_capture import _ffi as F, _loader
from maa_capture._core import _new

cases = {}
for name, body, args, kwargs in scenarios():
    if name in cases:
        raise RuntimeError(f"duplicate scenario: {name}")
    cases[name] = body, args, kwargs
if len(sys.argv) == 6:
    import resource
    # Bound individual on-disk logs, including descendants, before starting PipeWire.
    soft, hard = resource.getrlimit(resource.RLIMIT_FSIZE)
    limit = 4 * 1024 * 1024
    resource.setrlimit(resource.RLIMIT_FSIZE, (limit if soft == resource.RLIM_INFINITY else min(soft, limit), hard))
    name = sys.argv[4]
    body, args, kwargs = cases[name]
    lib = _loader.load()
    assert lib.MaaWSGetAbiVersion() == 4
    assert lib.MaaWSManagerGetAvailableMethods() & METHOD_PIPEWIRE
    scenario = Scenario(name)
    try:
        print("phase=setup")
        scenario.setup(**kwargs)
        print("phase=capture")
        body(scenario, *args)
    finally:
        print("phase=cleanup")
        scenario.close()
else:
    def interrupted(signum, _frame):
        raise SystemExit(128 + signum)

    signal.signal(signal.SIGTERM, interrupted)
    root = Path(tempfile.mkdtemp(prefix="pwt-", dir="/tmp"))
    if os.environ.get("MWS_PW_REPORT"):
        report = Path(os.environ["MWS_PW_REPORT"])
        report.mkdir(parents=True, exist_ok=True)
        (report / "runtime.txt").write_text(str(root))
    print("Protocol logs:", root, flush=True)
    assert len(cases) == 29, "unexpected protocol scenario count"
    for name in cases:
        if os.environ.get("MWS_PW_REPORT"):
            (report / "current.txt").write_text(name)
        print("SCENARIO", name, flush=True)
        supervise(name, root / name)
        if os.environ.get("MWS_PW_REPORT"):
            with (report / "passed.txt").open("a") as passed:
                print(name, file=passed)
        print("PASSED", name, flush=True)
    print("All PipeWire protocol scenarios passed", flush=True)
