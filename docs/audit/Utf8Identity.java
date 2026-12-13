package maa.capture;

// Public Java binding and native DLL; no desktop source required.
public final class Utf8Identity {
    private static void trial(String target, String registered, boolean expected, String returnedKey) {
        try (var manager = new MaaCapture.Manager(MaaCapture.customTarget(target, 8), 0)) {
            var sample = MaaCapture.providerFrame(registered, new byte[]{10, 20, 30, (byte)255}, 1, 1, 4, 4, 8);
            boolean ok = manager.registerCustomUnit(registered, () -> sample, null);
            if (ok != expected) throw new AssertionError("unexpected registration outcome");
            String actual = "";
            if (ok) {
                if (!manager.connect()) throw new AssertionError("connect failed");
                var frame = manager.screencap();
                if (frame == null) throw new AssertionError("missing frame");
                actual = MaaCapture.text(frame.source().source_key);
                if (!actual.equals(returnedKey)) throw new AssertionError("unexpected source key");
            }
            System.out.printf("targetFirstU16=%04x registeredFirstU16=%04x ok=%s returnedFirstU16=%04x error=%d%n",
                (int)target.charAt(0), (int)registered.charAt(0), ok,
                actual.isEmpty() ? 0 : (int)actual.charAt(0), manager.lastError().code);
        }
    }
    private static void trialEmbeddedNul() {
        try (var manager = new MaaCapture.Manager(MaaCapture.customTarget("audit", 8), 0)) {
            var sample = MaaCapture.providerFrame("audit", new byte[]{10, 20, 30, (byte)255}, 1, 1, 4, 4, 8);
            boolean ok = manager.registerCustomUnit("audit\0suffix", () -> sample, null);
            if (!ok || !manager.connect()) throw new AssertionError("truncated key did not register");
            var frame = manager.screencap();
            if (frame == null || !MaaCapture.text(frame.source().source_key).equals("audit")) throw new AssertionError("unexpected frame");
            System.out.printf("embedded_nul_registration=%s returned_key=%s%n", ok, MaaCapture.text(frame.source().source_key));
        }
    }
    public static void main(String[] args) {
        String invalid = String.valueOf((char)0xd800);
        String emoji = new String(Character.toChars(0x1f600));
        trial(invalid, "?", true, "?");
        trial("alpha", "beta", false, "");
        trial(emoji, emoji, true, emoji);
        trialEmbeddedNul();
    }
}
