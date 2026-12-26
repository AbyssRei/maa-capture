package maa.capture;

import java.lang.ref.WeakReference;
import java.util.List;
import java.util.concurrent.atomic.AtomicInteger;
import java.util.function.Supplier;

/** Deterministic integration regressions against the native custom-provider API. */
public class CallbackTests {
    private static int checks;
    private static void check(boolean condition, String message) {
        ++checks;
        if (!condition) throw new AssertionError(message);
    }
    private static MaaCapture.CaptureFrame frame() {
        return MaaCapture.providerFrame("test", new byte[]{10,20,30,(byte)255}, 1,1,4,4,8);
    }
    private static List<MaaCapture.CallbackFailure> errors(MaaCapture.Manager manager) {
        return manager.lastCallbackErrors();
    }
    private static void failure(MaaCapture.CallbackFailure failure, String phase, Throwable error) {
        check(failure.phase().equals(phase), "callback phase");
        check(failure.error() == error, "original throwable identity");
    }
    private static void callbackErrors() throws Exception {
        var capture = new AssertionError("capture sentinel");
        var inactive = new IllegalStateException("inactive sentinel");
        try (var m = new MaaCapture.Manager(MaaCapture.customTarget("test",8),0)) {
            check(m.registerCustomUnit("test", () -> { throw capture; }, () -> { throw inactive; }), "register");
            check(!m.connect(), "failed connect");
            check(m.lastError().code == 13, "native callback error unchanged");
            List<MaaCapture.CallbackFailure> reports = errors(m);
            check(reports.size() == 2, "capture and cleanup failures retained");
            failure(reports.get(0), "capture", capture);
            failure(reports.get(1), "inactive", inactive);
            check(!m.connect(), "reconnect still fails");
            check(errors(m).size() == 2, "connect resets reports before callbacks");
            check(m.screencap() == null, "capture while disconnected fails");
            check(errors(m).isEmpty(), "screencap resets reports");
            check(reports.size() == 2, "previous snapshot is stable");
            m.inactive();
            check(errors(m).isEmpty(), "inactive resets reports");
        }
        var closeFailure = new AssertionError("close sentinel");
        var m = new MaaCapture.Manager(MaaCapture.customTarget("test",8),0);
        check(m.registerCustomUnit("test", CallbackTests::frame, () -> { throw closeFailure; }), "register close");
        check(m.connect(), "connect close");
        m.close();
        var reports = errors(m);
        check(reports.size() == 1, "close failure retained");
        failure(reports.get(0), "inactive", closeFailure);
        m.close();
        check(errors(m).size() == 1, "idempotent close preserves errors");
    }
    private static void lifetimes() throws Exception {
        AtomicInteger stopped = new AtomicInteger();
        var m = new MaaCapture.Manager(MaaCapture.customTarget("test",8),0);
        Supplier<MaaCapture.CaptureFrame> provider = new Supplier<>() {
            public MaaCapture.CaptureFrame get() { return frame(); }
        };
        WeakReference<Supplier<MaaCapture.CaptureFrame>> weak = new WeakReference<>(provider);
        check(!m.registerCustomUnit("wrong", CallbackTests::frame, null), "wrong registration rejected");
        check(m.registerCustomUnit("test", provider, stopped::incrementAndGet), "accepted registration");
        check(!m.registerCustomUnit("test", CallbackTests::frame, null), "duplicate registration rejected");
        provider = null;
        System.gc();
        check(weak.get() != null, "accepted callback retained");
        check(m.connect(), "connect after GC");
        var result = m.screencap();
        check(result != null && result.data()[0] == 10, "capture result");
        m.close(); m.close();
        check(stopped.get() == 1, "close inactive once");
        check(result.data()[0] == 10, "copied frame survives close");
    }
    public static void main(String[] args) throws Exception {
        callbackErrors();
        lifetimes();
        System.out.println("Java callback tests passed: " + checks + " checks");
    }
}
