using System;
using MaaCapture;

static class Program {
    static void Trial(string target, string registered, bool expected, string expectedKey) {
        using var manager = new Manager(CaptureTarget.Custom(target));
        var source = Abi.New<MaaWSFrameInfo>();
        source.target_type = 5; source.scope = 8; source.source_key = Abi.Text(registered, 512);
        var sample = new CaptureFrame(new byte[] {10, 20, 30, 255}, 1, 1, 4, 4, source);
        bool ok = manager.RegisterCustomUnit(registered, () => sample);
        if (ok != expected) throw new Exception("unexpected registration outcome");
        string actual = "";
        if (ok) {
            if (!manager.Connect()) throw new Exception("connect failed");
            var frame = manager.Screencap() ?? throw new Exception("missing frame");
            actual = Abi.Text(frame.Source.source_key);
            if (actual != expectedKey) throw new Exception("unexpected source key");
        }
        Console.WriteLine($"targetFirstU16={(int)target[0]:x4} registeredFirstU16={(int)registered[0]:x4} ok={ok} returnedFirstU16={(actual.Length == 0 ? 0 : (int)actual[0]):x4} error={manager.LastError().code}");
    }
    static void Main() {
        Trial("\ud800", "\ufffd", true, "\ufffd");
        Trial("alpha", "beta", false, "");
        Trial("\ud83d\ude00", "\ud83d\ude00", true, "\ud83d\ude00");
        using var manager = new Manager(CaptureTarget.Custom("audit"));
        var source = Abi.New<MaaWSFrameInfo>();
        source.target_type = 5; source.scope = 8; source.source_key = Abi.Text("audit", 512);
        var sample = new CaptureFrame(new byte[] {10, 20, 30, 255}, 1, 1, 4, 4, source);
        bool ok = manager.RegisterCustomUnit("audit\0suffix", () => sample);
        if (!ok || !manager.Connect()) throw new Exception("truncated key did not register");
        var frame = manager.Screencap() ?? throw new Exception("missing frame");
        var actual = Abi.Text(frame.Source.source_key);
        if (actual != "audit") throw new Exception("unexpected frame");
        Console.WriteLine($"embedded_nul_registration={ok} returned_key={actual}");
    }
}
