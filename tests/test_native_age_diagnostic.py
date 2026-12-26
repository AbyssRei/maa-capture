"""Offline regression for the Windows native-age acceptance diagnostic; no DLL or desktop required."""
from dataclasses import asdict, dataclass, replace
from pathlib import Path
import runpy
from types import SimpleNamespace
import unittest
from unittest.mock import patch

script = runpy.run_path(str(Path(__file__).resolve().parents[1] / "scripts/verify-native-age.py"))
classify = script["classify"]


class FrozenPaintTest(unittest.TestCase):
    def test_only_own_frozen_paint_restores_the_retained_surface(self):
        dispatch = script["dispatch_fixture_message"]
        for frozen, target, message, expected in (
            (True, 31, 15, ["dispatch", "restore"]),
            (True, 32, 15, ["dispatch"]),
            (True, 31, 20, ["dispatch"]),
            (False, 31, 15, ["dispatch"]),
        ):
            with self.subTest(frozen=frozen, target=target, message=message):
                events = []
                msg = script["W"].MSG()
                msg.hWnd, msg.message = target, message
                dispatch(msg, 31, frozen, lambda _: events.append("dispatch"), lambda: events.append("restore"))
                self.assertEqual(events, expected)


class DiagnosticTest(unittest.TestCase):
    def test_strict_diagnostics(self):
        for code, message, expected in (
            (17, "Native sample time is invalid or too old", "native_evidence_rejected"),
            (17, "Native sample is too old", "age_rejected"),
            (17, "Native sample time is missing or incomparable", "native_evidence_rejected"),
            (17, "Invalid FramePool native sample time", "native_evidence_rejected"),
            (17, "Native sample is too old (unverified)", "native_evidence_rejected"),
            (11, "Native sample is too old", "backend_timeout"),
            (16, "Native sample is too old", "operation_deadline"),
            (5, "Native sample is too old", "failed"),
        ):
            for limit in (1, script["LOOSE_NS"]):
                with self.subTest(code=code, message=message, limit=limit):
                    self.assertEqual(classify(SimpleNamespace(code=code, message=message), limit), expected)

    def test_non_strict_does_not_claim_an_age_rejection(self):
        error = SimpleNamespace(code=17, message="Native sample is too old")
        self.assertEqual(classify(error, 0), "failed")

    def test_round_requires_delivery_and_confirmed_age_at_the_right_limits(self):
        loose, strict = (dict(limit_ns=limit) for limit in (script["LOOSE_NS"], 1))
        for first, second, expected in (
            ("delivered", "age_rejected", 0),
            ("delivered", "native_evidence_rejected", 77),
            ("native_evidence_rejected", "age_rejected", 77),
            ("delivered", "backend_timeout", 77),
            ("delivered", "operation_deadline", 77),
            ("fixture_unverified", "age_rejected", 77),
            ("age_rejected", "age_rejected", 1),
            ("delivered", "strict_delivered_unexpectedly", 1),
            ("retained_samples_not_observed", "age_rejected", 77),
        ):
            with self.subTest(loose=first, strict=second):
                self.assertEqual(script["check_round"]([dict(loose, outcome=first), dict(strict, outcome=second)]), expected)

    def test_default_targets_never_include_full_output_dxgi(self):
        primary, secondary = object(), object()
        targets = script["capture_targets"]
        self.assertEqual([method for _, method, _ in targets([primary], False)], [2, 8])
        self.assertEqual([method for _, method, _ in targets([primary, secondary], False)], [2, 8])
        self.assertEqual([method for _, method, _ in targets([primary, secondary], True)], [4, 4, 2, 8])


@dataclass(frozen=True)
class Rect:
    x: int
    y: int
    width: int
    height: int


@dataclass(frozen=True)
class Sample:
    sample_id: int
    flags: int
    native_sampled_at_ns: int
    session_id: int = 1
    sampled_at_ns: int = 1
    delivered_at_ns: int = 2
    native_clock: int = 1


@dataclass(frozen=True)
class Error:
    code: int
    message: str
    stage: int = 4
    method: int = 2


class RetainedSampleTest(unittest.TestCase):
    def test_replay_preserves_original_time_and_identity(self):
        sample = Sample(sample_id=3, flags=1, native_sampled_at_ns=42, delivered_at_ns=100)
        seed = {"sample": asdict(sample), "source": {"frame_id": 4}}
        replay = replace(sample, flags=2, delivered_at_ns=200)
        verify = script["verify_replay"]
        verify(seed, {"sample": asdict(replay), "source": {"frame_id": 5}})
        for field, value in {"native_sampled_at_ns": 43, "sample_id": 4, "session_id": 2,
                             "native_clock": 0, "sampled_at_ns": 2, "delivered_at_ns": 100, "flags": 1}.items():
            with self.subTest(field=field), self.assertRaises(RuntimeError):
                verify(seed, {"sample": asdict(replace(replay, **{field: value})), "source": {"frame_id": 5}})


class OwnedRetentionTest(unittest.TestCase):
    def measure(self, mode, steps, *, method=2, connect_error=None, cleanup_error=None):
        age = script["LOOSE_NS"]
        clock = 100
        commands, policies = [], []
        hwnd = 32
        rect = Rect(64, 64, 160, 100)
        fixture = SimpleNamespace(nonce=0, start=lambda: None, wait=lambda: hwnd, close=lambda: None,
                                  advance=lambda phase=1, **_: commands.append(phase),
                                  freeze=lambda: commands.append("freeze"))
        monitor = SimpleNamespace(desktop_rect=Rect(0, 0, 240, 180), monitor_key="own")
        pending_steps = iter(steps)
        error = connect_error
        paints = []

        def sleep(seconds):
            nonlocal clock
            clock += round(seconds * 1_000_000_000)

        def screencap():
            nonlocal clock, error
            item, elapsed = next(pending_steps)
            clock += elapsed
            if isinstance(item, Error):
                error = replace(item, method=method)
                return None
            sample, delivery, phase = item
            native = replace(sample, native_sampled_at_ns=clock if sample.native_sampled_at_ns == -1
                             else sample.native_sampled_at_ns)
            source = SimpleNamespace(method=method, target_type=2, native_id=hwnd, process_id=script["os"].getpid(),
                                     monitor=monitor, desktop_rect=rect, pixel_width=160, pixel_height=100,
                                     scope=1, frame_id=delivery, timestamp_ns=1, pixel_semantics=1, valid_fields=0)
            image = SimpleNamespace(width=160, height=100, channels=3, step=480, phase=phase)
            return SimpleNamespace(sample=native, source=source, image=image)

        def match(image, _, phase, offset_xy, *, frozen):
            self.assertEqual(offset_xy, (0, 0))
            paints.append((phase, frozen))
            return image.phase == phase

        def inactive():
            nonlocal error
            if cleanup_error:
                error = cleanup_error

        manager = SimpleNamespace(connect=lambda: connect_error is None, screencap=screencap,
                                  last_error=lambda: error or Error(0, "", 0, 0),
                                  selected_unit_name=lambda: "owned", inactive=inactive, close=lambda: None)
        binding = SimpleNamespace(WindowTarget=lambda *_: None, CapturePolicy=lambda **kw: policies.append(kw),
                                  CaptureOptions=lambda **_: None, Manager=lambda _: manager)
        measure = script["measure_case"]
        with patch.dict(measure.__globals__, FixtureWindow=lambda *_: fixture, raw_clock=lambda: lambda: clock,
                        sleep=sleep, visible_fixture=lambda *_: True, fixture_matches=match):
            row = measure(binding, None, None, monitor, "owned", method, age, retained_samples=mode == "natural",
                          aged_retention=None if mode == "natural" else mode)
        self.assertIsNone(next(pending_steps, None), "More calls were expected")
        self.assertEqual(policies[0]["framepool_cache"], method == 2 and mode != "pending")
        self.assertEqual(policies[0]["dxgi_cache"], method == 8 and mode != "pending")
        return row, commands, paints

    def test_connect_can_report_a_backend_capture_timeout(self):
        for method in (2, 8):
            error = Error(11, "No new frame", stage=4, method=method)
            row, _, _ = self.measure("pending", [], method=method, connect_error=error)
            self.assertEqual((row["outcome"], row["failure_stage"], row["error"]),
                             ("backend_timeout", "connect", asdict(error)))
            self.assertIn("connect", row["stage_ms"])
            self.assertEqual(script["check_round"]([row]), 77)
        for wrong in (replace(error, stage=1), replace(error, code=17), replace(error, method=2)):
            with self.assertRaises(RuntimeError):
                self.measure("pending", [], method=8, connect_error=wrong)

    def test_expired_pending_resamples_in_the_first_call(self):
        for method in (2, 8):
            row, commands, paints = self.measure("pending", [((Sample(2, 1, -1), 1, 1), 1)], method=method)
            self.assertEqual(row["aged_retention_evidence"], "resampled")
            self.assertGreater(row["qpc_before_capture_ns"] - row["qpc_after_connect_ns"], script["LOOSE_NS"])
            self.assertEqual((commands, paints, script["check_round"]([row])), (["freeze", 1], [(1, False)], 0))

    def test_expired_pending_cannot_pass_by_delivery_timeout_or_retry(self):
        for item, outcome, status in (
            ((Sample(1, 5, 100), 1, 0), "over_age_delivered", 1),
            ((Sample(2, 1, -1), 1, 0), "fixture_unverified", 77),
            (Error(17, "Native sample is too old"), "aged_retention_not_observed", 77),
            (Error(11, "timed out"), "backend_timeout", 77),
        ):
            with self.subTest(outcome=outcome):
                row, _, _ = self.measure("pending", [(item, 1)])
                self.assertEqual((row["outcome"], script["check_round"]([row])), (outcome, status))

    @staticmethod
    def replay_steps():
        seed = Sample(2, 1, 102, delivered_at_ns=5)
        return [((Sample(1, 5, 100), 1, 0), 1), ((seed, 2, 1), 1),
                ((replace(seed, flags=2, delivered_at_ns=6), 3, 1), 2_000_000_000)]

    def test_cleanup_failure_cannot_pass_or_erase_capture_evidence(self):
        cleanup = Error(10, "Restore failed")
        row, _, _ = self.measure("natural", self.replay_steps(), cleanup_error=cleanup)
        self.assertEqual(script["check_round"]([row]), 1)
        self.assertEqual(row["inactive_error"], asdict(cleanup))
        self.assertEqual(row["outcome"], "delivered")
        self.assertIn("destroy", row["stage_ms"])
        primary = Error(11, "No new frame", stage=3)
        row, _, _ = self.measure("pending", [], connect_error=primary, cleanup_error=cleanup)
        self.assertEqual(row["error"], asdict(primary))
        self.assertEqual(row["inactive_error"], asdict(cleanup))
        self.assertEqual(script["check_round"]([row]), 1)
        row, _, _ = self.measure("pending", [], connect_error=primary)
        self.assertNotIn("inactive_error", row)
        self.assertEqual(script["check_round"]([row]), 77)

    def test_expired_replay_is_blocked_and_a_new_paint_recovers(self):
        steps = self.replay_steps() + [(Error(17, "Native sample is too old"), 2_000_000_000),
                                      ((Sample(3, 1, -1), 4, 2), 1)]
        for method in (2, 8):
            row, commands, _ = self.measure("replay", steps, method=method)
            self.assertEqual((row["outcome"], script["check_round"]([row])), ("aged_retention_verified", 0))
            self.assertGreater(row["aged_replay_qpc_ns"][0] - row["replay"]["sample"]["native_sampled_at_ns"],
                               script["LOOSE_NS"])
            self.assertEqual(commands, [1, "freeze", 2])

    def test_expired_replay_rejects_old_delivery_and_does_not_overclaim(self):
        seed = self.replay_steps()[-1][0][0]
        for item, elapsed, outcome, status in (
            ((replace(seed, delivered_at_ns=7), 4, 1), 2_000_000_000, "over_age_delivered", 1),
            ((Sample(3, 1, -1), 4, 1), 1, "aged_retention_not_observed", 77),
            (Error(17, "Native sample is too old"), 1, "aged_retention_not_observed", 77),
            (Error(17, "Native sample is not comparable"), 2_000_000_000, "native_evidence_rejected", 77),
            (Error(11, "timed out"), 2_000_000_000, "backend_timeout", 77),
            (Error(16, "deadline"), 4_000_000_000, "operation_deadline", 77),
        ):
            with self.subTest(outcome=outcome, item=item):
                row, commands, _ = self.measure("replay", self.replay_steps() + [(item, elapsed)])
                self.assertEqual((row["outcome"], script["check_round"]([row])), (outcome, status))
                self.assertEqual(commands, [1, "freeze"])

    def test_natural_replay_also_checks_age_at_entry(self):
        steps = self.replay_steps()
        last, _ = steps[-1]
        steps[-1] = (last, 1)
        steps[1] = (steps[1][0], script["LOOSE_NS"] - 100_000_001)
        row, _, _ = self.measure("natural", steps)
        self.assertEqual((row["outcome"], row["failure_stage"], script["check_round"]([row])),
                         ("over_age_delivered", "capture_replay", 1))


class DedicatedOutputTest(unittest.TestCase):
    def measure_output(self, image_at, *, visible=True, timestamps=None, clocks=None, limit=None, create_error=None):
        # Negative desktop x / positive y; the fixture is 64 px inside the
        # output, not at the absolute screen coordinates in the image buffer.
        rect = Rect(-384, 120, 240, 180)
        monitor = SimpleNamespace(desktop_rect=rect, native_id=43, monitor_key="synthetic-output")
        fixture_hwnd = 31
        manager = SimpleNamespace(connect=lambda: True, selected_unit_name=lambda: "DXGI", last_error=lambda: Error(0, "", 0, 0),
                                  inactive=lambda: None, close=lambda: None)
        delivered = 0

        def screencap():
            nonlocal delivered
            delivered += 1
            return SimpleNamespace(
                source=SimpleNamespace(method=4, target_type=1, native_id=43,
                                       monitor=monitor, desktop_rect=rect, pixel_width=240, pixel_height=180,
                                       scope=1, frame_id=delivered, timestamp_ns=1, pixel_semantics=1, valid_fields=0),
                sample=Sample(delivered, 5 if delivered == 1 else 1,
                              1_000 + delivered if timestamps is None else timestamps[delivered - 1]),
                image=SimpleNamespace(width=240, height=180, channels=3, step=720, data=image_at(delivered)),
            )

        manager.screencap = screencap
        class CreateFailure(Exception):
            error = create_error

        def create(_):
            if create_error:
                raise CreateFailure()
            return manager

        binding = SimpleNamespace(MonitorTarget=lambda *_: None, CapturePolicy=lambda **_: None,
                                  CaptureOptions=lambda **_: None, Manager=create, CaptureException=CreateFailure)

        def paint(window):
            window.ready.set_result(fixture_hwnd)
            window.stop.wait()
            window.exited.set_result(None)

        measure = script["measure_case"]
        age = script["LOOSE_NS"] if limit is None else limit
        now = iter(clocks).__next__ if clocks else lambda: script["LOOSE_NS"] + 3
        with patch.dict(measure.__globals__, owned_window=paint, raw_clock=lambda: now, randbelow=lambda _: 0):
            return measure(binding, None, lambda *_: lambda _: fixture_hwnd if visible else 0,
                           monitor, "secondary", 4, age)

    @staticmethod
    def synthetic_image(code, *, reverse_channels=False):
        image = bytearray(240 * 180 * 3)
        # Centers are relative to the output, including the fixture's offset.
        marks = [(91, 83, (16, 64, 240)), (193, 87, (232, 40, 24)),
                 (95, 144, (28, 208, 84)), (193, 138, (172, 56, 216))]
        digits = [(30, 30, 30)] * 4
        if code == 8:
            digits[1] = (36, 156, 244)
        marks.extend((x, 114, color) for x, color in zip((105, 131, 157, 183), digits))
        for x, y, color in marks:
            index = (240 * y + x) * 3
            image[index:index + 3] = bytes(color[::-1] if reverse_channels else color)
        return image

    def test_create_rejection_is_not_a_sample(self):
        for code in (17, 11, 16):
            error = Error(code, "Native sample is too old", stage=1, method=4)
            row = self.measure_output(None, limit=1, create_error=error)
            self.assertEqual(script["check_round"]([row]), 1, row)
            self.assertEqual(row["error"], asdict(error))
            self.assertNotIn("connect", row["stage_ms"])

    def test_full_output_metadata_alone_cannot_pass(self):
        row = self.measure_output(lambda _: bytes(240 * 180 * 3))
        self.assertEqual(row["outcome"], "fixture_unverified")
        self.assertEqual(script["check_round"]([row]), 77)

    def test_full_output_does_not_capture_when_own_fixture_is_obscured(self):
        def no_capture(_):
            self.fail("Capture ran without a visible fixture")

        self.assertEqual(self.measure_output(no_capture, visible=False)["outcome"], "fixture_not_visible")

    def test_ordinary_five_seconds_rejects_a_valid_but_already_old_delivery(self):
        images = self.synthetic_image(0), self.synthetic_image(8)
        for timestamps, stage in (((1, 1_002), "capture"), ((2, 3), "capture_update")):
            with self.subTest(stage=stage):
                age = script["LOOSE_NS"]
                row = self.measure_output(lambda i: images[i - 1], timestamps=timestamps,
                                          clocks=(age + 2, age + 2, age + 4, age + 4))
                if stage == "capture_update":  # First sample is exactly on the limit.
                    self.assertTrue(row["fixture_initial_verified"])
                self.assertEqual((row["outcome"], row["failure_stage"]), ("over_age_delivered", stage))
                self.assertEqual(script["check_round"]([row]), 1)

    def test_exit_age_is_not_used_as_the_limit_and_zero_limit_does_not_gate(self):
        images = self.synthetic_image(0), self.synthetic_image(8)
        age = script["LOOSE_NS"]
        row = self.measure_output(lambda i: images[i - 1], timestamps=(1, 4),
                                  clocks=(age + 1, age + 3, age + 4, age + 5))
        self.assertEqual(row["outcome"], "delivered")
        self.assertEqual(self.measure_output(lambda i: images[i - 1], timestamps=(1, 2), limit=0)["outcome"],
                         "delivered")

    def test_one_nanosecond_success_is_never_accepted(self):
        row = self.measure_output(lambda _: self.synthetic_image(0), timestamps=(99,), clocks=(99, 100), limit=1)
        self.assertEqual(row["outcome"], "strict_delivered_unexpectedly")
        self.assertEqual(script["check_round"]([row]), 1)

    def test_full_output_requires_correct_directions_and_updated_code(self):
        initial = self.synthetic_image(0)
        updated = self.synthetic_image(8)
        row = self.measure_output(lambda i: initial if i == 1 else updated)
        self.assertEqual(row["outcome"], "delivered")
        self.assertTrue(row["fixture_initial_verified"] and row["fixture_update_verified"])
        self.assertEqual(self.measure_output(lambda _: initial)["outcome"], "fixture_unverified")
        reversed_channels = self.synthetic_image(0, reverse_channels=True)
        self.assertEqual(self.measure_output(lambda _: reversed_channels)["outcome"], "fixture_unverified")


if __name__ == "__main__":
    unittest.main()
