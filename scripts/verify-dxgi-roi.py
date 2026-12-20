"""Rebuild and verify ROI in an existing Windows Release / FramePool ON build.

Run from a local interactive desktop. Only metadata is collected. Exit 0 if
both modes pass, 77 if only natural replay is unobserved, 1 on any failure.
"""
import argparse
from datetime import datetime
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
from time import perf_counter

ROOT = Path(__file__).resolve().parents[1]


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def digest(files):
    return hashlib.sha256(json.dumps(files, sort_keys=True).encode()).hexdigest()


def inputs():
    # Conservative local source snapshot: all library sources/headers (not
    # just Windows ones), CMake inputs and the ROI translation unit.
    paths = [ROOT / p for p in ("CMakeLists.txt", "tests/windows_dxgi_window_roi.cpp")]
    for directory in ("cmake", "include", "source"):
        paths.extend(p for p in (ROOT / directory).rglob("*") if p.is_file())
    return {p.relative_to(ROOT).as_posix(): sha(p) for p in paths}


def git(*args):
    return subprocess.check_output(["git", "--no-optional-locks", *args], cwd=ROOT)


def stamp():
    return datetime.now().astimezone().isoformat(timespec="milliseconds")


def line(log, prefix):
    matches = [s.removeprefix(prefix) for s in log.splitlines() if s.startswith(prefix)]
    require(len(matches) == 1, f"Expected one {prefix!r} line, found {len(matches)}")
    return matches[0]


def probe_environment(dll):
    result = subprocess.check_output([sys.executable, "-I", "-B",
        ROOT / "scripts/collect-windows-display-environment.py", dll], cwd=ROOT, timeout=40)
    env = json.loads(result)
    session = env["session"]
    require(session["active_console"] and session["protocol"] == 0 and not session["remote"] and
            session["input_desktop_readable"], "An active local console/input desktop is required")
    return env


def verify(build):
    cache = build / "CMakeCache.txt"
    config = dict(re.findall(r"^([^/#\n][^:\n]*):\w+=(.*)$", cache.read_text(encoding="utf-8"), re.M))
    require(Path(config["CMAKE_HOME_DIRECTORY"]).samefile(ROOT) and
            config["CMAKE_GENERATOR"].startswith("Visual Studio ") and config["CMAKE_GENERATOR_PLATFORM"] == "x64" and
            "Release" in config["CMAKE_CONFIGURATION_TYPES"].split(";") and
            config["MWS_ENABLE_FRAMEPOOL"] == config["MWS_BUILD_DESKTOP_TESTS"] == "ON" and
            config["MWS_FRAMEPOOL_SDK_AVAILABLE"] == "1", "Unexpected existing CMake configuration")
    settings = sha(cache)
    snapshot = inputs()
    head = git("rev-parse", "HEAD").decode().strip()
    dirty = git("status", "--porcelain", "--untracked-files=normal")
    print(f"build_start={stamp()} head={head} dirty={bool(dirty)} "
          f"tracked_diff_sha256={hashlib.sha256(git('diff', '--binary', 'HEAD')).hexdigest()}", flush=True)
    print(f"build_inputs={len(snapshot)} sha256={digest(snapshot)} cmake_cache_sha256={settings} "
          f"roi_source_sha256={snapshot['tests/windows_dxgi_window_roi.cpp']}", flush=True)
    # Force compilation/link without cleaning this build tree or changing CMake options.
    subprocess.run(["cmake", "--build", build, "--config", "Release", "--target", "maa_capture_dxgi_window_roi",
                    "--parallel", "4", "--", "/p:ForceRebuild=true"], cwd=ROOT, check=True)
    require(inputs() == snapshot and sha(cache) == settings and git("rev-parse", "HEAD").decode().strip() == head,
            "Source inputs, HEAD or CMake cache changed during build")
    print(f"build_end={stamp()} build_inputs_and_cache_unchanged=true", flush=True)

    manifest = build / "maa-capture-build-Release.json"
    exe = build / "Release/maa_capture_dxgi_window_roi.exe"
    dll = exe.with_name("maa-capture.dll")
    artifacts = {p: sha(p) for p in (exe, dll, manifest)}
    data = json.loads(manifest.read_bytes())
    require(data["native_file"] == dll.name and data["native_sha256"] == artifacts[dll] and
            data["options"]["framepool"] == 1 and data["abi"] == 4 and data["system"] == "Windows" and
            data["commit"] == head + ("-dirty" if dirty else ""), "Build manifest mismatch")
    print("manifest=" + json.dumps(data))
    for p, value in artifacts.items():
        print(f"artifact_sha256 {value} {p.relative_to(build)}")

    print(f"environment_start={stamp()}")
    env = probe_environment(dll)
    print("environment=" + json.dumps(env))
    runtime = env["runtime"]
    require(env["actual_dll_matches"] and env["dll_sha256"] == artifacts[dll] and
            (runtime["abi_version"], runtime["version"], runtime["commit"], runtime["platform"], runtime["architecture"]) ==
            (data["abi"], data["version"], data["commit"], "windows", "x64") and
            runtime["features"] & 0x10, "Environment runtime does not match manifest/FramePool ON")
    caps = next(c for c in env["caps"] if c["method"] == 8)
    expected_runtime = (f"abi={data['abi']} features={runtime['features']:#x} version={data['version']} "
                        f"commit={data['commit']} platform=windows architecture=x64")
    expected_caps = (f"available_methods={env['available_methods']:#x} method=8 available={caps['available']} "
                     f"scopes={caps['scopes']} flags={caps['flags']:#x}")

    counts = {"controlled_pass": 0, "natural_pass": 0, "natural_not_observed": 0, "failed": 0}
    for round_no in range(1, 4):
        for mode, args in (("controlled", []), ("natural", ["--natural-replay"])):
            print(f"round={round_no} mode={mode} started={stamp()}", flush=True)
            start = perf_counter()
            try:
                result = subprocess.run([exe, "--expect-dll", dll, *args], cwd=exe.parent,
                    stdout=subprocess.PIPE, stderr=subprocess.STDOUT, encoding="utf-8", errors="replace", timeout=40)
            except subprocess.TimeoutExpired:
                counts["failed"] += 1
                print(f"ended={stamp()} watchdog=40s", flush=True)
                continue
            print(f"ended={stamp()} exit={result.returncode} process_ms={(perf_counter()-start)*1000:.3f}")
            print(result.stdout, end="", flush=True)
            loaded = Path(line(result.stdout, "loaded_dll="))
            require(loaded.resolve(strict=True) == dll.resolve(strict=True) and loaded.samefile(dll) and
                    sha(loaded) == data["native_sha256"] and all(sha(p) == h for p, h in artifacts.items()),
                    "Actual loaded DLL path/SHA-256 or frozen artifact mismatch")
            require(line(result.stdout, "runtime ") == expected_runtime and
                    line(result.stdout, "capabilities ") == expected_caps, "EXE runtime or capability mismatch")
            print(f"loaded_dll_path_and_sha256_verified={artifacts[dll]}")
            if result.returncode == 0 and line(result.stdout, f"{mode}_replay=").startswith("verified;"):
                counts[f"{mode}_pass"] += 1
            elif result.returncode == 77 and mode == "natural" and any(s.startswith("natural_replay=not_observed;")
                    for s in result.stdout.splitlines()):
                counts["natural_not_observed"] += 1
            else:
                counts["failed"] += 1

    require(probe_environment(dll) == env, "Environment metadata changed during acceptance")
    require(inputs() == snapshot and sha(cache) == settings and all(sha(p) == h for p, h in artifacts.items()),
            "Inputs/settings or artifacts changed during acceptance")
    print(f"verified_end={stamp()} environment_inputs_and_artifacts_unchanged=true counts={json.dumps(counts)}")
    return 1 if counts["failed"] else 77 if counts["natural_not_observed"] else 0


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path, help="Existing Visual Studio x64 build directory")
    try:
        sys.exit(verify(parser.parse_args().build.resolve(strict=True)))
    except (OSError, RuntimeError, KeyError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
