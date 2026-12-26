"""ABI 2 manager. Every returned frame owns copied bytes and frozen metadata."""
from __future__ import annotations
import ctypes as C
from dataclasses import dataclass
import logging
import threading
from . import _ffi as F, _loader
from ._types import *
MaaWSBool = C.c_uint8
_BOOL = C.CFUNCTYPE(MaaWSBool, C.c_void_p)
_CAPTURE = C.CFUNCTYPE(MaaWSBool, C.c_void_p, C.POINTER(F.MaaWSFrameInput), C.POINTER(F.MaaWSError))
_VOID = C.CFUNCTYPE(None, C.c_void_p)
class _Callbacks(C.Structure):
    _fields_ = [("struct_size", C.c_uint32), ("reserved", C.c_uint32), ("connect", _BOOL),
                ("screencap", _CAPTURE), ("release_frame", _VOID), ("inactive", _VOID)]

def setup(lib):
    pointer = C.c_void_p
    prototypes = {
        "MaaWSGetRuntimeInfo": (MaaWSBool,[C.POINTER(F.MaaWSRuntimeInfo)]),
        "MaaWSGetApiFeatures": (C.c_uint64,[]),
        "MaaWSManagerGetAvailableMethods": (C.c_uint64,[]),
        "MaaWSGetMethodCapabilities": (MaaWSBool,[C.c_uint64,C.POINTER(F.MaaWSMethodCapabilities),C.POINTER(F.MaaWSError)]),
        "MaaWSMonitorSnapshotCreate": (pointer,[C.POINTER(F.MaaWSError)]),
        "MaaWSMonitorSnapshotDestroy": (None,[pointer]),
        "MaaWSMonitorSnapshotGetCount": (MaaWSBool,[pointer,C.POINTER(C.c_uint32),C.POINTER(C.c_uint64)]),
        "MaaWSMonitorSnapshotGetInfo": (MaaWSBool,[pointer,C.c_uint32,C.POINTER(F.MaaWSMonitorInfo)]),
        "MaaWSManagerCreate": (pointer,[C.POINTER(F.MaaWSCaptureOptions),C.POINTER(F.MaaWSError)]),
        "MaaWSManagerDestroy": (None,[pointer]),
        "MaaWSManagerRegisterCustomUnit": (MaaWSBool,[pointer,C.c_char_p,C.c_uint32,C.c_uint32,C.POINTER(_Callbacks),pointer]),
        "MaaWSManagerConnect": (MaaWSBool,[pointer]),
        "MaaWSManagerScreencap": (MaaWSBool,[pointer,C.POINTER(pointer)]),
        "MaaWSManagerGetLastError": (MaaWSBool,[pointer,C.POINTER(F.MaaWSError)]),
        "MaaWSManagerSelectedUnitName": (C.c_char_p,[pointer]),
        "MaaWSManagerInactive": (None,[pointer]),
        "MaaWSFrameGetImage": (MaaWSBool,[pointer,C.POINTER(F.MaaWSImageView)]),
        "MaaWSFrameGetInfo": (MaaWSBool,[pointer,C.POINTER(F.MaaWSFrameInfo)]),
        "MaaWSFrameDestroy": (None,[pointer]),
    }
    for name,(result,args) in prototypes.items():
        func = getattr(lib,name)
        func.restype,func.argtypes = result,args
    features = lib.MaaWSGetApiFeatures()
    if features & 8:
        lib.MaaWSFrameGetSampleInfo.restype = MaaWSBool
        lib.MaaWSFrameGetSampleInfo.argtypes = [pointer,C.POINTER(F.MaaWSFrameSampleInfo)]
    if features & 16:
        lib.MaaWSManagerCreateWithPolicy.restype = pointer
        lib.MaaWSManagerCreateWithPolicy.argtypes = [C.POINTER(F.MaaWSCaptureOptions),C.POINTER(F.MaaWSCapturePolicy),C.POINTER(F.MaaWSError)]
    for bit,name,result,args in (
        (32,"MaaWSManagerCreateAdvanced",pointer,[C.POINTER(F.MaaWSCaptureOptions),C.POINTER(F.MaaWSAdvancedCapturePolicy),C.POINTER(F.MaaWSError)]),
        (64,"MaaWSGetMethodBehavior",MaaWSBool,[C.c_uint64,C.POINTER(F.MaaWSMethodBehavior),C.POINTER(F.MaaWSError)]),
        (128,"MaaWSManagerGetCancellationHandle",pointer,[pointer]),
        (128,"MaaWSCancelRequest",MaaWSBool,[pointer]),
        (128,"MaaWSCancelHandleDestroy",None,[pointer]),
    ):
        if features & bit:
            func = getattr(lib,name)
            func.restype,func.argtypes = result,args

def _new(kind):
    value = kind()
    value.struct_size = C.sizeof(value)
    return value

def available_methods():
    return _loader.load().MaaWSManagerGetAvailableMethods()

def runtime_info():
    out = _new(F.MaaWSRuntimeInfo)
    if not _loader.load().MaaWSGetRuntimeInfo(C.byref(out)):
        raise RuntimeError("Runtime info query failed")
    return from_native(out,RuntimeInfo)

def method_capabilities(method):
    out,e = _new(F.MaaWSMethodCapabilities),_new(F.MaaWSError)
    if not _loader.load().MaaWSGetMethodCapabilities(integer(method),C.byref(out),C.byref(e)):
        raise CaptureException(from_native(e,CaptureError))
    return from_native(out,MethodCapabilities)

def method_behavior(method):
    lib = _loader.load()
    if not lib.MaaWSGetApiFeatures() & 64:
        raise RuntimeError("Native library does not support method behavior queries")
    out,e = _new(F.MaaWSMethodBehavior),_new(F.MaaWSError)
    if not lib.MaaWSGetMethodBehavior(integer(method),C.byref(out),C.byref(e)):
        raise CaptureException(from_native(e,CaptureError))
    return from_native(out,MethodBehavior)

def monitors():
    lib = _loader.load()
    e = _new(F.MaaWSError)
    snapshot = lib.MaaWSMonitorSnapshotCreate(C.byref(e))
    if not snapshot:
        raise CaptureException(from_native(e,CaptureError))
    try:
        count,token = C.c_uint32(),C.c_uint64()
        if not lib.MaaWSMonitorSnapshotGetCount(snapshot,C.byref(count),C.byref(token)):
            raise RuntimeError("Snapshot count query failed")
        items = []
        for index in range(count.value):
            item = _new(F.MaaWSMonitorInfo)
            if not lib.MaaWSMonitorSnapshotGetInfo(snapshot,index,C.byref(item)):
                raise RuntimeError("Snapshot item query failed")
            items.append(from_native(item,MonitorInfo))
        return MonitorSnapshot(tuple(items),token.value)
    finally:
        lib.MaaWSMonitorSnapshotDestroy(snapshot)

@dataclass(frozen=True)
class CallbackFailure:
    phase: str
    error: BaseException


class ScreencapCallbacks:
    """Provider functions that may be registered with more than one Manager."""
    def __init__(self, screencap, *, connect=None, inactive=None):
        self._screencap, self._connect, self._inactive = screencap, connect, inactive


def _write_callback_error(out, error):
    if isinstance(error, CaptureException):
        out[0] = to_native(error.error, F.MaaWSError)
        return
    # The structured C error has fixed UTF-8 storage. Keep the full exception
    # separately and never let formatting failure change the callback result.
    message = str(error).replace('\0', '\\0').encode('utf-8', 'replace')
    message = message[:255].decode('utf-8', 'ignore').encode('utf-8')
    value = _new(F.MaaWSError)
    value.code, value.stage = 13, 5  # CAPTURE_FAILED, CALLBACK
    value.message = message or b'Provider capture callback raised'
    out[0] = value


class _RegisteredCallbacks:
    def __init__(self, callbacks, failures):
        pixels = None
        def safe(phase, fn, fallback, error_out=None):
            try:
                return fn()
            except BaseException as error:
                failures.append(CallbackFailure(phase, error))
                if error_out:
                    try:
                        _write_callback_error(error_out, error)
                    except BaseException:
                        pass  # Native reports its default CAPTURE_FAILED.
                try:
                    logging.getLogger(__name__).exception('Capture callback failed (%s)', phase)
                except BaseException:
                    pass  # A logging handler must not throw through ctypes.
                return fallback
        def capture(_ctx, out, error):
            def invoke():
                nonlocal pixels
                frame = callbacks._screencap()
                if frame is None:
                    return 0
                image = frame.image
                pixels = C.create_string_buffer(image.data)
                native = _new(F.MaaWSFrameInput)
                native.image = F.MaaWSImageView(C.sizeof(F.MaaWSImageView),integer(image.width,32),
                    integer(image.height,32),integer(image.channels,32),integer(image.step),len(image.data),C.addressof(pixels))
                native.info = to_native(frame.source,F.MaaWSFrameInfo)
                out[0] = native
                return 1
            return safe('capture', invoke, 0, error)
        def release(_ctx):
            nonlocal pixels
            pixels = None
        connect = callbacks._connect
        inactive = callbacks._inactive
        self.native = _Callbacks(C.sizeof(_Callbacks), 0,
            _BOOL(lambda _: safe('connect', lambda: bool(connect()), False)) if connect is not None else _BOOL(),
            _CAPTURE(capture), _VOID(release),
            _VOID(lambda _: safe('inactive', inactive, None)) if inactive is not None else _VOID())

class Cancellation:
    """Independent signal. request() may run beside a serial Manager call."""
    def __init__(self,lib,handle):
        self._lib,self._handle,self._lock = lib,handle,threading.Lock()
    def request(self):
        with self._lock:
            if not self._handle: raise RuntimeError("Cancellation handle is closed")
            return bool(self._lib.MaaWSCancelRequest(self._handle))
    def close(self):
        with self._lock:
            if self._handle:
                self._lib.MaaWSCancelHandleDestroy(self._handle)
                self._handle = None
    def __enter__(self): return self
    def __exit__(self,*args): self.close()
    def __del__(self):
        try: self.close()
        except Exception: pass

class Manager:
    METHOD_NONE = 0
    METHOD_AUTO = 0
    METHOD_GDI = 1
    METHOD_FRAMEPOOL = 2
    METHOD_DXGI_DESKTOP_DUP = 4
    METHOD_DXGI_DESKTOP_DUP_WINDOW = 8
    METHOD_PRINTWINDOW = 16
    METHOD_SCREENDC = 32
    METHOD_PIPEWIRE = 64
    METHOD_WLR = 128
    METHOD_SCREENCAPTUREKIT = 256
    def __init__(self, *, target: CaptureTarget, methods: int = 0, framepool_cache: bool = False, policy: CapturePolicy | None = None):
        self._handle = None
        self._callbacks = []
        self._callback_failures = []
        options = _new(F.MaaWSCaptureOptions)
        options.target = target_native(target)
        options.methods = integer(methods)
        self._lib = _loader.load()
        if not isinstance(framepool_cache,bool):
            raise TypeError("framepool_cache must be a bool")
        e = _new(F.MaaWSError)
        if policy is not None:
            native_policy = advanced_policy_native(policy,framepool_cache)
            if not self._lib.MaaWSGetApiFeatures() & 32:
                raise RuntimeError("Native library does not support advanced capture policies")
            self._handle = self._lib.MaaWSManagerCreateAdvanced(C.byref(options),C.byref(native_policy),C.byref(e))
        elif framepool_cache:
            if not self._lib.MaaWSGetApiFeatures() & 16:
                raise RuntimeError("Native library does not support FramePool caching")
            policy = _new(F.MaaWSCapturePolicy)
            policy.flags = 1
            self._handle = self._lib.MaaWSManagerCreateWithPolicy(C.byref(options),C.byref(policy),C.byref(e))
        else:
            self._handle = self._lib.MaaWSManagerCreate(C.byref(options),C.byref(e))
        if not self._handle:
            raise CaptureException(from_native(e,CaptureError))
        self.target = target
    @property
    def closed(self):
        return not self._handle
    def _require_handle(self):
        if self.closed:
            raise RuntimeError("Manager is closed")
        return self._handle
    def register_custom_unit(self, source_key, callbacks, *, scope=None, valid_fields=0):
        handle = self._require_handle()
        scope = self.target.scope if scope is None and isinstance(self.target,CustomTarget) else scope
        key, scope, valid = text(source_key,512), integer(scope,32), integer(valid_fields,32)
        registration = _RegisteredCallbacks(callbacks, self._callback_failures)
        self._callbacks.append(registration)
        if self._lib.MaaWSManagerRegisterCustomUnit(handle,key,scope,valid,C.byref(registration.native),None):
            return True
        self._callbacks.pop()
        return False
    def last_callback_errors(self):
        """Original exceptions from the most recent callback-running operation."""
        return tuple(self._callback_failures)
    def _raise_callback_interrupt(self):
        for failure in self._callback_failures:
            if not isinstance(failure.error, Exception):
                raise failure.error
    def connect(self):
        handle = self._require_handle()
        self._callback_failures.clear()
        ok = self._lib.MaaWSManagerConnect(handle)
        self._raise_callback_interrupt()
        return bool(ok)
    def cancellation_handle(self):
        if not self._lib.MaaWSGetApiFeatures() & 128:
            raise RuntimeError("Native library does not support cancellation")
        handle = self._lib.MaaWSManagerGetCancellationHandle(self._require_handle())
        if not handle: raise RuntimeError("Cancellation handle creation failed")
        return Cancellation(self._lib,handle)
    def last_error(self):
        e = _new(F.MaaWSError)
        if not self._lib.MaaWSManagerGetLastError(self._require_handle(),C.byref(e)):
            raise RuntimeError("Last error query failed")
        return from_native(e,CaptureError)
    def screencap(self):
        handle = self._require_handle()
        self._callback_failures.clear()
        frame = C.c_void_p()
        try:
            ok = self._lib.MaaWSManagerScreencap(handle,C.byref(frame))
            self._raise_callback_interrupt()
            if not ok:
                return None
            image,info = _new(F.MaaWSImageView),_new(F.MaaWSFrameInfo)
            if not self._lib.MaaWSFrameGetImage(frame,C.byref(image)) or not self._lib.MaaWSFrameGetInfo(frame,C.byref(info)):
                raise RuntimeError("Invalid native frame")
            sample = _new(F.MaaWSFrameSampleInfo)
            if self._lib.MaaWSGetApiFeatures() & 8:
                if not self._lib.MaaWSFrameGetSampleInfo(frame,C.byref(sample)):
                    raise RuntimeError("Invalid native sample metadata")
            return CaptureFrame(Image(image.width,image.height,image.channels,image.step,C.string_at(image.data,image.data_size)),from_native(info,SourceInfo),from_native(sample,FrameSampleInfo))
        finally:
            if frame:
                self._lib.MaaWSFrameDestroy(frame)
    def selected_unit_name(self):
        value = self._lib.MaaWSManagerSelectedUnitName(self._require_handle())
        return value.decode("utf-8") if value else None
    def inactive(self):
        handle = self._require_handle()
        self._callback_failures.clear()
        self._lib.MaaWSManagerInactive(handle)
        self._raise_callback_interrupt()
    def _close_native(self):
        handle = getattr(self,"_handle",None)
        if not handle:
            return False
        self._callback_failures.clear()
        self._handle = None
        try:
            self._lib.MaaWSManagerDestroy(handle)
        finally:
            self._callbacks.clear()
        return True
    def close(self):
        if self._close_native():
            self._raise_callback_interrupt()
    def __enter__(self):
        self._require_handle()
        return self
    def __exit__(self,exc_type,exc,tb):
        if self._close_native() and exc_type is None:
            self._raise_callback_interrupt()
        return False
    def __del__(self):
        try:
            self._close_native()
        except BaseException:
            pass
