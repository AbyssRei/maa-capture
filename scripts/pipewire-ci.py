"""Validate the isolated CTest inventory and report only this run's diagnostics."""
from pathlib import Path
import json
import os
import re
import subprocess
import sys
import time
import xml.etree.ElementTree as ET

FIXTURES = Path(__file__).resolve().parents[1] / "tests" / "pipewire"
sys.path.insert(0, str(FIXTURES))
from diagnostics import bounded_log, bounded_stream

MIB = 1024 * 1024
BUDGET = 16 * MIB
# Intentionally independent of the executor: deleting a scenario must fail CI.
STATES = {"pipewire_state", "pipewire_commit_direct-policy", "pipewire_commit_cancel", "pipewire_commit_deadline",
          "pipewire_commit_format", "pipewire_commit_choice", "pipewire_commit_identity",
          "pipewire_commit_early_link", "pipewire_fd_start_failure",
          "pipewire_route_paused", "pipewire_route_intermediate", "pipewire_route_last",
          "pipewire_route_error_text", "pipewire_route_query_failure", "pipewire_route_pause_return", "pipewire_route_resume_return",
          "pipewire_route_empty_pool", "pipewire_route_first", "pipewire_route_error", "pipewire_route_budget", "pipewire_route_unknown",
          "pipewire_fd_inactive", "pipewire_fd_close", "pipewire_fd_reuse", "pipewire_fd_error",
          "pipewire_fd_loop_failure", "pipewire_fd_context_failure",
          "pipewire_fd_manager_loop_failure", "pipewire_fd_manager_context_failure"}
PROTOCOL = {"pipewire_protocol"}
LIFECYCLE = {"lifecycle", "lifecycle-cancel", "lifecycle-grant", "cancel-disconnect-error"}
POLICY = {"commit-idle-strict", "commit-idle-cache", "connect-publish-strict", "connect-publish-cache", "fresh-consumed", "fresh-consumed-age",
          "publish-strict", "publish-cache", "strict-switch-idle", "cache-switch-idle",
          "strict-resize-idle", "cache-resize-idle", "strict-pause-idle", "cache-pause-idle",
          "first-invalidated", "cache-cycle", "strict-age-new", "cache-age-new", "python-cache", "python-strict", "cached-consecutive", "strict-first", "cache-first", "cache-wrong",
          "strict-fresh", "strict-age", "cache-fresh-age", "cache-age-valid", "cache-deadline", "cache-cancel",
          "cache-switch", "cache-remove", "cache-disconnect", "cache-reconnect"}
SCENARIOS = {"normal", "fresh", "age", "short", "wrong-order-control", "color-only",
             "format-cycle", "deadline", "cancel", "strict-consecutive", "route-queued", "route-flush-failure",
             "override-autoconnect", "override-trailing",
             "route-extra-waiting", "route-extra-pending", "route-extra-cached", "route-extra-removed",
             "route-replaced", "route-relinked",
             "connect-error", "rollback-error", "conversion-format",
             "registry-disconnect", "conversion-pause", "override-node", "override-node-fd", "override-props",
             "override-same", "override-same-props", "override-ok", "override-duplicate", "override-bad",
             "override-delete", "override-fallback", "override-move", "override-legacy", "override-rule", "override-rule-move",
             "identity-invalid", "identity-missing", "identity-missing-fd", "identity-same", "identity-same-number",
             "identity-replacement", "identity-first-timeout", "identity-restart", "identity-dual", "identity-dual-failure",
             "fd-errors", "fd-destroy", "fd-inactive", "fd-rollback", "fd-timeout", "fd-keep", "fd-reuse"} | {
    f"{event}-{phase}" for event in ("switch", "resize", "remove", "server")
    for phase in ("before-request", "waiting", "first-pending")
}


def require_exact(actual, expected):
    if set(actual) != expected or len(actual) != len(expected):
        raise ValueError(f"Expected {sorted(expected)}, got {actual[:32]}")


def validate_junit(path, expected):
    # Inspect the original CTest XML before creating any bounded artifact copies.
    if not path.is_file() or path.is_symlink() or path.stat().st_size > 8 * MIB:
        raise ValueError(f"Missing, linked or oversized report: {path.name}")
    root = ET.parse(path).getroot()
    if root.tag != "testsuite":
        raise ValueError("Expected a CTest testsuite")
    cases = list(root.iter("testcase"))
    require_exact([case.get("name") for case in cases], expected)
    # CTest emits these three counters even on success, but can omit errors.
    if (int(root.get("tests", -1)) != len(cases)
            or any(int(root.get(key, -1)) for key in ("failures", "skipped", "disabled"))
            or int(root.get("errors", 0)) != 0):
        raise ValueError("Inconsistent or unsuccessful JUnit totals")
    for case in cases:
        if case.get("status") != "run" or any(case.find(tag) is not None for tag in ("failure", "error", "skipped")):
            raise ValueError(f"Test did not pass: {case.get('name')}")


def lines(path):
    if not path.is_file():
        return []
    if path.is_symlink() or path.stat().st_size > 65536:
        raise ValueError(f"Invalid control file: {path.name}")
    return path.read_text(encoding="utf-8").splitlines()


def diagnostic_lines(path):
    # Only summaries may recover from damaged metadata; acceptance uses lines().
    try:
        return lines(path)
    except (ValueError, OSError):
        print(f"- Cannot read diagnostic metadata: {path.name}")
        return None


def executor_names(option="--list-scenarios"):
    return subprocess.check_output([sys.executable, "-B", str(FIXTURES / "regression.py"),
                                    option], text=True).splitlines()


def diagnostic_files(report, scenario):
    for name in ("environment.txt", "current.txt", "passed.txt", "lifecycle.txt", "policy.txt", "started.txt"):
        yield report / name, 65536
    roots = diagnostic_lines(report / "runtime.txt") or []
    if scenario in SCENARIOS | LIFECYCLE | POLICY and len(roots) == 1 and re.fullmatch(r"/tmp/pwt-[a-z0-9_]+", roots[0]):
        root = Path(roots[0])
        directory = root / scenario
        if not root.is_symlink() and not directory.is_symlink():
            for name in ("scenario.log", "pipewire.log", "wireplumber.log", "producer.log",
                         "captures.log", "dump.log", "graph.json"):
                yield directory / name, MIB // 2 if name == "graph.json" else MIB
    for name in ("state.xml", "protocol.xml", "protocol.log", "state.log", "build.log", "configure.log"):
        yield report / name, 4 * MIB


def collect(report, scenario):
    # Upload only this fresh allowlisted directory; never the raw working tree.
    dest = report / "upload"
    dest.mkdir(mode=0o700)
    remaining = BUDGET
    for source, limit in diagnostic_files(report, scenario):
        try:
            if source.is_symlink() or not source.is_file():
                continue
            if remaining < 128:
                print(f"- Diagnostic budget exhausted; omitted {source.name}")
                continue
            with source.open("rb") as stream:
                size = os.fstat(stream.fileno()).st_size
                data = bounded_log(stream, min(limit, remaining))
            name = source.name
            if len(data) < size and source.suffix in (".xml", ".json"):
                name += ".truncated.txt"
            remaining -= len(data)
            with (dest / name).open("xb") as out:
                out.write(data)
        except OSError as error:
            print(f"- Cannot copy {source.name}: {error.strerror}")


def summarize(report):
    print("### PipeWire regression")
    for group, expected in (("state", STATES), ("protocol", PROTOCOL)):
        try:
            validate_junit(report / f"{group}.xml", expected)
        except (ET.ParseError, ValueError, OSError):
            print(f"- {group} CTest: missing, invalid or failed")
        else:
            print(f"- {group} CTest: {len(expected)}/{len(expected)} passed")
    current = diagnostic_lines(report / "current.txt") or []
    failed = None
    for label, file, expected in (("Protocol scenarios", "passed", SCENARIOS),
                                  ("Lifecycle", "lifecycle", LIFECYCLE), ("Policy", "policy", POLICY)):
        completed = diagnostic_lines(report / f"{file}.txt")
        # A valid partial list can identify the interrupted scenario. A corrupt
        # list cannot, even if it happens to decode as UTF-8.
        if completed is None or len(expected.intersection(completed)) != len(completed):
            print(f"- {label}: completion count unavailable (invalid {file}.txt)")
            continue
        if len(current) == 1 and current[0] in expected and current[0] not in completed:
            failed = current[0]
        print(f"- {label}: {len(completed)}/{len(expected)} unique completions")
    if failed:
        print(f"- First incomplete scenario: `{failed}`")
    if os.environ.get("MWS_PW_FAILED") == "true":
        collect(report, failed)
    started = lines(report / "started.txt")
    if started:
        print(f"- Elapsed: {int(time.time()) - int(started[0])} s")
    print("```text", *lines(report / "environment.txt"), "```", sep="\n")


def main():
    report = Path(os.environ["MWS_PW_REPORT"])
    match sys.argv[1]:
        case "log":
            data = bounded_stream(sys.stdin.buffer, 4 * MIB)
            (report / sys.argv[2]).write_bytes(data)
            sys.stdout.buffer.write(data)
        case "inventory":
            require_exact(executor_names(), SCENARIOS)
            require_exact(executor_names("--list-lifecycle"), LIFECYCLE)
            require_exact(executor_names("--list-policy"), POLICY)
            data = subprocess.check_output(["ctest", "--test-dir", sys.argv[2], "-L", "pipewire", "--show-only=json-v1"])
            require_exact([test["name"] for test in json.loads(data)["tests"]], STATES | PROTOCOL)
        case "state":
            validate_junit(report / "state.xml", STATES)
        case "protocol":
            validate_junit(report / "protocol.xml", PROTOCOL)
            require_exact(lines(report / "passed.txt"), SCENARIOS)
            require_exact(lines(report / "lifecycle.txt"), LIFECYCLE)
            require_exact(lines(report / "policy.txt"), POLICY)
        case "summary":
            summarize(report)
        case _:
            raise SystemExit("unknown check")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, OSError, ET.ParseError) as error:
        if sys.argv[1] != "summary":
            raise SystemExit(str(error))
        print(f"- Diagnostic collection incomplete: {error}")
