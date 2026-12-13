using System;
using MaaCapture;

if (args.Length != 2) return 64;
CaptureFrame first, frame;
using (var manager = new Manager(CaptureTarget.Window(ulong.Parse(args[0]), ulong.Parse(args[1])), methods: 8)) {
    if (!manager.Connect()) throw new InvalidOperationException($"Connect failed: {manager.LastError().code}");
    first = manager.Screencap() ?? throw new InvalidOperationException("First capture failed");
    frame = manager.Screencap() ?? throw new InvalidOperationException("Second capture failed");
}
foreach (var (label, captured, flags) in new[] {("first", first, 5u), ("new", frame, 1u)}) {
    Console.WriteLine($"csharp {label}: step={captured.Step} bytes={captured.Data.Length} flags={captured.Sample.flags}");
    if (captured.Width != 100 || captured.Height != 80 || captured.Channels != 3 || captured.Step != 300 ||
        captured.Data.Length != 24000 || captured.Sample.flags != flags || captured.Source.native_id != ulong.Parse(args[0]) ||
        captured.Source.process_id != ulong.Parse(args[1])) throw new InvalidOperationException($"{label}: unexpected frame metadata");
    for (int i = 0; i < captured.Data.Length; i += 3)
        if (captured.Data[i] != 0 || captured.Data[i+1] != 0 || captured.Data[i+2] != 255)
            throw new InvalidOperationException($"{label}: unexpected fixture pixels");
}
return first.Sample.session_id != 0 && frame.Sample.session_id == first.Sample.session_id &&
    frame.Sample.sample_id > first.Sample.sample_id ? 0 : 1;
