"""Windows D04 acceptance on script-owned windows; no pixels are saved.

Run with python -I -B on a local interactive desktop. Pass an existing Release
manifest, or --baseline with a known SHA-256. Full-output DXGI is opt-in only.
"""
import argparse
from concurrent.futures import Future
import ctypes as C
from ctypes import wintypes as W
from dataclasses import asdict
from datetime import datetime
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
from queue import Empty, Queue
from secrets import randbelow
from threading import Event, Thread
from time import perf_counter_ns, sleep

ROOT = Path(__file__).resolve().parents[1]
LOOSE_NS = 5_000_000_000
IDLE_TIMEOUT_FLOOR_NS = 1_900_000_000  # Both backends normally wait ~2 s for a new sample.
NATIVE_AGE = 16384
WIDTH, HEIGHT = 160, 100
# (x, y, width, height), BGR. Asymmetric layout and distinct channels detect
# mirrored, transposed, or RGB data without interpreting any unexpected pixels.
DIRECTION_BLOCKS = (
    ((8, 7, 38, 24), (16, 64, 240)),
    ((107, 13, 44, 20), (232, 40, 24)),
    ((14, 67, 35, 27), (28, 208, 84)),
    ((110, 60, 39, 29), (172, 56, 216)),
)
# Four base-4 digits across the middle. Each numbered phase uses a disjoint
# eight-code range, offset by a per-case nonce to distinguish different cases.
SEQUENCE_COLORS = ((30, 30, 30), (222, 222, 222), (36, 156, 244), (196, 164, 32))
CODES_PER_PHASE = 8
FIRST_PHASE, UPDATE_PHASE, RECOVERY_PHASE = range(3)
BGR_TOLERANCE = 8


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def emit(**data):
    print(json.dumps(data, sort_keys=True), flush=True)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def checked(value):
    if not value:
        raise C.WinError(C.get_last_error())
    return value


def raw_clock():
    kernel = C.WinDLL("kernel32", use_last_error=True)
    qpc = kernel.QueryPerformanceCounter
    freq = kernel.QueryPerformanceFrequency
    for fn in (qpc, freq):
        fn.argtypes = [C.POINTER(C.c_int64)]
        fn.restype = W.BOOL
    rate = C.c_int64()
    checked(freq(C.byref(rate)))

    def now():
        counter = C.c_int64()
        checked(qpc(C.byref(counter)))
        return counter.value * 1_000_000_000 // rate.value

    return now


def sequence_rects(code):
    for digit in range(4):
        yield (31 + 26 * digit, 42, 20, 16), SEQUENCE_COLORS[(code >> (2 * digit)) & 3]


def fixture_geometry(rect):
    require(rect.width >= WIDTH + 64 and rect.height >= HEIGHT + 64, "Output too small for the fixture")
    return int(rect.x) + 64, int(rect.y) + 64, WIDTH, HEIGHT


class FixtureWindow:
    """A script-owned popup and the commands for its painting thread."""

    def __init__(self, user, api, geometry):
        self.user, self.api, self.geometry = user, api, geometry
        self.nonce = randbelow(256)
        self.stop, self.ready, self.exited, self.commands = Event(), Future(), Future(), Queue()
        self.thread = Thread(target=owned_window, args=(self,), daemon=True)

    def start(self):
        self.thread.start()

    def wait(self):
        return self.ready.result(timeout=3)

    def advance(self, phase=UPDATE_PHASE, *, static_code=False, wait_for_paint=False):
        painted = Future() if wait_for_paint else None
        self.commands.put((phase, static_code, painted))
        if painted is not None:
            painted.result(timeout=3)

    def freeze(self):
        frozen = Future()
        self.commands.put((None, True, frozen))
        frozen.result(timeout=3)

    def close(self):
        self.stop.set()
        self.commands.put((None, True, None))  # Wake the painter before joining.
        self.thread.join(timeout=3)
        require(not self.thread.is_alive(), "Owned window thread did not exit")
        self.exited.result(timeout=0)


def dispatch_fixture_message(msg, hwnd, frozen, dispatch, publish):
    # STATIC's default WM_PAINT can replace our markers. Let it validate the
    # update region first, then restore the last complete surface, not a new tick.
    restore = frozen and msg.hWnd == hwnd and msg.message == 0x000F  # WM_PAINT
    dispatch(C.byref(msg))
    if restore:
        publish()


def owned_window(window):
    """Paint and update only the script's own popup, on its Win32 thread."""
    user, api, geometry, nonce = window.user, window.api, window.geometry, window.nonce
    hwnd = None
    try:
        dpi = api(user, "SetThreadDpiAwarenessContext", C.c_void_p, C.c_void_p)
        old = checked(dpi(C.c_void_p(-4)))  # PER_MONITOR_AWARE_V2
        create = api(user, "CreateWindowExW", W.HWND, W.DWORD, W.LPCWSTR, W.LPCWSTR, W.DWORD,
                     C.c_int, C.c_int, C.c_int, C.c_int, W.HWND, W.HMENU, W.HINSTANCE, C.c_void_p)
        hwnd = checked(create(0x08000088, "STATIC", "D04 native age fixture", 0x90000000, *geometry,
                              None, None, None, None))  # NOACTIVATE|TOOLWINDOW|TOPMOST; VISIBLE|POPUP
        get_dc = api(user, "GetDC", W.HDC, W.HWND)
        release_dc = api(user, "ReleaseDC", C.c_int, W.HWND, W.HDC)
        fill = api(user, "FillRect", C.c_int, W.HDC, C.POINTER(W.RECT), W.HBRUSH)
        gdi = C.WinDLL("gdi32", use_last_error=True)
        brush = api(gdi, "CreateSolidBrush", W.HBRUSH, W.DWORD)
        delete_object = api(gdi, "DeleteObject", W.BOOL, W.HGDIOBJ)
        create_dc = api(gdi, "CreateCompatibleDC", W.HDC, W.HDC)
        delete_dc = api(gdi, "DeleteDC", W.BOOL, W.HDC)
        bitmap = api(gdi, "CreateCompatibleBitmap", W.HBITMAP, W.HDC, C.c_int, C.c_int)
        select = api(gdi, "SelectObject", W.HGDIOBJ, W.HDC, W.HGDIOBJ)
        blit = api(gdi, "BitBlt", W.BOOL, W.HDC, C.c_int, C.c_int, C.c_int, C.c_int, W.HDC, C.c_int, C.c_int, W.DWORD)
        flush = api(gdi, "GdiFlush", W.BOOL)
        peek = api(user, "PeekMessageW", W.BOOL, C.POINTER(W.MSG), W.HWND, W.UINT, W.UINT, W.UINT)
        translate = api(user, "TranslateMessage", W.BOOL, C.POINTER(W.MSG))
        dispatch = api(user, "DispatchMessageW", C.c_ssize_t, C.POINTER(W.MSG))
        get_client = api(user, "GetClientRect", W.BOOL, W.HWND, C.POINTER(W.RECT))
        client_origin = api(user, "ClientToScreen", W.BOOL, W.HWND, C.POINTER(W.POINT))
        area, point = W.RECT(), W.POINT()
        checked(get_client(hwnd, C.byref(area)))
        checked(client_origin(hwnd, C.byref(point)))
        require((point.x, point.y, area.right, area.bottom) == geometry, "Owned client geometry differs")
        msg = W.MSG()
        phase, tick = FIRST_PHASE, 0
        frozen = static_code = False
        painted = None

        dc = checked(get_dc(hwnd))
        try:
            scratch = checked(create_dc(dc))
            try:
                surface = checked(bitmap(dc, WIDTH, HEIGHT))
                try:
                    previous = checked(select(scratch, surface))
                    try:
                        def publish():
                            checked(blit(dc, 0, 0, WIDTH, HEIGHT, scratch, 0, 0, 0x00CC0020))  # SRCCOPY
                            checked(flush())

                        while not window.stop.is_set():
                            while peek(C.byref(msg), None, 0, 0, 1):
                                translate(C.byref(msg))
                                dispatch_fixture_message(msg, hwnd, frozen, dispatch, publish)
                            if not frozen:
                                code = (nonce + phase * CODES_PER_PHASE + tick) % 256
                                # Compose synthetic content offscreen, then publish in one blit.
                                for (x, y, w, h), (b, g, r) in (
                                    ((0, 0, WIDTH, HEIGHT), (66, 66, 66)), *DIRECTION_BLOCKS, *sequence_rects(code)
                                ):
                                    bounds = W.RECT(x, y, x + w, y + h)
                                    color = checked(brush(r | g << 8 | b << 16))  # Win32 COLORREF
                                    try:
                                        checked(fill(scratch, C.byref(bounds), color))
                                    finally:
                                        delete_object(color)
                                publish()
                                if not window.ready.done():
                                    window.ready.set_result(hwnd)
                                if painted is not None:
                                    painted.set_result(None)
                                    painted = None
                            try:
                                next_phase, static_code, ack = window.commands.get(timeout=0.040)
                            except Empty:
                                if not static_code:
                                    tick = (tick + 1) % CODES_PER_PHASE
                            else:
                                frozen = next_phase is None
                                if frozen and ack is not None:
                                    ack.set_result(None)
                                if not frozen:
                                    phase, tick, painted = next_phase, 0, ack
                    finally:
                        select(scratch, previous)
                finally:
                    delete_object(surface)
            finally:
                delete_dc(scratch)
        finally:
            release_dc(hwnd, dc)
    except Exception as error:
        if not window.ready.done():
            window.ready.set_exception(error)
        window.exited.set_exception(error)
    finally:
        if hwnd:
            api(user, "DestroyWindow", W.BOOL, W.HWND)(hwnd)
        if "old" in locals():
            dpi(old)
        if not window.exited.done():
            window.exited.set_result(None)


def visible_fixture(user, api, hwnd, geometry):
    """Check only whether fixture probe points hit our HWND; do not inspect other windows."""
    window_from_point = api(user, "WindowFromPhysicalPoint", W.HWND, W.POINT)
    x, y = geometry[:2]
    return all(window_from_point(W.POINT(x + px, y + py)) == hwnd for px, py in probe_points())


def probe_points():
    for (x, y, w, h), _ in (*DIRECTION_BLOCKS, *sequence_rects(0)):
        yield x + w // 2, y + h // 2


def fixture_matches(image, nonce, phase, offset_xy, *, frozen=False):
    # Geometry and ownership metadata must be checked before calling this.
    # Compare only fixture coordinates, directly and transiently; do not
    # decode, return, or log any observed pixel or unknown sequence value.
    left, top = offset_xy
    if not (0 <= left <= image.width - WIDTH and 0 <= top <= image.height - HEIGHT and
            image.step == image.width * 3 and len(image.data) == image.height * image.step):
        return False

    def matches(blocks):
        for (x, y, w, h), bgr in blocks:
            offset = (top + y + h // 2) * image.step + (left + x + w // 2) * 3
            if any(abs(image.data[offset + channel] - expected) > BGR_TOLERANCE
                   for channel, expected in enumerate(bgr)):
                return False
        return True

    return matches(DIRECTION_BLOCKS) and any(
        matches(sequence_rects((nonce + phase * CODES_PER_PHASE + tick) % 256))
        for tick in range(1 if frozen else CODES_PER_PHASE)
    )


def classify(error, age):
    if error.code == 11:
        return "backend_timeout"
    if error.code == 16:
        return "operation_deadline"
    if age and error.code == 17:
        return "age_rejected" if error.message == "Native sample is too old" else "native_evidence_rejected"
    return "failed"


def check_round(rows):
    inconclusive = False
    for row in rows:
        if "inactive_error" in row:
            return 1
        outcome, limit = row["outcome"], row["limit_ns"]
        if row.get("aged_retention"):
            if outcome == "aged_retention_verified" and limit == LOOSE_NS:
                continue
            if outcome == "age_rejected":  # Early rejection is not evidence for either probe.
                inconclusive = True
                continue
        elif (outcome, limit == 1) in (("delivered", False), ("age_rejected", True)):
            continue
        if outcome in {"backend_timeout", "operation_deadline", "native_evidence_rejected",
                       "native_evidence_not_observed", "fixture_not_visible", "fixture_unverified",
                       "retained_samples_not_observed", "aged_retention_not_observed"}:
            inconclusive = True
        else:
            return 1
    return 77 if inconclusive else 0


def sample_metadata(frame, monitor, hwnd, geometry, method, now, *, allow_reused=False):
    source, sample, image = frame.source, frame.sample, frame.image
    bounded = method != 2  # FramePool is a native-window path, not a visible-desktop ROI.
    require(source.method == method and source.target_type == (2 if hwnd else 1) and
            source.native_id == (hwnd or monitor.native_id), "Wrong source identity or method")
    if hwnd:
        require(source.process_id == os.getpid(), "Returned window does not belong to fixture")
    if bounded:
        require(source.monitor.monitor_key == monitor.monitor_key, "Wrong physical output")
    require(tuple(asdict(source.desktop_rect).values()) == geometry, "Source rect differs")
    require((image.width, image.height, image.channels) == (*geometry[2:], 3) and
            (source.pixel_width, source.pixel_height) == geometry[2:], "Buffer geometry differs")
    require(sample.sample_id and sample.session_id and
            (sample.flags in (1, 5) or allow_reused and sample.flags == 2) and
            sample.delivered_at_ns >= sample.sampled_at_ns == source.timestamp_ns, "Inconsistent sampling metadata")
    return dict(sample=asdict(sample), qpc_observed_after_capture_ns=now,
                source=dict(method=source.method, target_type=source.target_type, scope=source.scope,
                            frame_id=source.frame_id, timestamp_ns=source.timestamp_ns, rect=geometry,
                            pixel_semantics=source.pixel_semantics, valid_fields=source.valid_fields),
                image=dict(width=image.width, height=image.height, channels=image.channels, step=image.step))


def verify_replay(seed, replay):
    before, after = seed["sample"], replay["sample"]
    require(after["flags"] == 2 and all(after[key] == before[key] for key in before
            if key not in {"flags", "delivered_at_ns"}) and
            after["delivered_at_ns"] > before["delivered_at_ns"] and
            replay["source"]["frame_id"] > seed["source"]["frame_id"],
            "Replay did not preserve the original sample or advance delivery")


def measure_case(m, user, api, monitor, target_label, method, age, diagnostics=False, retained_samples=False,
                 aged_retention=None):
    require(aged_retention is None or (aged_retention in ("pending", "replay") and method in (2, 8)
                                       and age == LOOSE_NS and not retained_samples),
            "Aged-retention probes require a 5 s limit and an owned window")
    now = raw_clock()
    client = fixture_geometry(monitor.desktop_rect)
    window = FixtureWindow(user, api, client)
    retained = retained_samples and age == LOOSE_NS
    window.start()
    result = {"target": target_label, "method": method, "limit_ns": age, "stage_ms": {}}
    if aged_retention:
        result.update(aged_retention=aged_retention, aged_retention_evidence="not_observed")
    manager = None

    def call(stage, fn):
        start = perf_counter_ns()
        try:
            return fn()
        finally:
            elapsed = (perf_counter_ns() - start) / 1_000_000
            result["stage_ms"][stage] = round(result["stage_ms"].get(stage, 0) + elapsed, 3)

    def reject(stage, error):
        # A single candidate can time out inside its first native capture.
        # Keep both the public call and the backend's actual stage in the row.
        first_timeout = stage == "connect" and error.code == 11 and error.stage == 4 and error.method == method
        require(first_timeout or error.stage == {"create": 1, "connect": 3, "capture": 4}[stage], "Error stage differs")
        if error.code == 17:
            require(error.method == method, "Stale frame error identifies the wrong method")
        # No sample exists during creation, even if the DLL reports a stale-frame code.
        outcome = "create_failed" if stage == "create" else classify(error, age)
        result.update(outcome=outcome, failure_stage=stage, error=asdict(error))

    try:
        fixture = call("fixture", window.wait)
        hwnd = fixture if method != 4 else None
        geometry = client if hwnd else tuple(asdict(monitor.desktop_rect).values())
        offset_xy = client[0] - geometry[0], client[1] - geometry[1]
        target = m.WindowTarget(hwnd, 1, os.getpid()) if hwnd else m.MonitorTarget(monitor.monitor_key)
        policy = m.CapturePolicy(diagnostics=diagnostics, max_native_sample_age_ns=age, connect_timeout_ns=4_000_000_000,
                                 capture_timeout_ns=4_000_000_000, first_frame_timeout_ns=4_000_000_000,
                                 framepool_cache=(retained or aged_retention == "replay") and method == 2,
                                 dxgi_cache=(retained or aged_retention == "replay") and method == 8)
        options = m.CaptureOptions(target=target, methods=method, policy=policy)
        try:
            manager = call("create", lambda: m.Manager(options))
        except m.CaptureException as exc:
            reject("create", exc.error)
            return result

        def fixture_visible():
            if method in (4, 8) and not visible_fixture(user, api, fixture, client):
                result["outcome"] = "fixture_not_visible"
                return False
            return True

        if not fixture_visible():
            return result
        connected = call("connect", manager.connect)
        connect_after = now() if aged_retention == "pending" else None
        if not connected:
            reject("connect", manager.last_error())
            return result
        result["selected_unit"] = manager.selected_unit_name()

        def capture(phase, stage, *, allow_reused=False, frozen=False):
            if not fixture_visible():
                return None

            def take():
                started = now()
                frame = manager.screencap()
                return started, frame, now()

            started, frame, observed = call(stage, take)
            if frame is None:
                reject("capture", manager.last_error())
                result.update(failure_qpc_before_capture_ns=started, failure_qpc_observed_after_capture_ns=observed)
                return None
            data = sample_metadata(frame, monitor, hwnd, geometry, method, observed, allow_reused=allow_reused)
            data["qpc_before_capture_ns"] = started
            native = frame.sample.native_sampled_at_ns
            comparable = frame.sample.native_clock == 1 and 0 < native <= observed
            # The return may be later than the library's final check. Only
            # age already over budget at call entry proves bad delivery.
            if age and comparable and started - native > age:
                result.update(outcome="over_age_delivered", failure_stage=stage, **data)
                return None
            if age == 1:
                result.update(outcome="strict_delivered_unexpectedly", failure_stage=stage, **data)
                return None
            if not comparable:
                result.update(outcome="native_evidence_not_observed" if not age else "failed", **data)
                return None
            if not fixture_visible():
                return None
            if not fixture_matches(frame.image, window.nonce, phase, offset_xy, frozen=frozen):
                result["outcome"] = "fixture_unverified"
                return None
            return data  # Metadata only; do not keep the binding's transient image copy.

        def capture_fixture_phase(phase, stage, *, frozen=False):
            # The connect-pending sample can predate the fixture paint, and
            # an update can race composition. Retry only a bounded number of
            # content mismatches, never native errors or unexpected delivery.
            for attempt in range(1, 5):
                result[f"{stage}_attempts"] = attempt
                data = capture(phase, stage, frozen=frozen)
                if data is not None or result.get("outcome") != "fixture_unverified" or attempt == 4:
                    return data
                result.pop("outcome")

        def wait_past(stamp):
            # No injected clock or backend timeout: allow the real QPC age to elapse.
            delay = stamp + age + 50_000_000 - now()
            if delay > 0:
                sleep(delay / 1_000_000_000)

        if aged_retention == "pending":
            # Don't consume the pending frame. A successful strict connect means
            # its timestamp is no later than this independent post-connect QPC.
            window.freeze()
            wait_past(connect_after)
            window.advance(wait_for_paint=True)
            data = capture(UPDATE_PHASE, "capture_aged_pending")  # First and only attempt is evidence.
            result["qpc_after_connect_ns"] = connect_after
            if data is not None:
                started = data["qpc_before_capture_ns"]
                verified = (started - connect_after > age and data["sample"]["flags"] == 1 and
                            data["sample"]["native_sampled_at_ns"] > connect_after and data["source"]["frame_id"] == 1)
                result.update(data, aged_retention_evidence="resampled" if verified else "not_observed",
                              outcome="aged_retention_verified" if verified else "aged_retention_not_observed")
            elif result["outcome"] == "age_rejected":
                result["outcome"] = "aged_retention_not_observed"
            return result

        first = capture_fixture_phase(FIRST_PHASE, "capture")
        if first is None:
            return result
        result.update(first)
        result["fixture_initial_verified"] = True
        replay_probe = retained or aged_retention == "replay"
        if replay_probe:
            result["connect_pending"] = "verified" if first["sample"]["flags"] == 5 else "not_observed"
            result["cache_replay"] = "not_attempted"
        window.advance(static_code=replay_probe)
        update = capture_fixture_phase(UPDATE_PHASE, "capture_update", frozen=replay_probe)
        if update is None:
            return result
        before, after = first["sample"], update["sample"]
        require(after["session_id"] == before["session_id"] and after["flags"] == 1 and
                after["sample_id"] > before["sample_id"] and
                after["native_sampled_at_ns"] > before["native_sampled_at_ns"] and
                update["source"]["frame_id"] > first["source"]["frame_id"], "Fixture update was not a new native sample")
        result.update(fixture_update_verified=True, update=update, outcome="delivered")
        if not replay_probe:
            return result

        result["cache_replay"] = "not_observed"
        window.freeze()  # No forced timeout or changes to other windows.
        seed = update
        for attempt in range(1, 4):
            sleep(0.25)
            result["replay_attempts"] = attempt
            replay = capture(UPDATE_PHASE, "capture_replay", allow_reused=True, frozen=True)
            if replay is None:
                break
            current, previous = replay["sample"], seed["sample"]
            if current["flags"] == 2:
                if current["sample_id"] == previous["sample_id"]:
                    verify_replay(seed, replay)
                    result.update(cache_replay="verified", replay_seed=seed, replay=replay)
                    break
                # An idle refresh can supply a cached sample not yet
                # delivered. Seeing it once cannot verify preservation.
                result["cache_replay"] = "seen_without_seed"
            require(current["flags"] != 5 and current["session_id"] == previous["session_id"] and
                    current["sample_id"] > previous["sample_id"] and
                    current["native_sampled_at_ns"] > previous["native_sampled_at_ns"] and
                    replay["source"]["frame_id"] > seed["source"]["frame_id"],
                    "Capture after the update did not advance in the same session")
            seed = replay
        if result["outcome"] != "delivered":
            if aged_retention == "replay" and result["outcome"] == "age_rejected":
                result["outcome"] = "aged_retention_not_observed"
            return result
        if retained:
            if result["connect_pending"] != "verified" or result["cache_replay"] != "verified":
                result["outcome"] = "retained_samples_not_observed"
            return result
        if result["cache_replay"] != "verified":
            result["outcome"] = "aged_retention_not_observed"
            return result

        # Age the exact sample already observed replaying naturally, with the
        # same manager and no new fixture paints or intervening captures.
        stamp = replay["sample"]["native_sampled_at_ns"]
        wait_past(stamp)
        late = capture(UPDATE_PHASE, "capture_aged_replay", allow_reused=True, frozen=True)
        if late is not None:
            result.update(outcome="aged_retention_not_observed", idle_delivery=late)
            return result
        if result["outcome"] != "age_rejected":
            return result
        started = result.pop("failure_qpc_before_capture_ns")
        observed = result.pop("failure_qpc_observed_after_capture_ns")
        result.update(aged_replay_error=result.pop("error"), aged_replay_qpc_ns=[started, observed])
        result.pop("failure_stage")
        if started - stamp <= age or observed - started < IDLE_TIMEOUT_FLOOR_NS:
            # Public STALE_FRAME alone can also be an old foreground sample.
            result["outcome"] = "aged_retention_not_observed"
            return result
        result["aged_retention_evidence"] = "idle_age_rejected"
        window.advance(RECOVERY_PHASE, wait_for_paint=True)
        recovery = capture_fixture_phase(RECOVERY_PHASE, "capture_recovery")
        if recovery is not None:
            current, previous = recovery["sample"], replay["sample"]
            require(current["flags"] == 1 and current["session_id"] == previous["session_id"] and
                    current["sample_id"] > previous["sample_id"] and current["native_sampled_at_ns"] > stamp and
                    recovery["source"]["frame_id"] == replay["source"]["frame_id"] + 1,
                    "New fixture paint did not recover without an intervening delivery")
            result.update(outcome="aged_retention_verified", recovery=recovery)
        elif result["outcome"] == "age_rejected":
            result["outcome"] = "aged_retention_not_observed"
        return result
    finally:
        try:
            if manager is not None:
                try:
                    # Last error is sticky. Compare snapshots rather than treating
                    # an earlier capture failure as a new cleanup failure.
                    try:
                        before = asdict(manager.last_error())
                    finally:
                        call("inactive", manager.inactive)
                    after = asdict(manager.last_error())
                    if after["code"] and after != before:
                        result["inactive_error"] = after
                    result["inactive_status"] = ("failed" if "inactive_error" in result else
                                                 "unchanged_error" if after["code"] else "ok")
                finally:
                    call("destroy", manager.close)
        finally:
            window.close()


def probe_environment(dll, expected_sha, dedicated_desktop):
    probe = ROOT / "scripts/collect-windows-display-environment.py"
    env = json.loads(subprocess.check_output([sys.executable, "-I", "-B", probe, dll], cwd=ROOT, timeout=20))
    session = env["session"]
    require(session["active_console"] and session["protocol"] == 0 and not session["remote"] and
            session["input_desktop_readable"], "Active local console/input desktop required")
    methods = 14 if dedicated_desktop else 10
    require(env["actual_dll_matches"] and env["dll_sha256"] == expected_sha and
            env["available_methods"] & methods == methods and sum(o["primary"] for o in env["outputs"]) == 1 and
            (not dedicated_desktop or len(env["outputs"]) == 2), "Loaded DLL, outputs, or method capabilities differ")
    return env


def capture_targets(outputs, dedicated_desktop):
    primary = outputs[0]
    targets = [("own_framepool", 2, primary), ("own_dxgi_roi", 8, primary)]
    if dedicated_desktop:
        targets[:0] = [("primary", 4, primary), ("secondary", 4, outputs[1])]
    return targets


def worker(dll, expected_sha, baseline, round_no, dedicated_desktop, framepool_only=False, diagnostics=False,
           retained_samples=False, aged_retention=None):
    sys.path.insert(0, str(ROOT / "bindings/python/src"))
    import maa_capture as m

    # Reuse the existing, local probe's typed Win32 signatures helper.
    spec = importlib.util.spec_from_file_location("d04_display", ROOT / "scripts/collect-windows-display-environment.py")
    display = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(display)
    require(sha(dll) == expected_sha, "DLL changed before loading")
    m.set_lib_path(dll)
    runtime = m.runtime_info()
    loaded = Path(m.lib_path())
    require(loaded.resolve(strict=True) == dll and loaded.samefile(dll) and sha(loaded) == expected_sha and
            bool(runtime.features & NATIVE_AGE) != baseline, "Loaded DLL path/hash or native age feature differs")
    user = C.WinDLL("user32", use_last_error=True)
    outputs = sorted(m.monitors().items, key=lambda item: (not item.primary, item.index))
    require(sum(item.primary for item in outputs) == 1 and (not dedicated_desktop or len(outputs) == 2),
            "Required outputs not found")
    if dedicated_desktop:
        session = display.session_info(user)
        require(session["active_console"] and session["protocol"] == 0 and not session["remote"] and
                session["input_desktop_readable"], "Active local console/input desktop required")
    emit(event="round_start", round=round_no, dll_sha256=expected_sha, runtime=asdict(runtime),
         dedicated_desktop=dedicated_desktop, diagnostics=diagnostics, retained_samples=retained_samples,
         aged_retention=aged_retention)
    counts, rows = {}, []
    for age in (0,) if baseline else (LOOSE_NS,) if aged_retention else (LOOSE_NS, 1):
        for label, method, monitor in capture_targets(outputs, dedicated_desktop):
            if framepool_only and method != 2:
                continue
            row = measure_case(m, user, display.api, monitor, label, method, age, diagnostics, retained_samples,
                               aged_retention)
            rows.append(row)
            outcome = row["outcome"]
            counts[outcome] = counts.get(outcome, 0) + 1
            emit(event="case", round=round_no, **row)
    require(sha(loaded) == expected_sha, "DLL changed during captures")
    emit(event="round_end", round=round_no, counts=counts)
    return check_round(rows)


def main(args):
    require(not (args.retained_samples or args.aged_retention) or not (args.dedicated_desktop or args.baseline),
            "Retained-sample probes require the current DLL and owned windows only")
    dll = args.dll.resolve(strict=True)
    if args.worker:
        return worker(dll, args.sha256, args.baseline, args.worker, args.dedicated_desktop, args.framepool_only,
                      args.diagnostics, args.retained_samples, args.aged_retention)
    require(args.rounds > 0, "Positive round count required")
    if args.baseline:
        require(args.sha256 and not args.manifest, "Baseline requires a known SHA-256 and no manifest")
        expected_sha = args.sha256
    else:
        require(args.manifest and not args.sha256, "Formal run requires the matching Release manifest")
        manifest_sha = sha(args.manifest)
        manifest = json.loads(args.manifest.read_bytes())
        require(args.manifest.name == "maa-capture-build-Release.json" and dll.parent.name == "Release" and
                dll.parent.parent == args.manifest.resolve().parent and manifest["system"] == "Windows" and
                manifest["architecture"] == "AMD64" and manifest["native_file"] == dll.name and
                manifest["abi"] == 4 and manifest["options"]["framepool"] == 1, "Unexpected Release manifest")
        expected_sha = manifest["native_sha256"]
        emit(event="manifest", manifest_sha256=manifest_sha, data=manifest)
    require(sha(dll) == expected_sha, "DLL SHA-256 mismatch")
    env = probe_environment(dll, expected_sha, args.dedicated_desktop)
    runtime = env["runtime"]
    require(bool(runtime["features"] & NATIVE_AGE) != args.baseline, "Native age feature differs")
    if not args.baseline:
        require((runtime["abi_version"], runtime["version"], runtime["commit"], runtime["platform"], runtime["architecture"]) ==
                (manifest["abi"], manifest["version"], manifest["commit"], "windows", "x64"), "Runtime/manifest mismatch")
    emit(event="environment_before", time=datetime.now().astimezone().isoformat(), **env)
    codes = []
    for number in range(1, args.rounds + 1):
        start = perf_counter_ns()
        try:
            cmd = [sys.executable, "-I", "-B", Path(__file__).resolve(), dll, "--sha256", expected_sha, "--worker", str(number)]
            if args.baseline:
                cmd.append("--baseline")
            if args.dedicated_desktop:
                cmd.append("--dedicated-desktop")
            if args.framepool_only:
                cmd.append("--framepool-only")
            if args.diagnostics:
                cmd.append("--diagnostics")
            if args.retained_samples:
                cmd.append("--retained-samples")
            if args.aged_retention:
                cmd.extend(("--aged-retention", args.aged_retention))
            code = subprocess.run(cmd, cwd=ROOT, timeout=55).returncode
        except subprocess.TimeoutExpired:
            code = 124
        codes.append(code)
        emit(event="worker_exit", round=number, code=code, process_ms=round((perf_counter_ns() - start) / 1_000_000, 3))
    require(probe_environment(dll, expected_sha, args.dedicated_desktop) == env and sha(dll) == expected_sha,
            "Display environment or DLL changed")
    if not args.baseline:
        require(sha(args.manifest) == manifest_sha, "Manifest changed")
    emit(event="environment_and_artifacts_unchanged", worker_codes=codes,
         time=datetime.now().astimezone().isoformat())
    return 1 if any(code not in (0, 77) for code in codes) else 77 if 77 in codes else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path)
    parser.add_argument("--manifest", type=Path)
    parser.add_argument("--baseline", action="store_true")
    parser.add_argument("--sha256")
    parser.add_argument("--rounds", type=int, default=3)
    parser.add_argument("--diagnostics", action="store_true", help="Enable native diagnostics including FramePool wait timing")
    retention = parser.add_mutually_exclusive_group()
    retention.add_argument("--retained-samples", action="store_true",
                           help="Probe connect-pending delivery and natural cache replay of owned windows at 5 s")
    retention.add_argument("--aged-retention", choices=("pending", "replay"),
                           help="Age a pending sample or a naturally replayed cache on owned windows at 5 s")
    targets = parser.add_mutually_exclusive_group()
    targets.add_argument("--framepool-only", action="store_true", help="Only test the owned FramePool window")
    targets.add_argument("--dedicated-desktop", action="store_true",
                        help="Add full-output DXGI only after explicitly confirming a dedicated, non-sensitive desktop")
    parser.add_argument("--worker", type=int, help=argparse.SUPPRESS)
    try:
        sys.exit(main(parser.parse_args()))
    except (OSError, RuntimeError, ValueError, KeyError, subprocess.SubprocessError) as error:
        emit(event="failure", error=str(error))
        sys.exit(1)
