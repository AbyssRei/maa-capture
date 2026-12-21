package maa.capture;

public class MaskProbe {
    private static void age(String key, long method, String name, long flags, long libraryAge, long nativeAge) {
        boolean custom = name.equals("custom");
        MaaCapture.Manager manager;
        try {
            var target = custom ? MaaCapture.customTarget(key, 8) : MaaCapture.monitorTarget(key);
            var policy = new MaaCapture.CapturePolicy(flags, libraryAge, nativeAge, 0, 0, 0);
            manager = new MaaCapture.Manager(new MaaCapture.CaptureOptions(target, custom ? 0 : method, policy));
        } catch (IllegalArgumentException | UnsupportedOperationException error) {
            System.out.println("AGE " + name + " " + error.getClass().getSimpleName() + " " + error.getMessage());
            return;
        }
        try (manager) {
            if (!manager.connect()) throw new AssertionError("fixture connect failed");
            var sample = manager.screencap().sample();
            System.out.printf("AGE %s %d %d %d %d%n", name, sample.session_id, sample.delivered_at_ns,
                    sample.sampled_at_ns, sample.native_sampled_at_ns);
        }
    }

    public static void main(String[] args) {
        if (args[2].equals("age")) {
            long method = Long.parseLong(args[1]);
            for (int i = 3; i < args.length; ++i) {
                var v = args[i].split(":");
                long wire = Long.parseLong(v[1]);
                long flags = ((wire & 2) != 0 ? MaaCapture.POLICY_DXGI_CACHE : 0)
                        | ((wire & 8) != 0 ? MaaCapture.POLICY_FRESH_ONLY : 0);
                age(args[0], method, v[0], flags, Long.parseLong(v[2]), Long.parseLong(v[3]));
            }
            age(args[0], method, "negative-native", 0, 0, -1);
            age(args[0], method, "negative-library", 0, -1, 0);
            return;
        }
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
