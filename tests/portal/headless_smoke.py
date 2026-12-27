#!/usr/bin/env python3
"""Headless xdg-desktop-portal ScreenCast smoke test (synthetic environment).

Run inside dbus-run-session with absolute producer executable, formal Linux
library and Python binding directory. A scripted org.freedesktop.impl.portal
ScreenCast backend is driven through the real xdg-desktop-portal frontend over
a private PipeWire daemon. This is not real desktop Portal acceptance.

Exit 77 means the controlled headless environment is incomplete; it is not a
pass. Any assertion failure or exit code other than 0/77 is a failure.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import tempfile
import time

TARGET_PIPEWIRE = 3
METHOD_PIPEWIRE = 1 << 6
TIMEOUT = 11
STAGE_CONNECT = 3
BACKEND_NAME = "org.freedesktop.impl.portal.Smoke"
PORTAL_NAME = "org.freedesktop.portal.Desktop"
LOOPBACK_MARKER = "No new PipeWire frame"


class EnvironmentBlocked(RuntimeError):
    pass


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def verify_bgr_pattern(pixels, width, height):
    """Validate the producer's BGRA->BGR test pattern and return its sequence."""
    count = width * height
    require(isinstance(pixels, (bytes, bytearray)) and len(pixels) == count * 3,
            f"unexpected BGR payload size {len(pixels)} for {width}x{height}")
    seq = pixels[0] if isinstance(pixels, (bytes, bytearray)) else 0
    require(seq > 0, "frame sequence zero; did the producer emit a fresh frame?")
    expected = bytearray(count * 3)
    pos = 0
    for index in range(count):
        expected[pos] = seq
        expected[pos + 1] = seq ^ 0x5A
        expected[pos + 2] = index % 251
        pos += 3
    require(bytes(pixels) == bytes(expected), "BGR pixel pattern mismatch")
    return seq


def parse_portal_start(results):
    """Return the single stream node and optional v6 pipewire-serial."""
    streams = results.get("streams") if hasattr(results, "get") else None
    require(streams is not None and len(streams) == 1,
            f"expected exactly one ScreenCast stream, got {streams!r}")
    entry = streams[0]
    require(len(entry) == 2, f"invalid stream entry {entry!r}")
    node = int(entry[0])
    require(0 < node < 0xFFFFFFFF, f"invalid stream node {node}")
    props = entry[1] or {}
    serial = int(props.get("pipewire-serial", 0))
    return node, serial


def require_fail_closed(ok, error):
    """The documented contract refuses a restricted Portal FD with TIMEOUT."""
    if ok:
        raise AssertionError("restricted Portal FD unexpectedly captured a frame; update docs/tests")
    code = int(getattr(error, "code", 0))
    stage = int(getattr(error, "stage", 0))
    if code != TIMEOUT or stage != STAGE_CONNECT:
        raise AssertionError(
            f"restricted Portal FD returned code={code} stage={stage}, expected TIMEOUT/connect"
        )
    return code, stage


def write_portal_files(portals):
    portals = Path(portals)
    portals.mkdir(parents=True, exist_ok=True)
    (portals / "smoke.portal").write_text(
        "[portal]\n"
        f"DBusName={BACKEND_NAME}\n"
        "Interfaces=org.freedesktop.impl.portal.ScreenCast;\n"
        "UseIn=smoke;\n",
        encoding="utf-8",
    )
    (portals / "portals.conf").write_text(
        "[preferred]\n"
        "org.freedesktop.impl.portal.ScreenCast=smoke\n",
        encoding="utf-8",
    )


def read_bounded(path, limit):
    size = path.stat().st_size
    with path.open("rb") as stream:
        if size <= limit:
            return stream.read()
        half = limit // 2
        head = stream.read(half)
        stream.seek(size - (limit - len(head)))
        tail = stream.read()
    return head + f"\n[truncated; original={size} bytes]\n".encode() + tail


def wait_until(predicate, description, timeout=8.0, interval=0.05):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        result = predicate()
        if result:
            return result
        time.sleep(interval)
    raise AssertionError(f"timed out waiting for {description}")


def backend_main(node_id, serial, ready_token):
    import dbus
    import dbus.mainloop.glib
    import dbus.service
    from gi.repository import GLib

    dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
    bus = dbus.SessionBus()
    name = dbus.service.BusName(BACKEND_NAME, bus)
    main_iface = "org.freedesktop.impl.portal.ScreenCast"
    obj_path = "/org/freedesktop/portal/desktop"
    kept = []

    class Request(dbus.service.Object):
        def __init__(self, path):
            super().__init__(bus, path)

        @dbus.service.method("org.freedesktop.impl.portal.Request",
                             in_signature="", out_signature="")
        def Close(self):
            self.remove_from_connection()

    class Session(dbus.service.Object):
        def __init__(self, path):
            super().__init__(bus, path)

        @dbus.service.method("org.freedesktop.impl.portal.Session",
                             in_signature="", out_signature="")
        def Close(self):
            self.remove_from_connection()

    class ScreenCast(dbus.service.Object):
        def __init__(self):
            super().__init__(bus, obj_path)

        @staticmethod
        def properties():
            return dbus.Dictionary({
                "version": dbus.UInt32(6),
                "AvailableSourceTypes": dbus.UInt32(1),
                "AvailableCursorModes": dbus.UInt32(1),
            }, signature="sv")

        @dbus.service.method("org.freedesktop.DBus.Properties",
                             in_signature="ss", out_signature="v")
        def Get(self, interface, prop):
            return self.properties()[prop]

        @dbus.service.method("org.freedesktop.DBus.Properties",
                             in_signature="s", out_signature="a{sv}")
        def GetAll(self, interface):
            return self.properties()

        @dbus.service.method("org.freedesktop.DBus.Properties",
                             in_signature="ssv", out_signature="")
        def Set(self, interface, prop, value):
            raise dbus.exceptions.DBusException("Read-only backend properties")

        @dbus.service.method(main_iface, in_signature="oosa{sv}",
                             out_signature="ua{sv}")
        def CreateSession(self, handle, session_handle, app_id, options):
            kept.append(Request(handle))
            kept.append(Session(session_handle))
            return dbus.UInt32(0), dbus.Dictionary({}, signature="sv")

        @dbus.service.method(main_iface, in_signature="oosa{sv}",
                             out_signature="ua{sv}")
        def SelectSources(self, handle, session_handle, app_id, options):
            kept.append(Request(handle))
            return dbus.UInt32(0), dbus.Dictionary({}, signature="sv")

        @dbus.service.method(main_iface, in_signature="oossa{sv}",
                             out_signature="ua{sv}")
        def Start(self, handle, session_handle, app_id, parent_window, options):
            kept.append(Request(handle))
            props = dbus.Dictionary({
                "size": dbus.Struct((dbus.Int32(64), dbus.Int32(48)), signature="ii"),
                "source_type": dbus.UInt32(1),
                "pipewire-serial": dbus.UInt64(serial),
            }, signature="sv")
            streams = dbus.Array([(dbus.UInt32(node_id), props)],
                                 signature="(ua{sv})")
            return dbus.UInt32(0), dbus.Dictionary({
                "streams": streams,
                "persist_mode": dbus.UInt32(0),
            }, signature="sv")

    backend = ScreenCast()  # keep the service object alive until process exit
    loop = GLib.MainLoop()
    timer = GLib.timeout_add_seconds(120, loop.quit)
    Path(ready_token).write_text("ready", encoding="utf-8")
    try:
        loop.run()
    finally:
        GLib.source_remove(timer)
        del backend, name, kept


def graph(env):
    result = subprocess.run(["pw-dump"], env=env, capture_output=True, text=True,
                            timeout=5, check=True)
    return json.loads(result.stdout)


def policy_ready(policy, env):
    if policy.poll() is not None:
        raise AssertionError(f"wireplumber exited {policy.returncode}")
    try:
        items = graph(env)
    except (subprocess.SubprocessError, json.JSONDecodeError):
        return False
    clients = {item["id"] for item in items
               if item.get("type") == "PipeWire:Interface:Client"
               and str((item.get("info") or {}).get("props", {}).get("pipewire.sec.pid"))
               == str(policy.pid)}
    return any(item.get("type") == "PipeWire:Interface:Metadata"
               and (item.get("props") or {}).get("metadata.name") == "sm-settings"
               and (item.get("props") or {}).get("client.id") in clients
               for item in items)


def write_environment(path, env, portal_binary):
    lines = [
        f"python={sys.version.split()[0]}",
        f"platform={sys.platform}",
        f"xdg_current_desktop={env.get('XDG_CURRENT_DESKTOP', '')}",
        f"portal_binary={portal_binary}",
    ]
    for command, args in (("pipewire", ["pipewire", "--version"]),
                          ("wireplumber", ["wireplumber", "--version"]),
                          ("pw-dump", ["pw-dump", "--version"]),
                          ("dbus-daemon", ["dbus-daemon", "--version"]),
                          ("xdg-desktop-portal", [portal_binary, "--version"])):
        try:
            result = subprocess.run(args, env=env, capture_output=True, text=True, timeout=5)
            value = (result.stdout or result.stderr).strip().splitlines()
            lines.append(f"{command}={value[0] if value else 'unknown'}")
        except (OSError, subprocess.SubprocessError) as exc:
            lines.append(f"{command}=unavailable ({exc})")
    Path(path).write_text("\n".join(lines) + "\n", encoding="utf-8")


def save_diagnostics(report, root, logs):
    report = Path(report)
    report.mkdir(parents=True, exist_ok=True)
    environment = root / "environment.txt"
    if environment.is_file():
        shutil.copyfile(environment, report / "environment.txt")
    for name, path in logs.items():
        if path.is_file():
            (report / f"{name}.log").write_bytes(read_bounded(path, 1024 * 1024))


def stop_children(children):
    for _, child in reversed(children):
        try:
            os.killpg(child.pid, signal.SIGTERM)
        except ProcessLookupError:
            pass
    for _, child in reversed(children):
        try:
            child.wait(timeout=5)
        except subprocess.TimeoutExpired:
            try:
                os.killpg(child.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            child.wait(timeout=5)


def main(argv):
    if len(argv) == 5 and argv[1] == "--backend":
        return backend_main(int(argv[2]), int(argv[3]), argv[4])
    if len(argv) != 4:
        print("usage: headless_smoke.py ABS_PRODUCER ABS_LIBRARY ABS_BINDINGS", file=sys.stderr)
        return 2
    if not os.environ.get("DBUS_SESSION_BUS_ADDRESS"):
        return blocked("run with dbus-run-session -- python3 -B ...")
    producer, library, bindings = (Path(value).resolve() for value in argv[1:4])
    for role, path in (("producer", producer), ("library", library), ("bindings", bindings)):
        if not path.exists():
            print(f"missing {role}: {path}", file=sys.stderr)
            return 2
    report = os.environ.get("MWS_PORTAL_REPORT") or None
    try:
        run_smoke(producer, library, bindings, report)
    except EnvironmentBlocked as exc:
        return blocked(exc)
    return 0


def blocked(reason):
    print(f"ENVIRONMENT_BLOCKED (77): {reason}", flush=True)
    return 77


def run_smoke(producer, library, bindings, report):
    root = Path(tempfile.mkdtemp(prefix="pws-", dir="/tmp"))
    runtime = root / "run"
    runtime.mkdir()
    logs = {name: root / "logs" / f"{name}.log" for name in
            ("pipewire", "wireplumber", "producer", "backend", "portal")}
    logs["pipewire"].parent.mkdir()
    portals = root / "portals"
    write_portal_files(portals)
    env = os.environ.copy()
    env.update({
        "XDG_RUNTIME_DIR": str(runtime),
        "XDG_CONFIG_HOME": str(root / "config"),
        "XDG_DATA_HOME": str(root / "data"),
        "XDG_CACHE_HOME": str(root / "cache"),
        "XDG_CURRENT_DESKTOP": "smoke",
        "XDG_DESKTOP_PORTAL_DIR": str(portals),
        "PIPEWIRE_DEBUG": "3",
    })
    for name in ("WAYLAND_DISPLAY", "DISPLAY", "PULSE_SERVER", "PIPEWIRE_REMOTE",
                 "PIPEWIRE_RUNTIME_DIR", "PIPEWIRE_CORE"):
        env.pop(name, None)
    children = []
    failed = None

    def start(name, args, cwd=None, child_env=None):
        active_env = env.copy()
        if child_env:
            active_env.update(child_env)
        log = logs[name].open("wb")
        try:
            child = subprocess.Popen(args, cwd=cwd or root, env=active_env, stdout=log,
                                     stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                     start_new_session=True)
        finally:
            log.close()
        children.append((name, child))
        return child

    portal_binary = next((candidate for candidate in (
        os.environ.get("MWS_PORTAL_BINARY"),
        shutil.which("xdg-desktop-portal"),
        "/usr/libexec/xdg-desktop-portal",
    ) if candidate and Path(candidate).is_file()), None)
    if portal_binary is None:
        raise EnvironmentBlocked("xdg-desktop-portal frontend binary not found")
    for command in ("pipewire", "wireplumber", "pw-dump"):
        if shutil.which(command) is None:
            raise EnvironmentBlocked(f"{command} not found")
    try:
        import dbus
        import dbus.mainloop.glib
        from gi.repository import GLib
    except ImportError as exc:
        raise EnvironmentBlocked(f"Python D-Bus/GLib bindings unavailable: {exc}") from exc

    try:
        write_environment(root / "environment.txt", env, portal_binary)
        print("phase=setup", flush=True)
        pw = start("pipewire", ["pipewire"])
        wait_until(lambda: pw.poll() is None and (runtime / "pipewire-0").is_socket(),
                   "private PipeWire socket")
        policy = start("wireplumber", ["wireplumber", "-p", "policy"])
        wait_until(lambda: policy_ready(policy, env), "WirePlumber policy")
        work = root / "work"
        work.mkdir()
        producer_proc = start("producer", [str(producer)], cwd=work,
                              child_env={"PIPEWIRE_DEBUG": "2"})

        def producer_target():
            if producer_proc.poll() is not None:
                raise AssertionError(f"producer exited {producer_proc.returncode}")
            text = read_bounded(logs["producer"], 256 * 1024).decode(errors="replace")
            return next((int(line.split("=", 1)[1]) for line in text.splitlines()
                         if line.startswith("target=")), None)

        target = wait_until(producer_target, "producer node")
        print(f"producer_node={target}", flush=True)

        def producer_serial():
            if producer_proc.poll() is not None:
                raise AssertionError(f"producer exited {producer_proc.returncode}")
            try:
                items = graph(env)
            except (subprocess.SubprocessError, json.JSONDecodeError):
                return None
            for item in items:
                if (item.get("type") == "PipeWire:Interface:Node"
                        and item.get("id") == target):
                    value = int((item.get("info") or {}).get("props", {}).get("object.serial", 0))
                    if value:
                        return value
            return None

        serial = wait_until(producer_serial, "producer object.serial")
        print(f"producer_serial={serial}", flush=True)

        ready_token = root / "backend.ready"
        backend_proc = start(
            "backend",
            [sys.executable, os.path.abspath(__file__), "--backend",
             str(target), str(serial), str(ready_token)],
        )
        wait_until(lambda: ready_token.is_file() or backend_proc.poll() is not None,
                   "scripted backend ready")
        require(ready_token.is_file(), f"scripted backend exited {backend_proc.returncode}")
        portal_proc = start("portal", [portal_binary, "--replace", "--verbose"])
        dbus.mainloop.glib.DBusGMainLoop(set_as_default=True)
        bus = dbus.SessionBus()
        wait_until(lambda: portal_proc.poll() is None and bus.name_has_owner(PORTAL_NAME),
                   "xdg-desktop-portal name", timeout=10)

        def invoke(method, *args, timeout=10):
            loop = GLib.MainLoop()
            state = {"received": [], "handle": None, "timed_out": False}

            def on_response(response, results, path=None):
                state["received"].append((path, int(response), results))
                if state["handle"] is not None and path == state["handle"]:
                    loop.quit()

            def timed_out():
                state["timed_out"] = True
                loop.quit()
                return False

            receiver = bus.add_signal_receiver(
                on_response, "Response", "org.freedesktop.portal.Request",
                path_keyword="path", bus_name=PORTAL_NAME)
            timer = None
            try:
                state["handle"] = str(method(*args))
                timer = GLib.timeout_add_seconds(timeout, timed_out)
                while True:
                    match = [item for item in state["received"]
                             if item[0] == state["handle"]]
                    if match:
                        return match[0][1], match[0][2]
                    if state["timed_out"]:
                        raise AssertionError(f"no Request.Response for {state['handle']}")
                    loop.run()
            finally:
                if timer is not None:
                    GLib.source_remove(timer)
                bus.remove_signal_receiver(receiver, "Response",
                                           "org.freedesktop.portal.Request")

        portal_proxy = bus.get_object(PORTAL_NAME, "/org/freedesktop/portal/desktop")
        screencast = dbus.Interface(portal_proxy, "org.freedesktop.portal.ScreenCast")
        response, results = invoke(
            screencast.CreateSession,
            dbus.Dictionary({
                "handle_token": dbus.String("smokecreate1"),
                "session_handle_token": dbus.String("smokesession1"),
            }, signature="sv"))
        require(response == 0, f"CreateSession response {response}")
        session = str(results["session_handle"])
        require(session.startswith("/org/freedesktop/portal/desktop/session/"),
                f"unexpected session handle {session}")
        print(f"portal_create_session=ok", flush=True)

        response, _ = invoke(
            screencast.SelectSources, session,
            dbus.Dictionary({
                "types": dbus.UInt32(1),
                "multiple": dbus.Boolean(False),
                "handle_token": dbus.String("smokeselect2"),
            }, signature="sv"))
        require(response == 0, f"SelectSources response {response}")
        print("portal_select_sources=ok", flush=True)

        response, results = invoke(
            screencast.Start, session, "",
            dbus.Dictionary({"handle_token": dbus.String("smokestart3")}, signature="sv"))
        require(response == 0, f"Start response {response}")
        stream_node, stream_serial = parse_portal_start(results)
        require(stream_node == target, f"portal returned node {stream_node}, expected {target}")
        require(stream_serial == serial,
                f"portal returned pipewire-serial {stream_serial}, expected {serial}")
        print(f"portal_start=ok stream_node={stream_node} stream_serial={stream_serial}", flush=True)

        remote = portal_proxy.OpenPipeWireRemote(
            session, dbus.Dictionary({}, signature="sv"),
            dbus_interface="org.freedesktop.portal.ScreenCast")
        fd = int(remote.take())
        require(fd >= 0, f"invalid OpenPipeWireRemote fd {fd}")
        print(f"portal_open_pipewire_remote=ok fd={fd}", flush=True)

        # The SDK and its PipeWire client use the same private runtime directory.
        os.environ.update(env)
        os.environ["PIPEWIRE_DEBUG"] = "0"
        os.environ["MAA_WS_LIB"] = str(library)
        sys.path.insert(0, str(bindings))
        from maa_capture import (CaptureOptions, CapturePolicy, Manager, PipeWireTarget,
                                 available_methods, runtime_info)
        info = runtime_info()
        require(info.abi_version == 4 and info.platform == "linux",
                f"unexpected runtime {info}")
        require(info.features & 4096 and available_methods() & METHOD_PIPEWIRE,
                "formal library does not declare PipeWire method and cache feature")
        print(f"runtime features={info.features} version={info.version} "
              f"commit={info.commit} platform={info.platform}", flush=True)

        limits = CapturePolicy(diagnostics=True, connect_timeout_ns=10_000_000_000,
                               first_frame_timeout_ns=10_000_000_000,
                               capture_timeout_ns=10_000_000_000)
        print("phase=positive_control", flush=True)
        positive = Manager(CaptureOptions(
            target=PipeWireTarget(fd=-1, node_id=target),
            methods=Manager.METHOD_PIPEWIRE, policy=limits))
        try:
            require(positive.connect(), f"positive daemon connect failed: {positive.last_error()}")
            frame = positive.screencap()
            require(frame is not None, f"positive daemon capture failed: {positive.last_error()}")
            require(frame.source.method == METHOD_PIPEWIRE, f"unexpected method {frame.source.method}")
            require(frame.source.source_key == f"pipewire:node:{target}",
                    f"unexpected source key {frame.source.source_key}")
            require((frame.image.width, frame.image.height, frame.image.channels) == (64, 48, 3),
                    f"unexpected frame layout {(frame.image.width, frame.image.height)}")
            seq = verify_bgr_pattern(frame.image.data, frame.image.width, frame.image.height)
            print(f"positive_control=ok frame={frame.image.width}x{frame.image.height} "
                  f"method={frame.source.method} sequence={seq}", flush=True)
        finally:
            positive.close()
        wait_until(lambda: not any(
            item.get("type") == "PipeWire:Interface:Node"
            and (item.get("info") or {}).get("props", {}).get("media.class") == "Stream/Input/Video"
            for item in graph(env)), "positive stream removal", timeout=5)

        print("phase=restricted_portal_fd", flush=True)
        restricted = Manager(CaptureOptions(
            target=PipeWireTarget(fd=fd, node_id=stream_node),
            methods=Manager.METHOD_PIPEWIRE, policy=limits))
        try:
            ok = restricted.connect()
            error = restricted.last_error()
            require(not ok, "restricted Portal FD unexpectedly connected")
            code, stage = require_fail_closed(ok, error)
            print(f"restricted_portal_fd=fail_closed code={code} stage={stage} "
                  f"message={error.message!r}", flush=True)
            require(LOOPBACK_MARKER in str(error.message), f"unexpected error message {error.message!r}")
        finally:
            restricted.close()

        print("RESULT: PASS (synthetic headless xdg-desktop-portal frontend smoke; "
              "not real desktop Portal acceptance)", flush=True)
    except BaseException as exc:
        failed = exc
        raise
    finally:
        stop_children(children)
        if failed is not None:
            for name, path in logs.items():
                if path.is_file():
                    text = read_bounded(path, 64 * 1024).decode(errors="replace")
                    print(f"==== {name} log (bounded) ====\n{text}", flush=True)
        if report:
            save_diagnostics(report, root, logs)
            if failed is not None:
                (Path(report) / "failure.txt").write_text(
                    f"{type(failed).__name__}: {failed}\n", encoding="utf-8")
        shutil.rmtree(root, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
