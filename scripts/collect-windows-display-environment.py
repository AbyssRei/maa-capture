"""Read-only Windows native acceptance preflight. Run with python -I -B.

No capture, monitor device path/name, machine/user name or session ID is printed.
The display path is matched to the SDK monitor by GDI source name in memory.
"""
import argparse
import ctypes as C
from ctypes import wintypes as W
from dataclasses import asdict
import hashlib
import json
from pathlib import Path
import struct
import sys


class Luid(C.Structure):
    _fields_ = [("low", W.DWORD), ("high", W.LONG)]

    def hex(self):
        return f"{self.high & 0xffffffff:08x}:{self.low:08x}"


class Rational(C.Structure):
    _fields_ = [("numerator", W.UINT), ("denominator", W.UINT)]


class Source(C.Structure):
    _fields_ = [("adapter", Luid), ("id", W.UINT), ("mode", W.UINT), ("flags", W.UINT)]


class Target(C.Structure):
    _fields_ = [("adapter", Luid), ("id", W.UINT), ("mode", W.UINT),
                ("technology", W.UINT), ("rotation", W.UINT), ("scaling", W.UINT),
                ("refresh", Rational), ("scanline", W.UINT), ("available", W.BOOL),
                ("flags", W.UINT)]


class DisplayPath(C.Structure):
    _fields_ = [("source", Source), ("target", Target), ("flags", W.UINT)]


class Mode(C.Structure):
    # DISPLAYCONFIG_MODE_INFO (union of target/source/desktop image modes).
    _fields_ = [("type", W.UINT), ("id", W.UINT), ("adapter", Luid), ("data", C.c_uint64 * 6)]


class Header(C.Structure):
    _fields_ = [("type", W.UINT), ("size", W.UINT), ("adapter", Luid), ("id", W.UINT)]


class SourceName(C.Structure):
    _fields_ = [("header", Header), ("name", W.WCHAR * 32)]


class MonitorInfo(C.Structure):
    _fields_ = [("size", W.DWORD), ("monitor", W.RECT), ("work", W.RECT),
                ("flags", W.DWORD), ("device", W.WCHAR * 32)]


def api(dll, name, result, *args):
    fn = getattr(dll, name)
    fn.restype, fn.argtypes = result, args
    return fn


def check(code):
    if code:
        raise OSError(f"DisplayConfig status={code}")


def display_paths(user):
    sizes = api(user, "GetDisplayConfigBufferSizes", W.LONG, W.UINT,
                C.POINTER(W.UINT), C.POINTER(W.UINT))
    query = api(user, "QueryDisplayConfig", W.LONG, W.UINT, C.POINTER(W.UINT),
                C.POINTER(DisplayPath), C.POINTER(W.UINT), C.POINTER(Mode), C.c_void_p)
    info = api(user, "DisplayConfigGetDeviceInfo", W.LONG, C.POINTER(Header))
    assert C.sizeof(DisplayPath) == 72 and C.sizeof(Mode) == 64
    for _ in range(3):
        n, m = W.UINT(), W.UINT()
        check(sizes(2, C.byref(n), C.byref(m)))  # QDC_ONLY_ACTIVE_PATHS
        paths, modes = (DisplayPath * n.value)(), (Mode * m.value)()
        result = query(2, C.byref(n), paths, C.byref(m), modes, None)
        if result == 122:  # ERROR_INSUFFICIENT_BUFFER: topology changed
            continue
        check(result)
        rows = []
        for path in paths[:n.value]:
            src, dst = path.source, path.target
            name = SourceName(Header(1, C.sizeof(SourceName), src.adapter, src.id))
            check(info(C.byref(name.header)))
            rows.append((name.name.casefold(), dict(source_luid=src.adapter.hex(), source_id=src.id,
                target_luid=dst.adapter.hex(), target_id=dst.id, technology=dst.technology,
                path_rotation=dst.rotation, refresh=[dst.refresh.numerator, dst.refresh.denominator])))
        return rows
    raise RuntimeError("Active display topology changed repeatedly")


def session_info(user):
    kernel = C.WinDLL("kernel32", use_last_error=True)
    wts = C.WinDLL("wtsapi32", use_last_error=True)
    sid = W.DWORD()
    if not api(kernel, "ProcessIdToSessionId", W.BOOL, W.DWORD, C.POINTER(W.DWORD))(
            api(kernel, "GetCurrentProcessId", W.DWORD)(), C.byref(sid)):
        raise C.WinError(C.get_last_error())
    console = api(kernel, "WTSGetActiveConsoleSessionId", W.DWORD)()
    buf, length = C.c_void_p(), W.DWORD()
    protocol = None
    if api(wts, "WTSQuerySessionInformationW", W.BOOL, C.c_void_p, W.DWORD, C.c_int,
           C.POINTER(C.c_void_p), C.POINTER(W.DWORD))(None, sid, 16, C.byref(buf), C.byref(length)):
        try:
            if length.value >= 2:
                protocol = C.cast(buf, C.POINTER(W.USHORT))[0]
        finally:
            api(wts, "WTSFreeMemory", None, C.c_void_p)(buf)
    desktop = api(user, "OpenInputDesktop", W.HANDLE, W.DWORD, W.BOOL, W.DWORD)(0, False, 1)
    if desktop:
        api(user, "CloseDesktop", W.BOOL, W.HANDLE)(desktop)
    return dict(active_console=sid.value == console, protocol=protocol, remote=bool(
        api(user, "GetSystemMetrics", C.c_int, C.c_int)(0x1000)), input_desktop_readable=bool(desktop))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("dll", type=Path, help="Explicit local maa-capture.dll")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    sys.path.insert(0, str(root / "bindings/python/src"))
    import maa_capture as m

    dll = args.dll.resolve(strict=True)
    m.set_lib_path(dll)
    runtime = asdict(m.runtime_info())
    loaded = Path(m.lib_path())
    if not loaded.samefile(dll):
        raise RuntimeError("Loaded DLL differs from requested DLL")
    user = C.WinDLL("user32", use_last_error=True)
    get_monitor = api(user, "GetMonitorInfoW", W.BOOL, W.HMONITOR, C.POINTER(MonitorInfo))
    paths = display_paths(user)
    outputs = []
    for monitor in m.monitors().items:
        info = MonitorInfo(C.sizeof(MonitorInfo))
        if not get_monitor(monitor.native_id, C.byref(info)):
            raise C.WinError(C.get_last_error())
        matches = [data for name, data in paths if name == info.device.casefold()]
        if len(matches) != 1:
            raise RuntimeError("Active path is missing or ambiguous for a monitor")
        outputs.append(dict(index=monitor.index, primary=bool(monitor.primary), rect=asdict(monitor.desktop_rect),
                            pixel=[monitor.pixel_width, monitor.pixel_height], scale=[monitor.scale_x, monitor.scale_y],
                            rotation=monitor.rotation, valid_fields=monitor.valid_fields, **matches[0]))
    report = dict(runtime=runtime, actual_dll_matches=True, dll_sha256=hashlib.sha256(loaded.read_bytes()).hexdigest(),
                  os_build=sys.getwindowsversion().build, python_bits=struct.calcsize("P") * 8,
                  available_methods=m.available_methods(), caps=[asdict(m.method_capabilities(bit)) for bit in
                  (1, 2, 4, 8, 16, 32)], session=session_info(user), outputs=outputs)
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
