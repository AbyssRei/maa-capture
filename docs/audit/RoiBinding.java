package maa.capture;

// Runs against the actual Java binding and roi_dxgi_window --serve fixture.
public final class RoiBinding {
    public static void main(String[] args) {
        if (args.length != 2) throw new IllegalArgumentException("expected HWND and PID");
        long hwnd = Long.parseLong(args[0]);
        long pid = Long.parseLong(args[1]);
        var target = MaaCapture.windowTarget(hwnd);
        target.process_id = pid;
        MaaCapture.CaptureFrame first, frame;
        try (var manager = new MaaCapture.Manager(target, 8)) {
            if (!manager.connect()) throw new IllegalStateException("connect failed: " + manager.lastError().code);
            first = manager.screencap();
            frame = manager.screencap();
            if (first == null || frame == null) throw new IllegalStateException("capture failed: " + manager.lastError().code);
        }
        check(first, "first", 5, hwnd, pid);
        check(frame, "new", 1, hwnd, pid);
        if (first.sample().session_id == 0 || frame.sample().session_id != first.sample().session_id ||
            frame.sample().sample_id <= first.sample().sample_id) throw new AssertionError("unexpected sample sequence");
    }

    private static void check(MaaCapture.CaptureFrame frame, String label, int flags, long hwnd, long pid) {
        byte[] data = frame.data();
        System.out.printf("java %s: step=%d bytes=%d flags=%d%n", label, frame.step(), data.length, frame.sample().flags);
        if (frame.width() != 100 || frame.height() != 80 || frame.channels() != 3 || frame.step() != 300 ||
            data.length != 24000 || frame.sample().flags != flags || frame.source().native_id != hwnd || frame.source().process_id != pid)
            throw new AssertionError(label + ": unexpected frame metadata");
        for (int i = 0; i < data.length; i += 3)
            if (data[i] != 0 || data[i+1] != 0 || data[i+2] != (byte)255)
                throw new AssertionError(label + ": unexpected fixture pixels");
    }
}
