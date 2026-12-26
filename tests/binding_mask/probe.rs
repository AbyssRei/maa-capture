use maa_capture::{CaptureOptions, CapturePolicy, Manager, Target};

fn age(key: &str, method: u64, name: &str, policy: CapturePolicy) {
    let mut options = CaptureOptions::new(if name == "custom" {
        Target::custom(key, 8).unwrap()
    } else {
        Target::monitor(key).unwrap()
    });
    options.methods = if name == "custom" { 0 } else { method };
    options.policy = policy;
    let mut manager = match Manager::new(options) {
        Ok(manager) => manager,
        Err(error) => {
            println!("AGE {name} {error}");
            return;
        }
    };
    assert!(manager.connect());
    let sample = manager.screencap().unwrap().sample;
    println!(
        "AGE {name} {} {} {} {}",
        sample.session_id,
        sample.delivered_at_ns,
        sample.sampled_at_ns,
        sample.native_sampled_at_ns
    );
}

fn main() {
    let args: Vec<_> = std::env::args().collect();
    if args[3] == "age" {
        let method = args[2].parse().unwrap();
        for entry in &args[4..] {
            let v: Vec<_> = entry.split(':').collect();
            let wire: u64 = v[1].parse().unwrap();
            let mut flags = 0;
            if wire & 2 != 0 {
                flags |= CapturePolicy::DXGI_CACHE;
            }
            if wire & 8 != 0 {
                flags |= CapturePolicy::FRESH_ONLY;
            }
            age(
                &args[1],
                method,
                v[0],
                CapturePolicy {
                    flags,
                    max_sample_age_ns: v[2].parse().unwrap(),
                    max_native_sample_age_ns: v[3].parse().unwrap(),
                    ..Default::default()
                },
            );
        }
        // u64 precludes an out-of-range duration; native validates raw flags.
        age(
            &args[1],
            method,
            "unknown-flags",
            CapturePolicy {
                flags: 64,
                ..Default::default()
            },
        );
        return;
    }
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
