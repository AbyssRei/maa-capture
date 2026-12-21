using System;
using MaaCapture;

if (args[2] == "age") {
    foreach (var entry in args[3..]) {
        var v = entry.Split(':');
        ulong wire = ulong.Parse(v[1]);
        var flags = ((wire & 2) != 0 ? CapturePolicyFlags.DxgiCache : 0)
                  | ((wire & 8) != 0 ? CapturePolicyFlags.FreshOnly : 0);
        Age(args[0], ulong.Parse(args[1]), v[0], flags, ulong.Parse(v[2]), ulong.Parse(v[3]));
    }
    // Durations are ulong; negative/overflow inputs cannot enter the constructor.
    Age(args[0], ulong.Parse(args[1]), "unknown-flags", (CapturePolicyFlags)64, 0, 0);
    return;
}

using var manager = new Manager(new CaptureOptions(CaptureTarget.Monitor(args[0]), Methods: ulong.Parse(args[1])));
if (!manager.Connect()) throw new Exception("fixture connect failed");
int count = int.Parse(args[2]);
for (int i = 0; i < count; ++i) {
    var sample = manager.Screencap()!.Sample;
    Console.WriteLine($"MASK {sample.session_id} {sample.sample_id} {sample.protected_content_status}");
}

static void Age(string key, ulong method, string name, CapturePolicyFlags flags, ulong libraryAge, ulong nativeAge) {
    bool custom = name == "custom";
    Manager manager;
    try {
        var policy = new CapturePolicy(Flags: flags, MaxSampleAgeNs: libraryAge, MaxNativeSampleAgeNs: nativeAge);
        manager = new Manager(new CaptureOptions(custom ? CaptureTarget.Custom(key) : CaptureTarget.Monitor(key),
            custom ? 0 : method, policy));
    } catch (ArgumentOutOfRangeException error) {
        Console.WriteLine($"AGE {name} {error.GetType().Name} {error.ParamName}");
        return;
    } catch (Exception error) when (error is InvalidOperationException or NotSupportedException) {
        Console.WriteLine($"AGE {name} {error.GetType().Name} {error.Message}");
        return;
    }
    using (manager) {
        if (!manager.Connect()) throw new Exception("fixture connect failed");
        var sample = manager.Screencap()!.Sample;
        Console.WriteLine($"AGE {name} {sample.session_id} {sample.delivered_at_ns} {sample.sampled_at_ns} {sample.native_sampled_at_ns}");
    }
}
