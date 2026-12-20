using System;
using MaaCapture;

using var manager = new Manager(new CaptureOptions(CaptureTarget.Monitor(args[0]), Methods: ulong.Parse(args[1])));
if (!manager.Connect()) throw new Exception("fixture connect failed");
int count = int.Parse(args[2]);
for (int i = 0; i < count; ++i) {
    var sample = manager.Screencap()!.Sample;
    Console.WriteLine($"MASK {sample.session_id} {sample.sample_id} {sample.protected_content_status}");
}
