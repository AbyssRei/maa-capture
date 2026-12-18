"""Verify the ABI 3 to ABI 4 break using historical and current C callers.

The historical caller is relinked, not a binary-compatibility test. It must
reject ABI 4 before using other entry points; ABI 3 is not compatible.
"""
from pathlib import Path
import argparse
import ctypes
import os
import re
import struct
import subprocess
import sys
import tempfile
import tarfile

ROOT = Path(__file__).resolve().parents[1]
BASELINE = "07f9222ea372d1813f08f2e1fe6ed23129722f03"
REMOVED = {"MaaWSManagerCreateAdvanced", "MaaWSManagerCreateWithPolicy"}


def declarations(text):
    return set(re.findall(r"MAA_WS_EXPORT\s+[^;]*?\b(MaaWS\w+)\s*\(", text))


def exported_names(path):
    if os.name != "nt":
        command = ["nm", "-gU", str(path)] if sys.platform == "darwin" else ["nm", "-D", "--defined-only", str(path)]
        output = subprocess.check_output(command, text=True)
        return {m.group(1) for line in output.splitlines()
                if (m := re.search(r"\b_?(MaaWS\w+)(?:@@?\S+)?$", line))}
    # Read the PE export name table directly; dumpbin is not necessarily on PATH.
    data = path.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3c)[0]
    assert data[pe:pe + 4] == b"PE\0\0"
    sections, optional_size = struct.unpack_from("<H12xH", data, pe + 6)
    optional = pe + 24
    magic = struct.unpack_from("<H", data, optional)[0]
    assert magic in (0x10b, 0x20b)
    export_rva = struct.unpack_from("<I", data, optional + (112 if magic == 0x20b else 96))[0]
    table = optional + optional_size
    def offset(rva):
        for i in range(sections):
            virtual_size, address, raw_size, raw = struct.unpack_from("<IIII", data, table + 40 * i + 8)
            if address <= rva < address + max(virtual_size, raw_size):
                return raw + rva - address
        raise ValueError(f"Unmapped PE RVA {rva:#x}")
    export = offset(export_rva)
    count, names_rva = struct.unpack_from("<I4xI", data, export + 24)
    names = offset(names_rva)
    result = set()
    for i in range(count):
        start = offset(struct.unpack_from("<I", data, names + 4 * i)[0])
        name = data[start:data.index(b"\0", start)].decode("ascii")
        if name.startswith("MaaWS"):
            result.add(name)
    return result


def build_abi3(destination):
    # Keep the old source and its build products outside the current checkout.
    destination.mkdir(parents=True, exist_ok=False)
    archive = destination / "source.tar"
    source = destination / "source"
    build = destination / "build"
    subprocess.run(["git", "archive", "--format=tar", "-o", str(archive), BASELINE], cwd=ROOT, check=True)
    with tarfile.open(archive) as tar:
        tar.extractall(source, filter="data")
    (source / "SOURCE_COMMIT").write_text(BASELINE + "\n", encoding="ascii")
    subprocess.run(["cmake", "-S", str(source), "-B", str(build), "-A", "x64",
                    "-DMWS_BUILD_TESTS=OFF", "-DMWS_BUILD_SAMPLES=OFF", "-DMWS_ENABLE_FRAMEPOOL=OFF"], check=True)
    subprocess.run(["cmake", "--build", str(build), "--config", "Release", "--parallel"], check=True)
    subprocess.run(["cmake", "--install", str(build), "--config", "Release", "--prefix", str(destination / "sdk")], check=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", type=Path, required=True)
    parser.add_argument("--build-abi3", type=Path, help="Also build the frozen Windows x64 SDK in a new directory")
    args = parser.parse_args()
    prefix = args.prefix.resolve()
    with tempfile.TemporaryDirectory(prefix="maa-abi-cutover-") as directory:
        source = Path(directory)
        for name in ("include/maa-capture/CaptureTypes.h", "include/maa-capture/MaaWSCustomScreencap.h", "sample/external_c_manager.c"):
            content = subprocess.check_output(["git", "show", f"{BASELINE}:{name}"], cwd=ROOT)
            path = source / "old" / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_bytes(content)
        old_header = (source / "old/include/maa-capture/MaaWSCustomScreencap.h").read_text(encoding="utf-8")
        new_header = (prefix / "include/maa-capture/MaaWSCustomScreencap.h").read_text(encoding="utf-8")
        old_symbols = declarations(old_header)
        assert len(old_symbols) == 27 and REMOVED <= old_symbols, "Unexpected ABI 3 baseline exports"
        expected = old_symbols - REMOVED
        assert declarations(new_header) == expected, "ABI 4 declarations differ from the 25-symbol cutover"
        library_name = "maa-capture.dll" if os.name == "nt" else "libmaa-capture.dylib" if sys.platform == "darwin" else "libmaa-capture.so"
        library_path = prefix / ("bin" if os.name == "nt" else "lib") / library_name
        actual = exported_names(library_path)
        assert actual == expected, f"ABI 4 exports: missing {sorted(expected - actual)}, extra {sorted(actual - expected)}"
        library = ctypes.CDLL(str(library_path))
        library.MaaWSGetAbiVersion.restype = ctypes.c_uint32
        assert library.MaaWSGetAbiVersion() == 4, "Installed library is not ABI 4"
        for name in REMOVED:
            assert not hasattr(library, name), f"Retired symbol is still loadable: {name}"

        caller = (source / "old/sample/external_c_manager.c").read_text(encoding="utf-8")
        guard = "    if (MaaWSGetAbiVersion() != MAA_WS_ABI_VERSION) return 1;"
        assert guard in caller
        old_options = caller.replace(guard, "    if (MaaWSGetAbiVersion() != 4) return 4;")
        old_options = old_options.replace("    if (!manager) { fprintf(stderr, \"%s\\n\", error.message); return 2; }", "    if (manager) { MaaWSManagerDestroy(manager); return 5; }\n    return error.code == MAA_WS_INVALID_ARGUMENT ? 0 : 6;")
        assert old_options != caller and "return error.code == MAA_WS_INVALID_ARGUMENT" in old_options
        (source / "old/sample/old_options.c").write_text(old_options, encoding="utf-8")

        current = (ROOT / "sample/external_c_manager.c").read_text(encoding="utf-8")
        marker = "    MaaWSManagerDestroy(manager); /* frame remains valid */"
        assert marker in current
        short_probe = '''    {
        struct { MaaWSFrameSampleInfo value; unsigned char canary[16]; } guarded, before;
        memset(&guarded, 0xa5, sizeof(guarded));
        guarded.value.struct_size = 56;
        memcpy(&before, &guarded, sizeof(guarded));
        if (!frame || MaaWSFrameGetSampleInfo(frame, &guarded.value) || memcmp(&guarded, &before, sizeof(guarded))) ok = 0;
        memset(&guarded, 0, sizeof(guarded));
        guarded.value.struct_size = sizeof(guarded.value);
        if (!frame || !MaaWSFrameGetSampleInfo(frame, &guarded.value)) ok = 0;
    }
'''
        (source / "current.c").write_text(current.replace(marker, short_probe + marker), encoding="utf-8")
        (source / "CMakeLists.txt").write_text('''cmake_minimum_required(VERSION 3.21)
project(abi_cutover LANGUAGES C)
find_package(maa-capture CONFIG REQUIRED)
add_executable(legacy_c old/sample/external_c_manager.c)
add_executable(old_options old/sample/old_options.c)
foreach(target legacy_c old_options)
  target_include_directories(${target} BEFORE PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/old/include")
  target_link_libraries(${target} PRIVATE maa-capture::maa-capture)
endforeach()
add_executable(current current.c)
target_link_libraries(current PRIVATE maa-capture::maa-capture)
''', encoding="utf-8")
        # Compile-time assertions make the historical and current sizes explicit.
        for path, options, sample in ((source / "old/sample/old_options.c", 832, 56), (source / "current.c", 880, 64)):
            with path.open("a", encoding="utf-8") as f:
                f.write(f'\ntypedef char check_options_size[(sizeof(MaaWSCaptureOptions) == {options}) ? 1 : -1];\n')
                f.write(f'typedef char check_sample_size[(sizeof(MaaWSFrameSampleInfo) == {sample}) ? 1 : -1];\n')
        build = source / "build"
        subprocess.run(["cmake", "-S", str(source), "-B", str(build), f"-DCMAKE_PREFIX_PATH={prefix}"], check=True)
        subprocess.run(["cmake", "--build", str(build), "--config", "Release", "--parallel"], check=True)
        env = os.environ.copy()
        for variable, folder in (("PATH", "bin"), ("LD_LIBRARY_PATH", "lib"), ("DYLD_LIBRARY_PATH", "lib")):
            env[variable] = str(prefix / folder) + os.pathsep + env.get(variable, "")
        def executable(name):
            return build / (f"Release/{name}.exe" if os.name == "nt" else name)
        result = subprocess.run([str(executable("legacy_c"))], env=env, check=False)
        assert result.returncode == 1, f"ABI 3 caller should reject ABI 4, got {result.returncode}"
        for name in ("old_options", "current"):
            subprocess.run([str(executable(name))], env=env, check=True)
    if args.build_abi3:
        build_abi3(args.build_abi3.resolve())
    print("ABI 4 exports and current caller verified; ABI 3 version, options and short sample rejected")


if __name__ == "__main__":
    main()
