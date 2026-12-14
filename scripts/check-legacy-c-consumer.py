"""Verify explicit rejection of ABI 2 callers using the pre-ABI 3 C headers.

This is a relinked C caller test, not binary compatibility with ABI 2 libraries.
"""
from pathlib import Path
import argparse
import ctypes
import os
import re
import sys
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--ref", default="1c99b891")
    args = parser.parse_args()
    prefix = args.prefix.resolve()
    with tempfile.TemporaryDirectory(prefix="maa-legacy-c-") as directory:
        source = Path(directory)
        for name in ("include/maa-capture/CaptureTypes.h", "include/maa-capture/MaaWSCustomScreencap.h", "sample/external_c_manager.c"):
            content = subprocess.check_output(["git", "show", f"{args.ref}:{name}"], cwd=ROOT)
            path = source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        # Keep the real old caller intact: its version guard must exit 1.
        # Separately bypass that guard to exercise the old short sample structure.
        baseline_header = (source / "include/maa-capture/MaaWSCustomScreencap.h").read_text(encoding="utf-8")
        current_header = (prefix / "include/maa-capture/MaaWSCustomScreencap.h").read_text(encoding="utf-8")
        symbols = lambda text: set(re.findall(r"MAA_WS_EXPORT\s+[^;]*?\b(MaaWS\w+)\s*\(", text))
        baseline_symbols = symbols(baseline_header)
        assert baseline_symbols and baseline_symbols == symbols(current_header), "C export declarations changed from ABI 2"
        library_name = "maa-capture.dll" if os.name == "nt" else "libmaa-capture.dylib" if sys.platform == "darwin" else "libmaa-capture.so"
        library = ctypes.CDLL(str(prefix / ("bin" if os.name == "nt" else "lib") / library_name))
        missing = sorted(name for name in baseline_symbols if not hasattr(library, name))
        assert not missing, f"Missing ABI 2 exported symbols: {missing}"
        caller = (source / "sample/external_c_manager.c").read_text(encoding="utf-8")
        guard = "    if (MaaWSGetAbiVersion() != MAA_WS_ABI_VERSION) return 1;"
        assert guard in caller
        caller = caller.replace(guard, "    if (MaaWSGetAbiVersion() != 3) return 4;")
        probe = '''    {
        struct { MaaWSFrameSampleInfo value; unsigned char canary[16]; } guarded, before;
        memset(&guarded, 0xa5, sizeof(guarded));
        guarded.value.struct_size = sizeof(guarded.value);
        memcpy(&before, &guarded, sizeof(guarded));
        if (MaaWSFrameGetSampleInfo(frame, &guarded.value) || memcmp(&guarded, &before, sizeof(guarded))) ok = 0;
    }
'''
        marker = "    MaaWSManagerDestroy(manager); /* frame remains valid */"
        assert marker in caller
        (source / "sample/short_sample.c").write_text(caller.replace(marker, probe + marker), encoding="utf-8")
        (source / "CMakeLists.txt").write_text('''cmake_minimum_required(VERSION 3.21)
project(legacy_c LANGUAGES C)
find_package(maa-capture CONFIG REQUIRED)
add_executable(legacy_c sample/external_c_manager.c)
target_include_directories(legacy_c BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(legacy_c PRIVATE maa-capture::maa-capture)
add_executable(short_sample sample/short_sample.c)
target_include_directories(short_sample BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include")
target_link_libraries(short_sample PRIVATE maa-capture::maa-capture)
''', encoding="utf-8")
        build = source / "build"
        subprocess.run(["cmake", "-S", str(source), "-B", str(build), f"-DCMAKE_PREFIX_PATH={prefix}"], check=True)
        subprocess.run(["cmake", "--build", str(build), "--config", "Release", "--parallel"], check=True)
        env = os.environ.copy()
        env["PATH"] = str(prefix / "bin") + os.pathsep + env.get("PATH", "")
        env["LD_LIBRARY_PATH"] = str(prefix / "lib") + os.pathsep + env.get("LD_LIBRARY_PATH", "")
        executable = build / "Release/legacy_c.exe" if os.name == "nt" else build / "legacy_c"
        result = subprocess.run([str(executable)], env=env, check=False)
        assert result.returncode == 1, f"ABI 2 caller should reject ABI 3, got {result.returncode}"
        probe = build / "Release/short_sample.exe" if os.name == "nt" else build / "short_sample"
        subprocess.run([str(probe)], env=env, check=True)
    print("ABI 2 caller rejected ABI 3; short sample struct rejected without writes; declarations unchanged")
