package maa.capture;

public class MaskProbe {
    public static void main(String[] args) {
        var options = new MaaCapture.CaptureOptions(MaaCapture.monitorTarget(args[0]), Long.parseLong(args[1]));
        try (var manager = new MaaCapture.Manager(options)) {
            if (!manager.connect()) throw new AssertionError("fixture connect failed");
            for (int i = 0; i < Integer.parseInt(args[2]); ++i) {
                var sample = manager.screencap().sample();
                System.out.println("MASK " + sample.session_id + " " + sample.sample_id + " " + sample.protected_content_status);
            }
        }
    }
}
