"""Deterministic ABI 4 binding regression entry; desktop checks are explicit."""
from __future__ import annotations
import ctypes as C
from dataclasses import FrozenInstanceError, replace
import gc
import sys
import unittest
import threading
import time
import weakref
from unittest.mock import Mock, patch
from maa_capture import *
from maa_capture import __version__
from maa_capture import _core, _loader, _ffi as F
from maa_capture._types import to_native

class BindingTests(unittest.TestCase):
    def test_named_options(self):
        target = CustomTarget("test")
        options = CaptureOptions(target=target)
        self.assertEqual((options.methods, options.policy), (0, CapturePolicy()))
        with self.assertRaises(TypeError):
            CaptureOptions(target=target, framepool_cache=True)
        with self.assertRaises(TypeError):
            Manager(target=target)
        with self.assertRaises(FrozenInstanceError):
            options.methods = 1

    def test_versioned_system_library(self):
        for system, plain, name in (("linux", "libmaa-capture.so", "libmaa-capture.so.4"),
                                    ("darwin", "libmaa-capture.dylib", "libmaa-capture.4.dylib")):
            with self.subTest(system=system), patch.object(sys, "platform", system), \
                    patch.object(_loader.platform, "machine", return_value="arm64" if system == "darwin" else "x86_64"), \
                    patch.dict(_loader.os.environ, MAA_WS_LIB=""), \
                    patch.multiple(_loader, _LIB_NAME=plain, _override=None, _lib=None, _loaded_path=None), \
                    patch.object(C, "CDLL", side_effect=[OSError(), Mock()]) as open_lib, \
                    patch.object(_loader, "_validate", side_effect=RuntimeError("wrong ABI")):
                with self.assertRaisesRegex(RuntimeError, "wrong ABI"):
                    _loader.load()
                self.assertEqual(open_lib.call_count, 2)
                self.assertEqual(open_lib.call_args.args, (name,))

    def frame(self, value=10):
        return provider_frame(source_key="test",data=bytes([value,20,30,255,40,50,60,255,0,0,0,0]),width=2,height=1,step=12)
    def test_callback_frame_and_lifetime(self):
        calls = []
        value = [10]
        cb = ScreencapCallbacks(lambda:self.frame(value[0]),inactive=lambda:calls.append(1))
        manager = Manager(CaptureOptions(target=CustomTarget("test")))
        with manager:
            self.assertTrue(manager.register_custom_unit("test",cb))
            self.assertTrue(manager.connect(), manager.last_error())
            first = manager.screencap()
            value[0] = 99
            second = manager.screencap()
            self.assertEqual(first.image.data,bytes([10,20,30,40,50,60]))
            self.assertEqual(second.image.data[0],99)
            self.assertEqual(first.source.source_key,"test")
            self.assertEqual(first.source.verification,1)
            if runtime_info().features & 8:
                self.assertEqual(first.sample.flags,4)
                self.assertEqual(first.sample.sample_id,0)
                self.assertEqual(first.sample.sampled_at_ns,0)
                self.assertEqual(first.sample.native_sampled_at_ns,0)
                self.assertEqual(first.sample.native_clock,0)
                self.assertEqual(first.sample.protected_content_status,ProtectedContentStatus.UNKNOWN)
                self.assertGreater(first.sample.delivered_at_ns,0)
            self.assertGreater(second.source.frame_id,first.source.frame_id)
            with self.assertRaises(FrozenInstanceError):
                first.source.source_key = "wrong"
        self.assertEqual(first.image.data[0],10)
        manager.close()
        self.assertEqual(calls,[1])
        with self.assertRaisesRegex(RuntimeError,"closed"):
            manager.screencap()
    def test_mismatch_never_publishes(self):
        with Manager(CaptureOptions(target=CustomTarget("test"))) as m:
            cb = ScreencapCallbacks(lambda:provider_frame(source_key="other",data=b"123",width=1,height=1,channels=3))
            self.assertTrue(m.register_custom_unit("test",cb))
            self.assertFalse(m.connect())
            self.assertEqual(m.last_error().code,7)
            self.assertEqual(m.last_error(),m.last_error())
            self.assertIsNone(m.screencap())
            self.assertEqual(m.last_error().code,2)
    def test_connection_retains_only_valid_first_frame(self):
        calls = []
        def capture():
            calls.append(1)
            return self.frame() if len(calls) == 1 else None
        with Manager(CaptureOptions(target=CustomTarget("test"))) as m:
            self.assertTrue(m.register_custom_unit("test",ScreencapCallbacks(capture)))
            self.assertTrue(m.connect(),m.last_error())
            self.assertEqual(len(calls),1)
            first = m.screencap()
            self.assertIsNotNone(first)
            self.assertEqual(len(calls),1)
            self.assertIsNone(m.screencap())
            self.assertEqual(first.image.data[0],10)
    def test_inactive_discards_connection_frame(self):
        value = [10]
        with Manager(CaptureOptions(target=CustomTarget("test"))) as m:
            self.assertTrue(m.register_custom_unit("test",ScreencapCallbacks(lambda:self.frame(value[0]))))
            self.assertTrue(m.connect())
            m.inactive()
            self.assertIsNone(m.screencap())
            value[0] = 90
            self.assertTrue(m.connect())
            self.assertEqual(m.screencap().image.data[0],90)
    def test_callback_exception(self):
        def fail():
            raise ValueError("sentinel")
        with Manager(CaptureOptions(target=CustomTarget("test"))) as m:
            self.assertTrue(m.register_custom_unit("test",ScreencapCallbacks(fail)))
            with self.assertLogs("maa_capture._core",level="ERROR"):
                self.assertFalse(m.connect())

    def test_shared_provider_keeps_each_pixels_buffer_until_its_release(self):
        ready, resume = threading.Event(), threading.Event()
        outcome = {}
        allocate = C.create_string_buffer
        def allocate_pixels(data):
            pixels = allocate(data)
            if threading.current_thread() is worker:
                outcome['pixels'] = weakref.ref(pixels)
            return pixels

        # Pause publication after writing A's native output, before native can
        # copy it. Keep only a weakref and return failure if ownership was lost.
        def capture_type(fn):
            @_core_capture
            def paused(ctx, out, error):
                result = fn(ctx, out, error)
                if threading.current_thread() is worker:
                    outcome['result'] = result
                    ready.set()
                    if not resume.wait(5) or outcome['pixels']() is None:
                        return 0
                return result
            return paused

        _core_capture = _core._CAPTURE
        with Manager(CaptureOptions(target=CustomTarget('test'))) as a, Manager(CaptureOptions(target=CustomTarget('test'))) as b:
            worker = threading.Thread(target=lambda: outcome.update(connected=a.connect()))
            with patch.object(_core, '_CAPTURE', capture_type), patch.object(C, 'create_string_buffer', allocate_pixels):
                callbacks = ScreencapCallbacks(self.frame)
                self.assertTrue(a.register_custom_unit('test', callbacks))
                self.assertTrue(b.register_custom_unit('test', callbacks))
                worker.start()
                try:
                    self.assertTrue(ready.wait(5))
                    self.assertEqual(outcome['result'], 1)
                    self.assertTrue(b.connect(), b.last_error())
                    self.assertEqual(b.screencap().image.data[0], 10)
                    self.assertIsNotNone(outcome['pixels'](), 'Manager B released Manager A’s buffer')
                finally:
                    resume.set()
                    worker.join(5)
                self.assertFalse(worker.is_alive())
                self.assertTrue(outcome['connected'])
                self.assertEqual(a.screencap().image.data[0], 10)
                self.assertIsNone(outcome['pixels'](), 'Manager A did not release its own buffer')

    def test_callback_failures_are_available_after_native_cleanup(self):
        class BrokenMessage(RuntimeError):
            def __str__(self):
                raise RuntimeError('broken formatting')

        for phase, fault in [('capture', RuntimeError('capture')), ('capture', BrokenMessage()),
                             ('capture', KeyboardInterrupt('interrupt')), ('connect', SystemExit(23))]:
            with self.subTest(phase=phase, exception=type(fault)):
                stop = ValueError('stop after failure')
                calls = []
                def connect():
                    if phase == 'connect':
                        raise fault
                    return True
                def capture():
                    calls.append('capture')
                    raise fault
                def inactive():
                    calls.append('inactive')
                    raise stop
                with Manager(CaptureOptions(target=CustomTarget('test'))) as m:
                    self.assertTrue(m.register_custom_unit('test', ScreencapCallbacks(capture, connect=connect, inactive=inactive)))
                    with patch.object(sys, 'unraisablehook') as unraisable, self.assertLogs('maa_capture._core'):
                        if isinstance(fault, Exception):
                            self.assertFalse(m.connect())
                        else:
                            with self.assertRaises(type(fault)) as raised:
                                m.connect()
                            self.assertIs(raised.exception, fault)
                        unraisable.assert_not_called()
                    self.assertEqual(calls, ['capture', 'inactive'] if phase == 'capture' else ['inactive'])
                    self.assertEqual(m.last_error().code, 13)
                    if isinstance(fault, RuntimeError) and type(fault) is RuntimeError:
                        self.assertEqual(m.last_error().message, 'capture')
                    reports = m.last_callback_errors()
                    self.assertEqual([e.phase for e in reports], [phase, 'inactive'])
                    self.assertIs(reports[0].error, fault)
                    self.assertIs(reports[1].error, stop)

    def test_capture_callback_preserves_structured_error(self):
        detail = CaptureError(code=10, stage=4, native_code=1234, native_domain='test', message='permission 雪')
        fault = CaptureException(detail)
        frame = self.frame()
        fail = False
        def capture():
            if fail:
                raise fault
            return frame
        with Manager(CaptureOptions(target=CustomTarget('test'))) as m:
            self.assertTrue(m.register_custom_unit('test', ScreencapCallbacks(capture)))
            self.assertTrue(m.connect())
            self.assertIsNotNone(m.screencap())  # consume the pending connection frame
            fail = True
            with self.assertLogs('maa_capture._core'):
                self.assertIsNone(m.screencap())
            self.assertEqual(m.last_error(), replace(detail, stage=5))
            self.assertIs(m.last_callback_errors()[0].error, fault)
            fail = False
            self.assertEqual(m.screencap().image.data, frame.image.data[:3]+frame.image.data[4:7])
            self.assertEqual(m.last_callback_errors(), ())

    def test_explicit_inactive_and_close_rethrow_interrupt_after_cleanup(self):
        fault = KeyboardInterrupt('stop')
        def stop():
            raise fault
        m = Manager(CaptureOptions(target=CustomTarget('test')))
        try:
            self.assertTrue(m.register_custom_unit('test', ScreencapCallbacks(self.frame, inactive=stop)))
            self.assertTrue(m.connect())
            with self.assertLogs('maa_capture._core'), self.assertRaises(KeyboardInterrupt) as inactive:
                m.inactive()
            self.assertIs(inactive.exception, fault)
            self.assertTrue(m.connect())
            self.assertEqual(m.last_callback_errors(), ())
            with self.assertLogs('maa_capture._core'), self.assertRaises(KeyboardInterrupt) as closing:
                m.close()
            self.assertIs(closing.exception, fault)
            self.assertTrue(m.closed)
            m.close()
            self.assertIs(m.last_callback_errors()[0].error, fault)
        finally:
            m.close()

    def test_callback_registration_owns_only_the_accepted_provider(self):
        class Provider:
            def __call__(self):
                return BindingTests().frame()
        with Manager(CaptureOptions(target=CustomTarget('test'))) as m:
            accepted, rejected = Provider(), Provider()
            keep, discard = weakref.ref(accepted), weakref.ref(rejected)
            self.assertFalse(m.register_custom_unit('wrong', ScreencapCallbacks(rejected)))
            self.assertEqual(m.last_error().code, 7)
            self.assertTrue(m.register_custom_unit('test', ScreencapCallbacks(accepted)))
            self.assertFalse(m.register_custom_unit('test', ScreencapCallbacks(rejected)))
            self.assertEqual(m.last_error().code, 7)
            del accepted, rejected
            gc.collect()
            self.assertIsNotNone(keep())
            self.assertIsNone(discard())
            self.assertTrue(m.connect())
            frame = m.screencap()
        m.close()
        gc.collect()
        self.assertIsNone(keep())
        self.assertEqual(frame.image.data[0], 10)

    def test_invalid_provider_mapping(self):
        frame=self.frame()
        invalid=replace(frame,source=replace(frame.source,valid_fields=4,scale_x=float("nan"),scale_y=1.0))
        with Manager(CaptureOptions(target=CustomTarget("test"))) as m:
            self.assertTrue(m.register_custom_unit("test",ScreencapCallbacks(lambda:invalid)))
            self.assertFalse(m.connect())
            self.assertEqual(m.last_error().code,12)
    def test_integer_and_target_validation(self):
        with self.assertRaises(ValueError):
            to_native(replace(self.frame().source,native_id=1<<64),F.MaaWSFrameInfo)
        with self.assertRaises(TypeError):
            Manager()
        for value in (-1,1<<64,True):
            with self.assertRaises((ValueError,TypeError)):
                Manager(CaptureOptions(target=WindowTarget(value,1)))
        with self.assertRaises(ValueError):
            Manager(CaptureOptions(target=MonitorTarget("x"*512)))
        with self.assertRaises(ValueError):
            Manager(CaptureOptions(target=CustomTarget("a\0b")))
        with self.assertRaises(CaptureException):
            Manager(CaptureOptions(target=CustomTarget("test"),methods=1))
        with self.assertRaises(CaptureException):
            method_capabilities(3)
        self.assertEqual(method_capabilities(32).scopes,2)
    def test_runtime_and_abi(self):
        info = runtime_info()
        self.assertEqual(info.abi_version,4)
        self.assertEqual(info.version,__version__)
        self.assertEqual(info.platform,{"win32":"windows","darwin":"macos","linux":"linux"}[sys.platform])
        self.assertEqual(C.sizeof(F.MaaWSCaptureTarget),816)
        self.assertEqual(C.sizeof(F.MaaWSImageView),40)
        self.assertEqual(C.sizeof(F.MaaWSFrameInfo),1584)
        self.assertEqual(C.sizeof(F.MaaWSCaptureOptions),880)
        self.assertEqual(C.sizeof(F.MaaWSFrameSampleInfo),64)
        self.assertEqual(F.MaaWSFrameSampleInfo.native_sampled_at_ns.offset,40)
        self.assertEqual(F.MaaWSFrameSampleInfo.native_clock.offset,48)
        self.assertEqual(F.MaaWSFrameSampleInfo.reserved.offset,52)
        self.assertEqual(F.MaaWSFrameSampleInfo.protected_content_status.offset,56)
        self.assertEqual(F.MaaWSFrameSampleInfo.reserved2.offset,60)
        self.assertEqual(F.MaaWSCaptureOptions.policy.offset,832)
        self.assertEqual(C.sizeof(F.MaaWSCapturePolicy),48)
        with self.assertRaises((CaptureException,RuntimeError)):
            Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(framepool_cache=True)))
        with self.assertRaises(TypeError):
            Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(framepool_cache=1)))
        missing = Mock(spec=[])
        with self.assertRaisesRegex(RuntimeError,rf"package={__version__}.*native=unknown.*unknown"):
            _loader._validate(missing,None)
        wrong = Mock()
        wrong.MaaWSGetAbiVersion.return_value = 3
        with self.assertRaisesRegex(RuntimeError,"expected ABI 4, got 3"):
            _loader._validate(wrong,"test.dll")
        wrong.MaaWSGetRuntimeInfo.assert_not_called()
        wrong.MaaWSManagerCreate.assert_not_called()
        partial = Mock(spec=["MaaWSGetAbiVersion"])
        partial.MaaWSGetAbiVersion.return_value = 4
        with self.assertRaisesRegex(RuntimeError,"MaaWSGetRuntimeInfo"):
            _loader._validate(partial,"test.dll")
    def test_snapshots(self):
        if sys.platform not in ("win32","darwin"):
            with self.assertRaises(CaptureException) as result:
                monitors()
            self.assertEqual(result.exception.error.code,3)
            return
        try:
            snapshot = monitors()
        except CaptureException as error:
            self.skipTest(f"Desktop enumeration unavailable: {error}")
        self.assertIsInstance(snapshot.items,tuple)
        for item in snapshot.items:
            self.assertEqual(item.layout_token,snapshot.layout_token)
            self.assertTrue(item.monitor_key)
            self.assertGreater(item.pixel_width,0)
    def test_cleanup_on_python_exception(self):
        m = Manager(CaptureOptions(target=CustomTarget("test")))
        with self.assertRaisesRegex(ValueError,"sentinel"):
            with m:
                raise ValueError("sentinel")
        self.assertTrue(m.closed)
    def test_advanced_policy_and_method_behavior(self):
        self.assertTrue(method_behavior(16).flags & 1)
        self.assertTrue(method_behavior(16).flags & 16)
        self.assertTrue(method_behavior(32).flags & 2)
        with self.assertRaises(CaptureException):
            Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(strict_background=True)))
        with self.assertRaises(CaptureException):
            Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(max_sample_age_ns=10)))
        with self.assertRaises(TypeError):
            Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(dxgi_cache=1)))
        with self.assertRaises(ValueError):
            Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(capture_timeout_ns=-1)))
    def test_abi4_policy_and_sample_values(self):
        from maa_capture._types import policy_native, from_native
        policy = policy_native(CapturePolicy(framepool_cache=True, dxgi_cache=True,
            strict_background=True, fresh_only=True, diagnostics=True, pipewire_cache=True,
            max_sample_age_ns=11, max_native_sample_age_ns=12, connect_timeout_ns=13,
            capture_timeout_ns=14, first_frame_timeout_ns=15))
        self.assertEqual(policy.flags, 63)
        self.assertEqual((policy.max_sample_age_ns, policy.max_native_sample_age_ns,
                          policy.connect_timeout_ns, policy.capture_timeout_ns,
                          policy.first_frame_timeout_ns), (11,12,13,14,15))
        for status in (0,1,2,99):
            sample = F.MaaWSFrameSampleInfo()
            sample.protected_content_status = status
            result = from_native(sample, FrameSampleInfo)
            self.assertEqual(result.protected_content_status, status if status < 3 else 0)
            with self.assertRaises(FrozenInstanceError):
                result.protected_content_status = 1
        with self.assertRaisesRegex(RuntimeError, "PipeWire"):
            Manager(CaptureOptions(target=CustomTarget("test"), policy=CapturePolicy(pipewire_cache=True)))
        if available_methods() & 64 and runtime_info().features & 4096:
            with Manager(CaptureOptions(target=PipeWireTarget(-1, 1))) as pipewire:
                self.assertEqual(pipewire.target, PipeWireTarget(-1, 1))
        else:
            with self.assertRaisesRegex(RuntimeError, "PipeWire"):
                Manager(CaptureOptions(target=PipeWireTarget(1,1)))

    def test_native_age_creation_policy(self):
        features = runtime_info().features
        self.assertEqual(bool(features & 16384), sys.platform == 'win32')
        options = CaptureOptions(target=CustomTarget('test'), policy=CapturePolicy(max_native_sample_age_ns=1))
        if sys.platform == 'win32':
            with self.assertRaises(CaptureException) as result:
                Manager(options)
            self.assertEqual((result.exception.error.code, result.exception.error.stage), (3, 1))
        else:
            with self.assertRaisesRegex(RuntimeError, 'Native sample age policy is not available') as result:
                Manager(options)
            self.assertNotIsInstance(result.exception, CaptureException)

    def test_total_deadline_after_uncancellable_callback(self):
        for policy in (CapturePolicy(connect_timeout_ns=1_000_000),CapturePolicy(first_frame_timeout_ns=1_000_000)):
            stopped=[]
            def delayed():
                time.sleep(.02)
                return self.frame()
            with Manager(CaptureOptions(target=CustomTarget("test"),policy=policy)) as manager:
                self.assertTrue(manager.register_custom_unit("test",ScreencapCallbacks(delayed,inactive=lambda:stopped.append(1))))
                self.assertFalse(manager.connect())
                self.assertEqual(manager.last_error().code,16)
                self.assertEqual(stopped,[1])
    def test_cancellation_handle_is_independent_and_thread_safe(self):
        if not runtime_info().features & 128: self.skipTest("Cancellation unavailable")
        manager=Manager(CaptureOptions(target=CustomTarget("test"),policy=CapturePolicy(connect_timeout_ns=5_000_000_000)))
        signal=manager.cancellation_handle()
        try:
            self.assertFalse(signal.request())
            entered,requested=threading.Event(),threading.Event()
            cancel=[True]
            def capture():
                if cancel[0]:
                    entered.set()
                    if not requested.wait(2): raise RuntimeError("cancel thread failed")
                return self.frame()
            def request():
                entered.wait(2)
                self.assertTrue(signal.request())
                requested.set()
            self.assertTrue(manager.register_custom_unit("test",ScreencapCallbacks(capture)))
            thread=threading.Thread(target=request)
            thread.start()
            self.assertFalse(manager.connect())
            thread.join(2)
            self.assertFalse(thread.is_alive())
            self.assertEqual(manager.last_error().code,15)
            cancel[0]=False
            self.assertTrue(manager.connect())
            self.assertIsNotNone(manager.screencap())
            manager.close()
            self.assertFalse(signal.request())
        finally:
            manager.close()
            signal.close()

if __name__ == "__main__":
    if len(sys.argv)>1 and not sys.argv[1].startswith("-"):
        set_lib_path(sys.argv.pop(1))
    unittest.main()
