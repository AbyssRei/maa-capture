//! Rust binding provider metadata and invalid-buffer behavior against the actual DLL.
use maa_capture::{CaptureFrame, Manager, Target};

fn main() {
    let bad = CaptureFrame::provider("audit", vec![b'x'], 1, 1, 4, 4, 8).expect("constructor accepts short buffer");
    let mut invalid = Manager::new(Target::custom("audit", 8).unwrap(), 0).unwrap();
    assert!(invalid.register_custom("audit", move || Some(bad.clone()), || {}).unwrap());
    assert!(!invalid.connect());
    println!("rust short buffer accepted by constructor, connect error={}", invalid.last_error().code);
    assert_ne!(invalid.last_error().code, 0);
    let mut manager = Manager::new(Target::custom("audit", 8).unwrap(), 0).unwrap();
    assert!(manager.register_custom("audit", || CaptureFrame::provider("audit", vec![10, 20, 30, 255], 1, 1, 4, 4, 8).ok(), || {}).unwrap());
    assert!(manager.connect());
    let frame = manager.screencap().expect("frame");
    assert_eq!(frame.data, vec![10, 20, 30]);
    let s = frame.source;
    println!("rust unit={} space={} axis={} valid={} semantics={} verification={}",
        s.coordinate_unit, s.coordinate_space, s.axis, s.valid_fields, s.pixel_semantics, s.verification);
    assert_eq!((s.coordinate_unit, s.coordinate_space, s.axis), (0, 0, 0));
    assert_eq!((s.valid_fields, s.pixel_semantics, s.verification), (0, 2, 1));
}
