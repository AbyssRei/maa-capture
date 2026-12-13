// Compile against the actual bindings/rust library and run with the --serve fixture.
use maa_capture::{Manager, Target};

fn main() -> Result<(), String> {
    let args: Vec<String> = std::env::args().collect();
    if args.len() != 3 { return Err("Expected HWND and PID".into()); }
    let hwnd = args[1].parse().map_err(|_| "Invalid HWND")?;
    let pid = args[2].parse().map_err(|_| "Invalid PID")?;
    let (first, frame) = {
        let mut manager = Manager::new(Target::window(hwnd, pid)?, 8)?;
        if !manager.connect() { return Err(format!("Connect failed: {}", manager.last_error().code)); }
        let first = manager.screencap().ok_or("First capture failed")?;
        let frame = manager.screencap().ok_or("Second capture failed")?;
        (first, frame)
    };
    for (label, captured, flags) in [("first", &first, 5), ("new", &frame, 1)] {
        println!("rust {label}: step={} bytes={} flags={}", captured.step, captured.data.len(), captured.sample.flags);
        if (captured.width, captured.height, captured.channels, captured.step, captured.data.len()) != (100, 80, 3, 300, 24000)
            || captured.sample.flags != flags || captured.source.native_id != hwnd || captured.source.process_id != pid
            || !captured.data.chunks_exact(3).all(|p| p == [0, 0, 255]) {
            return Err(format!("{label}: unexpected layout, source, flags or fixture pixels"));
        }
    }
    if first.sample.session_id == 0 || frame.sample.session_id != first.sample.session_id || frame.sample.sample_id <= first.sample.sample_id {
        return Err("Unexpected sample sequence".into());
    }
    Ok(())
}
