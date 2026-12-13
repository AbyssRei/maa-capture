package maa.capture;

// Public Java binding and native DLL; no visible desktop required.
public final class ProviderMetadata {
    public static void main(String[] args) {
        byte[] bytes = {10,20,30,(byte)255};
        var sample = MaaCapture.providerFrame("audit", bytes, 1, 1, 4, 4, 8);
        bytes[0] = 99;
        if (sample.data()[0] != 10) throw new AssertionError("input was not copied");
        var shortFrame = MaaCapture.providerFrame("audit", new byte[]{1}, 1, 1, 4, 4, 8);
        try (var manager = new MaaCapture.Manager(MaaCapture.customTarget("audit",8),0)) {
            if (!manager.registerCustomUnit("audit",()->shortFrame,null) || manager.connect()) throw new AssertionError("short frame accepted");
            System.out.println("java short constructor accepted; connect error=" + manager.lastError().code);
            if (manager.lastError().code == 0) throw new AssertionError("missing error");
        }
        try (var manager = new MaaCapture.Manager(MaaCapture.customTarget("audit",8),0)) {
            if (!manager.registerCustomUnit("audit",()->sample,null) || !manager.connect()) throw new AssertionError("connect failed");
            var frame = manager.screencap();
            if (frame == null || !java.util.Arrays.equals(frame.data(),new byte[]{10,20,30})) throw new AssertionError("pixel mismatch");
            var s = frame.source();
            System.out.printf("java unit=%d space=%d axis=%d valid=%d semantics=%d verification=%d%n",
                s.coordinate_unit,s.coordinate_space,s.axis,s.valid_fields,s.pixel_semantics,s.verification);
            if (s.valid_fields != 0 || s.pixel_semantics != 2 || s.verification != 1) throw new AssertionError("metadata mismatch");
        }
    }
}
