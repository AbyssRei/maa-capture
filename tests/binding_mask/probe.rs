use maa_capture::{CaptureOptions, Manager, Target};

fn main() {
    let args: Vec<_> = std::env::args().collect();
    let mut options = CaptureOptions::new(Target::monitor(&args[1]).unwrap());
    options.methods = args[2].parse().unwrap();
    let mut manager = Manager::new(options).unwrap();
    assert!(manager.connect());
    for _ in 0..args[3].parse::<usize>().unwrap() {
        let sample = manager.screencap().unwrap().sample;
        println!(
            "MASK {} {} {}",
            sample.session_id, sample.sample_id, sample.protected_content_status
        );
    }
}
