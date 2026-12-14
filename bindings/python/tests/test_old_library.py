"""Verify that an explicitly supplied ABI 2 library is rejected before setup."""
import ctypes
import sys

from maa_capture import runtime_info, set_lib_path

path = sys.argv[1]
old = ctypes.CDLL(path)
old.MaaWSGetAbiVersion.argtypes = []
old.MaaWSGetAbiVersion.restype = ctypes.c_uint32
assert old.MaaWSGetAbiVersion() == 2, "Pass an ABI 2 library"
set_lib_path(path)
try:
    runtime_info()
except RuntimeError as error:
    assert "expected ABI 3, got 2" in str(error), str(error)
else:
    raise AssertionError("ABI 2 library was not rejected")
print("ABI 2 library rejected before configuring ABI 3 signatures")
