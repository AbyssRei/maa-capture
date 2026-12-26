"""Verify an unpacked SDK using only its installed headers, library and samples."""
from pathlib import Path
import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
import tarfile
import tempfile
from abi_header import ABI_HEADER, abi_version


def verify_no_binding_mask_fixtures(sdk):
    if not sdk.is_dir():
        raise RuntimeError("SDK archive is missing the maa-capture root")
    leaks = [path for path in ("tests/binding_mask", "bindings/rust/tests/binding_mask.rs")
             if os.path.lexists(sdk / path)]
    csharp_test = "bindings/csharp/test/TestProgram.cs"
    # Keep the existing C# test in the SDK; only its fixture-only entry point is forbidden.
    if (sdk / csharp_test).is_file() and b'"--mask-fixture"' in (sdk / csharp_test).read_bytes():
        leaks.append(f"{csharp_test} (--mask-fixture)")
    if leaks:
        raise RuntimeError("SDK contains test-only binding mask fixtures: " + ", ".join(leaks))


def verify_library(sdk, platform):
    manifests = list(sdk.rglob("build-manifest.json"))
    if len(manifests) != 1:
        raise RuntimeError("SDK build manifest is missing")
    info = json.loads(manifests[0].read_text(encoding="utf-8"))
    abi = abi_version((sdk / ABI_HEADER).read_bytes())
    if type(info.get("abi")) is not int or info["abi"] != abi:
        raise RuntimeError(f"SDK manifest ABI {info.get('abi')} differs from installed header ABI {abi}")
    binaries = list(sdk.rglob(info["native_file"]))
    if len(binaries) != 1 or hashlib.sha256(binaries[0].read_bytes()).hexdigest() != info["native_sha256"]:
        raise RuntimeError("SDK binary hash differs from build manifest")
    if platform == "windows-x64":
        return info

    binary = binaries[0]
    if platform == "linux-x64":
        loader_name = expected = f"libmaa-capture.so.{abi}"
        inspector = [shutil.which("objdump") or "llvm-objdump", "-p"]
    else:
        loader_name = f"libmaa-capture.{abi}.dylib"
        expected = f"@rpath/{loader_name}"
        otool = shutil.which("otool")
        inspector = [otool, "-D"] if otool else ["llvm-objdump", "--macho", "--dylib-id"]
    output = subprocess.check_output([*inspector, str(binary)], text=True)
    if platform == "linux-x64":
        identities = re.findall(r"^\s*SONAME[ \t]+(\S+)[ \t]*$", output, re.MULTILINE)
    else:
        identities = [line.strip() for line in output.splitlines()[1:] if line.strip()]
    if identities != [expected]:
        raise RuntimeError(f"SDK loader identity mismatch: expected {expected}, got {identities}")
    alias = binary.with_name(loader_name)
    if not alias.is_file() or hashlib.sha256(alias.read_bytes()).hexdigest() != info["native_sha256"]:
        raise RuntimeError(f"SDK loader path missing or does not match the binary: {alias.name}")
    print(f"SDK ABI {abi} loader identity verified: {expected}", flush=True)
    return info


def consume(sdk,work,major):
    prefix=sdk.as_posix()
    (work/"CMakeLists.txt").write_text(f'''cmake_minimum_required(VERSION 3.21)
project(sdk_consumer LANGUAGES C CXX)
find_package(maa-capture {major} CONFIG REQUIRED)
add_executable(c_consumer "{prefix}/sample/external_c_manager.c")
target_link_libraries(c_consumer PRIVATE maa-capture::maa-capture)
add_executable(cpp_consumer "{prefix}/sample/external_cpp_interface.cpp")
target_link_libraries(cpp_consumer PRIVATE maa-capture::maa-capture)
''',encoding="utf-8")
    build=work/"build"
    subprocess.run(["cmake","-S",str(work),"-B",str(build),f"-DCMAKE_PREFIX_PATH={sdk}"],check=True)
    subprocess.run(["cmake","--build",str(build),"--config","Release","--parallel"],check=True)
    env=os.environ.copy()
    env["PATH"]=str(sdk/"bin")+os.pathsep+env.get("PATH","")
    for name in ("c_consumer","cpp_consumer"):
        binary=build/"Release"/(name+".exe") if os.name=="nt" else build/name
        subprocess.run([str(binary)],env=env,check=True)
if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__);p.add_argument("folder",type=Path)
    p.add_argument("--platform",required=True,choices=("windows-x64","linux-x64","macos-arm64"));a=p.parse_args()
    assets=list(a.folder.glob(f"maa-capture-v*-{a.platform}.*"))
    if len(assets)!=1:raise RuntimeError("Expected one SDK asset")
    with tempfile.TemporaryDirectory(prefix="maa-sdk-") as folder:
        root=Path(folder)
        if assets[0].suffix==".7z":subprocess.run(["7z","x",str(assets[0].resolve()),"-o"+str(root)],check=True)
        else:
            with tarfile.open(assets[0]) as archive:archive.extractall(root,filter="data")
        sdk=root/"maa-capture"
        verify_no_binding_mask_fixtures(sdk)
        info=verify_library(sdk,a.platform)
        work=root/"consumer";work.mkdir();consume(sdk,work,info["version"].split(".")[0])
