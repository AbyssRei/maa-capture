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
POLICY_FRESH_ONLY, POLICY_DIAGNOSTICS, POLICY_CACHE = 8, 16, 32
TIMEOUT = 11
NEW, REUSED, CONNECT_PENDING = 1, 2, 4
LAYOUT_CHANGED, TARGET_CHANGED, CAPTURE_FAILED = 8, 9, 13
SOURCE_MISMATCH = 7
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

    def start(self, name, args, stdin=subprocess.DEVNULL):
        log = (self.directory / (name + ".log")).open("wb")
        try:
            child = subprocess.Popen(args, cwd=self.directory, env=self.env, stdout=log,
                                     stderr=subprocess.STDOUT, stdin=stdin)
        finally:
            log.close()
        self.children.append(child)
        return child

    def lines(self, name='producer'):
        path = self.directory / (name + '.log')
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

    def setup(self, fresh=False, age=0, timeout=0, wrong_order=False, fd_case=None, identity_case=None, cache=False):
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
        if cache:
            options.policy.flags |= POLICY_CACHE
        options.policy.max_sample_age_ns = age
        options.policy.capture_timeout_ns = timeout
        if identity_case:
            self.identity_options = options
            return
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
            for item in graph:
                if item['type'] != 'PipeWire:Interface:Link':
                    continue
                info = item['info']
                if (info['output-node-id'] == self.node and nodes.get(info['input-node-id']) in receivers
                        and info['state'] == 'active'):
                    return link_event(item['id'], self.node, info['input-node-id'])
            return None
        self.active_link = active_link
        return wait_until(active_link, "active producer link")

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
                assert sample.protected_content_status == sample.reserved2 == 0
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


def invalidation_then_idle(s, event):
    first = s.capture()
    success(first)
    pending = s.async_capture()
    if event == 'pause':
        paused, resumed = lib.mws_test_pw_pauses(), lib.mws_test_pw_resumes()
        (s.directory / 'phase1').touch()
        wait_until(lambda: lib.mws_test_pw_pauses() > paused, 'pause during wait')
        (s.directory / 'phase2').touch()
        wait_until(lambda: lib.mws_test_pw_resumes() > resumed and s.active_link(), 'restored route')
    else:
        s.event(event)
    failure(s.finish_capture(pending), (LAYOUT_CHANGED,))
    idle = s.capture()
    failure(idle, (TIMEOUT,))
    assert idle['elapsed'] >= 2.5 and s.active_link()
    recovery(s, first, (96, 54) if event == 'resize' else (64, 48), 'RGBA' if event == 'switch' else 'BGRA')


def no_first(s):
    (s.directory / 'hold-first').touch()
    error = _new(F.MaaWSError)
    s.manager = lib.MaaWSManagerCreate(C.byref(s.identity_options), C.byref(error))
    assert s.manager, (error.code, error.message)
    results = start_first_wait(s)
    s.worker.join(8)
    assert results == [False], results
    assert lib.MaaWSManagerGetLastError(s.manager, C.byref(error))
    assert (error.code, error.stage) == (TIMEOUT, 3), s.error()
    assert not any(line.startswith('TX ') for line in s.lines())
    failure(s.capture(), (2,))
    s.feed()
    assert lib.MaaWSManagerConnect(s.manager), s.error()
    print('reconnected:', s.verify_link(), flush=True)
    first = s.capture()
    success(first)
    assert first['flags'] == NEW | CONNECT_PENDING


def start_first_wait(s):
    waits, formats = lib.mws_test_pw_waits(), lib.mws_test_pw_formats()
    results = []
    s.worker = threading.Thread(target=lambda: results.append(lib.MaaWSManagerConnect(s.manager)), daemon=True)
    s.worker.start()
    wait_until(lambda: lib.mws_test_pw_waits() > waits, 'native first frame wait', timeout=2.5)
    assert lib.mws_test_pw_formats() > formats
    print('waiting for first frame:', s.verify_link(), flush=True)
    wait_until(lambda: any(line.strip() == 'state=streaming' for line in s.lines()), 'producer streaming')
    assert s.worker.is_alive()
    return results


def first_invalidated(s):
    (s.directory / 'hold-first').touch()
    error = _new(F.MaaWSError)
    s.manager = lib.MaaWSManagerCreate(C.byref(s.identity_options), C.byref(error))
    assert s.manager, (error.code, error.message)
    results = start_first_wait(s)
    (s.directory / 'switch').touch()
    s.worker.join(8)
    assert results == [False]
    assert lib.MaaWSManagerGetLastError(s.manager, C.byref(error))
    print('first invalidated', error.code, error.stage)
    assert (error.code, error.stage) == (LAYOUT_CHANGED, 3)


def wrong_policy(s):
    options = s.identity_options
    error = _new(F.MaaWSError)
    for target, methods in ((TARGET_PIPEWIRE, 1), (5, 0)):
        options.methods = methods
        options.target.type = target
        if target == 5:
            options.target.node_id = options.target.pipewire_fd = 0
            options.target.source_key = b'custom'
        s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        assert not s.manager and (error.code, error.stage) == (3, 1), (error.code, error.message)


def fresh_consumed(s):
    pending = s.async_capture()
    (s.directory / 'send2').touch()
    first = s.finish_capture(pending)
    success(first)
    assert first['flags'] == NEW and first['seq'] == 2
    silent = s.finish_capture(s.async_capture())
    failure(silent, (STALE,))
    assert silent['elapsed'] >= 2.5
    assert [line for line in s.lines() if line.startswith('TX ')] == ['TX 1', 'TX 2']
    recovery(s, first)


def fresh_age(s):
    # A NEW sample taken during this operation satisfies fresh_only, but its
    # original library timestamp includes the time spent waiting for pixels.
    pending = s.async_capture()
    time.sleep(0.35)
    (s.directory / 'send2').touch()
    result = s.finish_capture(pending)
    failure(result, (STALE,))
    assert 0.3 <= result['elapsed'] < 2.5 and 'TX 2' in s.lines()
    s.feed()
    fresh = s.capture()
    success(fresh)
    assert fresh['flags'] == NEW and fresh['seq'] > 2


def strict_silence(s, fresh):
    if not fresh:
        success(s.capture())
    failure(s.capture(), (TIMEOUT,))
    recovery(s, dict(sample_id=1, seq=1))


def python_cache(s, cache):
    import socket
    from maa_capture import CaptureOptions, CapturePolicy, Manager, PipeWireTarget, runtime_info
    assert runtime_info().features & 4096
    with socket.socket(socket.AF_UNIX) as peer:
        peer.connect(str(s.directory / 'pipewire-0'))
        options = CaptureOptions(target=PipeWireTarget(peer.fileno(), s.node),
                                 policy=CapturePolicy(pipewire_cache=cache))
        # The graph observer uses s.env, captured before changing the client's remote.
        os.environ['PIPEWIRE_REMOTE'] = 'no-fallback-daemon'
        with Manager(options) as manager:
            assert manager.connect(), manager.last_error()
            print('FD-only:', s.verify_link(), flush=True)
            first = manager.screencap()
            assert first and first.sample.flags == NEW | CONNECT_PENDING
            replay = manager.screencap()
            if not cache:
                assert replay is None and manager.last_error().code == TIMEOUT
                return
            assert replay and replay.image == first.image and replay.sample.flags == REUSED
            assert replay.sample.sample_id == first.sample.sample_id
            assert replay.sample.session_id == first.sample.session_id
            assert replay.sample.sampled_at_ns == first.sample.sampled_at_ns
            assert replay.source.frame_id == first.source.frame_id + 1
            assert replay.sample.delivered_at_ns > first.sample.delivered_at_ns


def cached_consecutive(s):
    assert lib.MaaWSGetApiFeatures() & 4096
    first = s.capture()
    success(first)
    assert first['flags'] == NEW | CONNECT_PENDING
    previous = first
    for _ in range(4):
        replay = s.capture()
        reused(first, replay)
        assert replay['elapsed'] >= 2.5
        assert replay['frame_id'] == previous['frame_id'] + 1
        assert replay['delivered'] > previous['delivered']
        previous = replay
    recovery(s, first)


def strict_consecutive(s):
    first = s.capture()
    success(first)
    assert first['flags'] == NEW | CONNECT_PENDING
    results = [s.capture() for _ in range(4)]
    for result in results:
        failure(result, (TIMEOUT,))
        assert result['elapsed'] >= 2.5
    recovery(s, first)


# Baseline only: the pre-D01 contract is still callable with the old library.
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


def replace_producer(s, old):
    s.producer.terminate()
    s.producer.wait(timeout=4)
    wait_until(lambda: not client_ids(s.graph(), s.producer.pid), 'old producer gone')
    (s.directory / 'feed').touch()
    replacement = s.start('replacement', [PRODUCER])
    wait_until(lambda: s.alive(replacement) and any(line.startswith('target=') for line in s.lines('replacement')),
               'replacement producer')
    graph = s.graph()
    clients = client_ids(graph, replacement.pid)
    node = next(x for x in graph if x['type'].endswith(':Node') and x['info']['props'].get('client.id') in clients)
    serial = node['info']['props']['object.serial']
    print('replacement id/serial', s.node, old, '->', node['id'], serial, flush=True)
    assert old != serial
    return node['id']


def same_number(s):
    old = next(x['info']['props']['object.serial'] for x in s.graph() if x['id'] == s.node)
    helper = Path(PRODUCER).with_name('maa_pipewire_state')
    receiver = s.start('receiver', [str(helper), 'reopen', str(s.node)], stdin=subprocess.PIPE)
    with receiver.stdin as command:
        wait_until(lambda: s.alive(receiver) and 'receiver closed' in s.lines('receiver'), 'receiver close')
        wait_until(lambda: not client_ids(s.graph(), receiver.pid), 'old receiver gone')
        assert 'TX 1' in s.lines()
        replacement_id = replace_producer(s, old)
        assert replacement_id == s.node, ('node number not reused', s.node, replacement_id)
        command.write(b'R')
    assert receiver.wait(timeout=6) == 0, s.lines('receiver')
    assert not any(line.startswith('TX ') for line in s.lines('replacement'))


def source_identity(s, case):
    import socket
    options = s.identity_options
    options.policy.connect_timeout_ns = 2_000_000_000
    error = _new(F.MaaWSError)
    if case == 'invalid':
        for node in (0, 0xffffffff):
            options.target.node_id = node
            s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
            assert not s.manager and error.code == 1, (node, error.code)
        return
    if case == 'first-timeout':
        (s.directory / 'hold-first').touch()
        options.policy.connect_timeout_ns = 1_000_000_000
    if case.startswith('missing'):
        options.target.node_id = 98765
        assert not any(x['id'] == 98765 for x in s.graph())
    with socket.socket(socket.AF_UNIX) as peer:
        if case == 'missing-fd':
            peer.connect(str(s.directory / 'pipewire-0'))
            options.target.pipewire_fd = peer.fileno()
        s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        assert s.manager, (error.code, error.message)
    if case.startswith('missing'):
        assert not lib.MaaWSManagerConnect(s.manager), 'accepted a different producer'
        assert s.error()[0] == 5, s.error()
        failure(s.capture(), (2,))
        assert not any(line.startswith('TX ') for line in s.lines())
        return
    if case == 'first-timeout':
        assert not lib.MaaWSManagerConnect(s.manager) and s.error()[0] == DEADLINE_EXCEEDED, s.error()
        lines = s.lines()
        assert any(line.strip() == 'state=streaming' for line in lines) and not any(line.startswith('TX ') for line in lines)
    else:
        assert lib.MaaWSManagerConnect(s.manager), s.error()
        s.verify_link()
        success(s.capture())
        if case == 'dual':
            first, s.manager = s.manager, None  # Only this finally owns the first handle.
            try:
                s.feed()
                s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
                assert s.manager and lib.MaaWSManagerConnect(s.manager), s.error()
                success(s.capture())
                graph = s.graph()
                clients = client_ids(graph, os.getpid())
                inputs = {x['id'] for x in graph if x['type'].endswith(':Node') and
                          x['info']['props'].get('client.id') in clients}
                assert len({x['info']['input-node-id'] for x in graph if x['type'].endswith(':Link') and
                            x['info']['output-node-id'] == s.node and x['info']['input-node-id'] in inputs and
                            x['info']['state'] == 'active'}) == 2
            finally:
                lib.MaaWSManagerDestroy(first)
            frame = s.capture()
            success(frame)
            assert frame['flags'] == NEW
            return
        lib.MaaWSManagerInactive(s.manager)
    if case == 'restart':
        def cookie():
            return next(x['info']['cookie'] for x in s.graph() if x['type'].endswith(':Core'))
        previous = cookie()
        for child in reversed(s.children):
            child.terminate()
            child.wait(timeout=4)
        s.children = []
        s.setup(identity_case=True)
        current = cookie()
        print('daemon restart: cookie/node', previous, options.target.node_id, '->', current, s.node)
        assert previous != current
        assert not lib.MaaWSManagerConnect(s.manager) and s.error()[0] == TARGET_CHANGED, s.error()
        failure(s.capture(), (2,))
        assert not any(line.startswith('TX ') for line in s.lines())
    elif case == 'same':
        s.feed()
        assert lib.MaaWSManagerConnect(s.manager), s.error()
        s.verify_link()
        frame = s.capture()
        success(frame)
        assert frame['seq'] > 1 and not frame['flags'] & REUSED
    else:
        old = next(x['info']['props']['object.serial'] for x in s.graph() if x['id'] == s.node)
        replace_producer(s, old)
        assert not lib.MaaWSManagerConnect(s.manager)
        assert s.error()[0] == TARGET_CHANGED, s.error()
        failure(s.capture(), (2,))


def receiver_state(s, receiver):
    time.sleep(.15)
    graph = s.graph()
    state = next((x['info']['state'] for x in graph if x['id'] == receiver
                  and x['type'].endswith(':Node')), None)
    links = [x['id'] for x in graph if x['type'].endswith(':Link')
             and x['info']['input-node-id'] == receiver]
    clients = client_ids(graph, os.getpid())
    print('inactive receiver', receiver, state, 'clients', clients, 'links', links)
    return state is None and not links, clients


def cancel_release(s):
    receiver = int(s.verify_link().split('input=')[1])
    interruption(s, True)
    failure(s.capture(), (2,))
    time.sleep(.85)
    assert receiver_state(s, receiver) == (True, set())


def grant_release(s):
    import socket
    options = s.identity_options
    for attempt in range(2):
        with socket.socket(socket.AF_UNIX) as peer:
            peer.connect(str(s.directory / 'pipewire-0'))
            options.target.pipewire_fd = peer.fileno()
            error = _new(F.MaaWSError)
            s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
            assert s.manager and lib.MaaWSManagerConnect(s.manager), s.error()
            receiver = int(s.verify_link().split('input=')[1])
            success(s.capture())
            lib.MaaWSManagerInactive(s.manager)
            assert receiver_state(s, receiver)[0]
            assert not lib.MaaWSManagerConnect(s.manager) and s.error()[0] == 2
            lib.MaaWSManagerDestroy(s.manager)
            s.manager = None
            assert peer.getpeername() == str(s.directory / 'pipewire-0')
        s.feed()


def resources():
    return tuple(len(os.listdir('/proc/self/' + part)) for part in ('fd', 'task'))


def lifecycle(s):
    frame = C.c_void_p()
    assert lib.MaaWSManagerScreencap(s.manager, C.byref(frame))
    try:
        image = _new(F.MaaWSImageView)
        sample = _new(F.MaaWSFrameSampleInfo)
        assert lib.MaaWSFrameGetImage(frame, C.byref(image))
        assert lib.MaaWSFrameGetSampleInfo(frame, C.byref(sample))
        pixels = C.string_at(image.data, image.data_size)
        session, seq = sample.session_id, pixels[1] ^ 90
        s.feed()
        for i in range(8):
            receiver = int(s.verify_link().split('input=')[1])
            live = resources()
            lib.MaaWSManagerInactive(s.manager)
            gone, clients = receiver_state(s, receiver)
            stopped = resources()
            lib.MaaWSManagerInactive(s.manager)
            assert resources() == stopped
            failure(s.capture(), (2,))
            assert lib.MaaWSManagerConnect(s.manager), s.error()
            # Alternate consuming and discarding the pending first frame.
            if i % 2 == 0:
                second = s.capture()
                success(second)
                print('session', session, '->', second['session'], 'fd/tasks', live, '->', stopped)
                assert second['seq'] > seq and not second['flags'] & REUSED
                assert second['session'] == session + (1 if i == 0 else 2)
                session, seq = second['session'], second['seq']
            assert gone and not clients and all(a > b for a, b in zip(live, stopped))
            if not i:
                baseline = stopped
            assert baseline == stopped
        assert lib.MaaWSFrameGetImage(frame, C.byref(image))
        assert C.string_at(image.data, image.data_size) == pixels
    finally:
        lib.MaaWSFrameDestroy(frame)


def link_event(link_id, output, receiver):
    return f'link={link_id} output={output} input={receiver}'


def external_route(s, case):
    # setup() has already connected to A and verified the active link. Change
    # only the private graph, not the receiver's requested serial or policy.
    extra = case.startswith('extra-')
    if extra:
        # With both links active only one producer drives this graph. Don't
        # ask the other producer to trigger a frame on a non-driving stream.
        (s.directory / 'hold-first').touch()
    other = s.start('other', [PRODUCER])
    wait_until(lambda: s.alive(other) and any(line.startswith('target=') for line in s.lines('other')),
               'second producer')
    observer = s.start('observer', [PRODUCER, 'watch'])
    wait_until(lambda: s.alive(observer) and 'synced' in s.lines('observer'), 'initial registry sync')

    def node(graph, pid):
        clients = client_ids(graph, pid)
        result, = [x for x in graph if x['type'].endswith(':Node') and x['info']['props'].get('client.id') in clients]
        return result

    initial = s.graph()
    requested = node(initial, s.producer.pid)
    alternate = node(initial, other.pid)
    receiver = node(initial, os.getpid())
    a, b, sink = requested['id'], alternate['id'], receiver['id']
    serial = requested['info']['props']['object.serial']
    assert a == s.node != b and serial != alternate['info']['props']['object.serial']

    def port(owner):
        result, = [x['id'] for x in initial if x['type'].endswith(':Port') and x['info']['props'].get('node.id') == owner]
        return result

    def inputs(graph):
        return [(x['id'], x['info']['output-node-id'], x['info']['state']) for x in graph
                if x['type'].endswith(':Link') and x['info']['input-node-id'] == sink]

    def check_target(graph):
        current = node(graph, os.getpid())
        props = current['info']['props']
        assert current['id'] == sink and props['object.serial'] == receiver['info']['props']['object.serial']
        assert str(props['target.object']) == str(serial)
        for key in ('node.dont-fallback', 'node.dont-move', 'node.autoconnect'):
            assert str(props[key]).lower() in ('true', '1'), key

    def link(*args):
        subprocess.run(['pw-link', *map(str, args)], env=s.env, cwd=s.directory, timeout=3, check=True)

    def active(*sources):
        def ready():
            s.alive(s.producer)
            s.alive(other)
            s.alive(observer)
            graph = s.graph()
            routes = inputs(graph)
            if sorted((source, state) for _, source, state in routes) != sorted((n, 'active') for n in sources):
                return None
            check_target(graph)
            print('active inputs', sink, routes, flush=True)
            return routes
        return wait_until(ready, f'active inputs {sources}')

    check_target(initial)
    original, = inputs(initial)
    assert original[1:] == (a, 'active') and 'TX 1' in s.lines()
    events = s.lines('observer')
    assert link_event(original[0], a, sink) in events[:events.index('synced')], events
    if case != 'extra-pending':
        first = s.capture()
        success(first)
        assert first['seq'] == 1
    if not extra:
        # Only stop this scenario's policy child. Its links normally disappear
        # on exit; remove the original explicitly if it was left lingering.
        paused = lib.mws_test_pw_pauses()
        s.policy.terminate()
        s.policy.wait(timeout=4)
        remaining = inputs(s.graph())
        if remaining:
            assert len(remaining) == 1 and remaining[0][:2] == original[:2]
            link('-d', original[0])
        wait_until(lambda: not inputs(s.graph()) and lib.mws_test_pw_pauses() > paused, 'original route removed')
        if case == 'relinked':
            (s.directory / 'feed').touch()
        else:
            (s.directory / 'wrong-order').touch()
    assert not lib.mws_test_pw_disconnects()
    resumes = lib.mws_test_pw_resumes()
    source = a if case == 'relinked' else b
    # A new Link can reuse even the entire original tuple. Only events
    # observed after the pre-command cursor can corroborate its new snapshot.
    cursor = len(s.lines('observer'))
    pending = s.async_capture() if case == 'extra-waiting' else None
    link(port(source), port(sink))
    routes = active(a, b) if extra else active(source)
    if extra:
        assert original in routes, routes
    new_id, = [lid for lid, output, _ in routes if output == source]
    expected = link_event(new_id, source, sink)
    wait_until(lambda: s.alive(observer) and expected in s.lines('observer')[cursor:], expected)
    if case == 'relinked':
        wait_until(lambda: lib.mws_test_pw_resumes() > resumes, 'receiver observed restored A')
        recovered = s.capture()
        success(recovered)
        assert recovered['seq'] > first['seq'] and recovered['sample_id'] > first['sample_id']
        assert recovered['flags'] & NEW and not recovered['flags'] & REUSED
        assert not lib.mws_test_pw_disconnects()
        return
    if case == 'replaced':
        wait_until(lambda: s.alive(other) and 'TX 1' in s.lines('other'), 'wrong source actually sent a frame')
    wait_until(lambda: lib.mws_test_pw_disconnects() > 0, 'receiver rejected the conflicting link')
    if case == 'extra-removed':
        conflict, = [lid for lid, output, _ in routes if output == b]
        link('-d', conflict)
        assert active(a) == [original]
    for attempt in range(2):
        result = s.finish_capture(pending) if pending and not attempt else s.capture()
        failure(result, (SOURCE_MISMATCH,))
        assert result['elapsed'] < 2, result
    assert s.alive(other) and s.alive(s.producer)
    if extra:
        assert s.alive(s.policy) and not any(line.startswith('TX ') for line in s.lines('other'))


def queued_route_frame(s, inject_failure):
    import errno
    lib.mws_test_pw_defer.argtypes = [C.c_int]
    lib.mws_test_pw_defer.restype = lib.mws_test_pw_dispatch.restype = None
    first = s.capture()
    success(first)
    assert first['seq'] == 1
    buffers = lib.mws_test_pw_buffers()
    assert buffers > 0
    for cycle in range(3):
        old = 2 * cycle + 2
        before = lib.mws_test_pw_deferred()
        lib.mws_test_pw_defer(int(inject_failure))
        (s.directory / f'send{old}').touch()
        wait_until(lambda: f'TX {old}' in s.lines() and lib.mws_test_pw_deferred() > before, 'deferred dequeue')
        paused, resumed = lib.mws_test_pw_pauses(), lib.mws_test_pw_resumes()
        (s.directory / f'phase{old - 1}').touch()
        wait_until(lambda: lib.mws_test_pw_pauses() > paused, 'receiver route invalidation')
        (s.directory / f'phase{old}').touch()
        if not inject_failure:
            wait_until(lambda: lib.mws_test_pw_resumes() > resumed and s.active_link(), 'receiver route recovery')
        lib.mws_test_pw_dispatch()
        result = s.capture()
        assert 'error' in result, ('unexpected queued frame', result['seq'], result['flags'])
        assert [line for line in s.lines() if line.startswith('TX ')] == [f'TX {i}' for i in range(1, old + 1)]
        if inject_failure:
            failure(result, (CAPTURE_FAILED,))
            error = _new(F.MaaWSError)
            assert lib.MaaWSManagerGetLastError(s.manager, C.byref(error))
            assert error.native_code == errno.EIO and error.native_domain == b'errno'
            failure(s.capture(), (CAPTURE_FAILED,))
            return
        failure(result, (LAYOUT_CHANGED, 11))
        request = s.async_capture()
        (s.directory / f'send{old + 1}').touch()
        fresh = s.finish_capture(request)
        success(fresh)
        assert fresh['seq'] == old + 1 and fresh['flags'] == NEW
        assert lib.mws_test_pw_buffers() == buffers, 'unexpected buffer pool replacement'


def dual_feed_failure(s):
    from unittest.mock import patch
    # Count cleanup attempts without ever passing a freed handle to the SDK.
    destroy = lib.MaaWSManagerDestroy
    fault = RuntimeError('injected feed failure')
    with patch.object(s, 'feed', side_effect=fault), patch.object(lib, 'MaaWSManagerDestroy') as calls:
        try:
            source_identity(s, 'dual')
        except RuntimeError as exc:
            assert exc is fault
        else:
            raise AssertionError('feed failure did not propagate')
        finally:
            s.close()
            for handle in {call.args[0] for call in calls.call_args_list}:
                destroy(handle)
        calls.assert_called_once()


def registry_disconnect(s):
    import errno
    import socket
    options = s.identity_options
    original, peer = socket.socketpair()
    with original, peer:
        options.target.pipewire_fd = original.fileno()
        error = _new(F.MaaWSError)
        s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        assert s.manager, error.message
        original.close()
        peer.settimeout(3)
        received = []

        def interrupt():
            try:
                received.append(peer.recv(16))
            finally:
                peer.close()

        s.worker = threading.Thread(target=interrupt)
        s.worker.start()
        assert not lib.MaaWSManagerConnect(s.manager)
        s.worker.join(4)
        assert received and received[0]
        lib.MaaWSManagerGetLastError(s.manager, C.byref(error))
        assert (error.code, error.stage, error.native_code) == (CAPTURE_FAILED, 3, errno.EPIPE), s.error()
        assert error.native_domain == b'errno'
        assert not lib.MaaWSManagerConnect(s.manager) and s.error()[0] == 2


def stream_fault(s, case):
    if case == 'rollback-error':
        config = s.directory / 'config/pipewire/client.conf.d'
        config.mkdir(parents=True, exist_ok=True)
        (config / '90-test.conf').write_text('stream.rules = [ { matches = [ { node.autoconnect = true } ] '
                                            'actions = { update-props = { node.dont-move = false } } } ]')
    helper = Path(PRODUCER).with_name('maa_pipewire_state')
    receiver = s.start('receiver', [str(helper), case, str(s.node)])
    assert receiver.wait(timeout=10) == 0, s.lines('receiver')
    assert ('TX 1' in s.lines()) == (case != 'rollback-error'), s.lines()


def conversion_pause(s):
    helper = Path(PRODUCER).with_name('maa_pipewire_state')
    receiver = s.start('receiver', [str(helper), 'conversion', str(s.node)])
    assert receiver.wait(timeout=8) == 0, s.lines('receiver')
    assert 'TX 1' in s.lines() and (s.directory / 'phase1').exists()


def target_override(s, case):
    import socket
    other = s.start('other', [PRODUCER])
    wait_until(lambda: s.alive(other) and any(line.startswith('target=') for line in s.lines('other')), 'second source')
    graph = s.graph()
    clients = client_ids(graph, other.pid)
    second = next(x for x in graph if x['type'].endswith(':Node') and x['info']['props'].get('client.id') in clients)
    a = next(x['info']['props']['object.serial'] for x in graph if x['id'] == s.node)
    b = second['info']['props']['object.serial']
    assert a != b and s.node != second['id']
    watch = s.start('observer', [PRODUCER, 'watch'])

    def synced(count):
        wait_until(lambda: s.alive(watch) and s.lines('observer').count('synced') == count, 'registry sync')

    synced(1)
    # Only the receiver sees overrides. All other children keep s.env.
    if case in ('node', 'node-fd', 'same'):
        os.environ['PIPEWIRE_NODE'] = str(a if case == 'same' else b)
    elif case == 'autoconnect':
        os.environ['PIPEWIRE_AUTOCONNECT'] = 'false'
    elif case == 'trailing':
        os.environ['PIPEWIRE_PROPS'] = '{ media.name=ok } trailing'
    elif case.startswith('rule'):
        config = s.directory / 'config/pipewire/client.conf.d'
        config.mkdir(parents=True, exist_ok=True)
        update = 'node.dont-move = false' if case == 'rule-move' else f'target.object = "{b}"'
        (config / '90-test.conf').write_text('stream.rules = [ { matches = [ { node.autoconnect = true } ] '
                                            'actions = { update-props = { ' + update + ' } } } ]')
    else:
        props = {'props': f'target.object={b}', 'same-props': f'target.object={a}', 'ok': 'media.name=harmless',
                 'duplicate': f'target.object={b} target.object={a}', 'bad': f'target.object={b} broken=',
                 'delete': 'target.object=null', 'fallback': 'node.dont-fallback=false', 'move': 'node.dont-move=false',
                 'legacy': f'node.target={second["id"]}'}
        os.environ['PIPEWIRE_PROPS'] = '{ ' + props[case] + ' }'
    options = s.identity_options
    error = _new(F.MaaWSError)
    with socket.socket(socket.AF_UNIX) as peer:
        if case == 'node-fd':
            peer.connect(str(s.directory / 'pipewire-0'))
            options.target.pipewire_fd = peer.fileno()
        s.manager = lib.MaaWSManagerCreate(C.byref(options), C.byref(error))
        assert s.manager, error.message
    connected = lib.MaaWSManagerConnect(s.manager)
    lib.MaaWSManagerGetLastError(s.manager, C.byref(error))
    (s.directory / 'sync').touch()
    synced(2)
    events = s.lines('observer')
    print('override', case, 'sources', s.node, second['id'], 'events', events, 'error', error.code)
    assert s.alive(other) and s.alive(s.producer)
    assert not any(line.startswith('TX ') for line in s.lines('other'))
    if case in ('ok', 'same', 'same-props'):
        assert connected, s.error()
        assert s.verify_link() in events, events
        success(s.capture())
        return
    assert events == ['synced', 'synced'], events
    assert not connected and (error.code, error.stage, error.native_code) == (7, 3, 0), s.error()
    assert not any(line.startswith('TX ') for line in s.lines())
    failure(s.capture(), (2,))
    if case == 'node-fd':
        assert not lib.MaaWSManagerConnect(s.manager) and s.error()[0] == 2
    elif case == 'node':
        del os.environ['PIPEWIRE_NODE']
        assert lib.MaaWSManagerConnect(s.manager), s.error()
        s.verify_link()
        success(s.capture())


def scenarios():
    for case in ('connect-error', 'rollback-error', 'conversion-format'):
        yield case, stream_fault, (case,), {'identity_case': True}
    yield 'registry-disconnect', registry_disconnect, (), {'identity_case': True}
    yield 'conversion-pause', conversion_pause, (), {'identity_case': True}
    for case in ('node', 'node-fd', 'props', 'same', 'same-props', 'ok', 'duplicate', 'bad', 'delete', 'fallback',
                 'move', 'legacy', 'rule', 'rule-move', 'autoconnect', 'trailing'):
        yield 'override-' + case, target_override, (case,), {'identity_case': True}
    for mode, kwargs in (("normal", {}), ("fresh", {"fresh": True}),
                         ("age", {"age": 4_000_000_000}), ("short", {"age": 1_000_000_000})):
        yield mode, silence, (mode,), dict(kwargs, cache=True)
    for event in ("switch", "resize", "remove", "server"):
        for phase in ("before-request", "waiting", "first-pending"):
            yield event + "-" + phase, transition, (event, phase), {}
    yield "wrong-order-control", wrong_channels, (), {"wrong_order": True}
    yield "color-only", color_only, (), {}
    yield "format-cycle", cycle, (), {}
    yield "deadline", interruption, (False,), {"timeout": 200_000_000}
    yield "cancel", interruption, (True,), {}
    yield "strict-consecutive", strict_consecutive, (), {}
    yield 'identity-dual-failure', dual_feed_failure, (), {'identity_case': True}
    yield 'identity-same-number', same_number, (), {'identity_case': True}
    for case in ('extra-waiting', 'extra-pending', 'extra-cached', 'extra-removed', 'replaced', 'relinked'):
        yield 'route-' + case, external_route, (case,), {'cache': case == 'extra-cached'}
    yield 'route-queued', queued_route_frame, (False,), {}
    yield 'route-flush-failure', queued_route_frame, (True,), {}
    for case in ('invalid', 'missing', 'missing-fd', 'same', 'replacement', 'first-timeout', 'restart', 'dual'):
        yield 'identity-' + case, source_identity, (case,), {'identity_case': True}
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


policy_cases = {
    **{name: (stream_fault, (name,), {'identity_case': True}) for name in ('publish-strict', 'publish-cache', 'connect-publish-strict', 'connect-publish-cache',
                                                                       'commit-idle-strict', 'commit-idle-cache')},
    **{f'{mode}-{event}-idle': (invalidation_then_idle, (event,), {'cache': mode == 'cache'})
       for mode in ('strict', 'cache') for event in ('switch', 'resize', 'pause')},
    'first-invalidated': (first_invalidated, (), {'identity_case': True}),
    'fresh-consumed': (fresh_consumed, (), {'cache': True, 'fresh': True}),
    'fresh-consumed-age': (fresh_consumed, (), {'cache': True, 'fresh': True, 'age': 8_000_000_000}),
    'cache-cycle': (cycle, (), {'cache': True}),
    **{f'{mode}-age-new': (fresh_age, (), {'cache': mode == 'cache', 'fresh': True, 'age': 200_000_000})
       for mode in ('strict', 'cache')},
    'python-cache': (python_cache, (True,), {'identity_case': True}),
    'python-strict': (python_cache, (False,), {'identity_case': True}),
    'cached-consecutive': (cached_consecutive, (), {'cache': True}),
    'strict-first': (no_first, (), {'identity_case': True}),
    'cache-first': (no_first, (), {'identity_case': True, 'cache': True}),
    'cache-wrong': (wrong_policy, (), {'identity_case': True, 'cache': True}),
    'strict-fresh': (strict_silence, (True,), {'fresh': True}),
    'strict-age': (strict_silence, (False,), {'age': 1_000_000_000}),
    'cache-fresh-age': (silence, ('fresh',), {'cache': True, 'fresh': True, 'age': 8_000_000_000}),
    'cache-age-valid': (silence, ('normal',), {'cache': True, 'age': 8_000_000_000}),
    'cache-deadline': (interruption, (False,), {'cache': True, 'timeout': 200_000_000}),
    'cache-cancel': (interruption, (True,), {'cache': True}),
    'cache-switch': (transition, ('switch', 'before-request'), {'cache': True}),
    'cache-remove': (transition, ('remove', 'first-pending'), {'cache': True}),
    'cache-disconnect': (transition, ('server', 'waiting'), {'cache': True}),
    'cache-reconnect': (lifecycle, (), {'cache': True}),
}

# Additional lifecycle checks run independently of the frozen protocol inventory.
lifecycle_cases = {
    'lifecycle': (lifecycle, (), {}),
    'cancel-disconnect-error': (stream_fault, ('cancel-disconnect-error',), {'identity_case': True}),
    'lifecycle-cancel': (cancel_release, (), {}),
    'lifecycle-grant': (grant_release, (), {'identity_case': True}),
}
if sys.argv[1:] == ['--list-policy']:
    print(*policy_cases, sep='\n')
    sys.exit(0)

if sys.argv[1:] == ['--list-lifecycle']:
    print(*lifecycle_cases, sep='\n')
    sys.exit(0)

if sys.argv[1:] == ["--list-scenarios"]:
    for name, *_ in scenarios():
        print(name)
    sys.exit(0)


selected_cases = []
if len(sys.argv) > 4 and sys.argv[4] == '--only':
    selected_cases = sys.argv[5:]
    if not selected_cases or len(set(selected_cases)) != len(selected_cases) or os.environ.get('MWS_PW_REPORT'):
        raise SystemExit('--only requires unique names and no CI report directory')
    del sys.argv[4:]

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
    if name == 'consecutive':  # Direct baseline probe only, never run against D01 in CI.
        body, args, kwargs = consecutive, (), {}
    else:
        body, args, kwargs = (cases | lifecycle_cases | policy_cases)[name]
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
    if selected_cases:
        for name in selected_cases:
            if name not in cases | lifecycle_cases | policy_cases and name != 'consecutive':
                raise SystemExit(f'Unknown scenario: {name}')
            supervise(name, root / name)
            print('VERIFIED', name, flush=True)
        sys.exit(0)
    assert len(cases) == 68, "unexpected protocol scenario count"
    for group, scenarios_to_run, filename in (('SCENARIO', cases, 'passed.txt'),
                                               ('LIFECYCLE', lifecycle_cases, 'lifecycle.txt'),
                                               ('POLICY', policy_cases, 'policy.txt')):
        for name in scenarios_to_run:
            if os.environ.get('MWS_PW_REPORT'):
                (report / 'current.txt').write_text(name)
            print(group, name, flush=True)
            supervise(name, root / name)
            if os.environ.get('MWS_PW_REPORT'):
                with (report / filename).open('a') as passed:
                    print(name, file=passed)
            print('PASSED' if group == 'SCENARIO' else 'VERIFIED', name, flush=True)
    print("All PipeWire protocol scenarios passed", flush=True)
