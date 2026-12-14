"""Read the C ABI generation declared in a source or installed header."""
import re

ABI_HEADER = "include/maa-capture/CaptureTypes.h"


def abi_version(header: bytes) -> int:
    versions = re.findall(rb"^#define[ \t]+MAA_WS_ABI_VERSION[ \t]+([1-9][0-9]*)u[ \t\r]*$", header, re.MULTILINE)
    if len(versions) != 1:
        raise RuntimeError(f"Expected exactly one ABI version in {ABI_HEADER}")
    return int(versions[0])
