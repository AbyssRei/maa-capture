"""Run the MSVC x64 Debug cancellation race with the Windows SDK debugger."""

import argparse
import os
from pathlib import Path
import re
import subprocess


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cdb", type=Path)
    parser.add_argument("probe", type=Path)
    parser.add_argument("dll", type=Path)
    args = parser.parse_args()
    cdb, probe, dll = (p.resolve(strict=True) for p in (args.cdb, args.probe, args.dll))
    env = os.environ.copy()
    env["PATH"] = str(dll.parent) + os.pathsep + env["PATH"]

    request = "maa_capture!mws::CaptureCancellation::request"

    def debug(commands):
        return subprocess.run(
            [str(cdb), "-sins", "-y", str(dll.parent), "-c", commands, str(probe)],
            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True, encoding="utf-8", errors="replace", env=env, timeout=20,
        ).stdout

    assembly = debug(f"uf {request}; q")
    # Resolve the actual post-load breakpoint rather than hard-code an address
    # tied to one compiler build. Only accept an out-of-line atomic load.
    instructions = re.findall(r"(?m)^([0-9a-f`]+)\s+[0-9a-f]+\s+(.*)$", assembly)
    entry = re.search(rf"(?m)^{re.escape(request)}:\s*\n([0-9a-f`]+)", assembly)
    if not entry:
        raise SystemExit("Could not resolve CaptureCancellation::request in the Debug DLL")
    loads = [i for i, (_, insn) in enumerate(instructions[:-1]) if insn.startswith("call") and "?load?" in insn]
    if len(loads) != 1:
        raise SystemExit("Expected one out-of-line atomic load in MSVC x64 Debug's request()")
    address = lambda value: int(value.replace("`", ""), 16)
    offset = address(instructions[loads[0] + 1][0]) - address(entry[1])
    if offset <= 0:
        raise SystemExit("Could not resolve the initial epoch load")

    trace = debug(
        f'bu cancel_epoch_interleave!cancel_epoch_enter_b; bp /1 {request}+0x{offset:x}; g; '
        '.echo epoch_load_stopped; r rax; ~. f; eb cancel_epoch_interleave!cancel_epoch_allow_a_return 1; '
        'g; .echo epoch_b_stopped; ~* u; g; q'
    )
    observed = re.search(
        r"epoch_load_stopped\s*\nrax=0*4\b.*?epoch_b_stopped\s*\n.*?B entered capture callback\s*\n"
        r"(epoch probe: A=\d B=\d accepted=\d code=\d+ stage=\d+ captures=\d+ releases=\d+ stops=\d+)",
        trace, re.S,
    )
    if not observed or trace.count(" hit\n") < 2 or str(dll).casefold() not in trace.casefold():
        print(trace)
        raise SystemExit("CDB did not observe both rendezvous with the expected DLL and initial capture epoch")
    print(f"request observed A's epoch=4; B entered capture before the request resumed\n{observed[1]}")
    return 0 if observed[1] == "epoch probe: A=1 B=1 accepted=0 code=0 stage=0 captures=3 releases=3 stops=0" else 1


if __name__ == "__main__":
    raise SystemExit(main())
