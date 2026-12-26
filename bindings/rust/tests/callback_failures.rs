use maa_capture::{CaptureOptions,CaptureFrame, Manager, Target};
use std::cell::Cell;
use std::rc::Rc;

fn frame() -> CaptureFrame { CaptureFrame::provider("test", vec![10,20,30,255], 1,1,4,4,8).unwrap() }
fn manager() -> Manager { Manager::new(CaptureOptions::new(Target::custom("test",8).unwrap())).unwrap() }

#[test]
fn existing_lifecycle_and_registration() {
    let mut m=manager();
    let dropped=Rc::new(Cell::new(0));
    struct Marker(Rc<Cell<i32>>); impl Drop for Marker {fn drop(&mut self){self.0.set(self.0.get()+1)}}
    let wrong=Marker(dropped.clone());
    assert!(!m.register_custom("wrong",move||{let _=&wrong;Some(frame())},||{}).unwrap());
    assert_eq!(dropped.get(),1);
    assert!(m.register_custom("test",||Some(frame()),||{}).unwrap());
    let duplicate=Marker(dropped.clone());
    assert!(!m.register_custom("test",move||{let _=&duplicate;Some(frame())},||{}).unwrap());
    assert_eq!(dropped.get(),2);
    assert!(m.connect());
    let f=m.screencap().unwrap();
    m.inactive();m.close();m.close();
    assert_eq!(f.data,vec![10,20,30]);
}

#[test]
fn baseline_panics_are_caught_and_native_error_survives() {
    let mut m=manager();
    assert!(m.register_custom("test",||std::panic::panic_any(1234u32),||std::panic::panic_any(5678u32)).unwrap());
    assert!(!m.connect());
    assert_ne!(m.last_error().code,0);
    let errors=m.last_callback_errors();
    assert_eq!(errors.len(),2);
    assert_eq!(errors[0].phase,"capture");
    assert_eq!(errors[0].payload.downcast_ref::<u32>(),Some(&1234));
    assert_eq!(errors[1].phase,"inactive");
    assert_eq!(errors[1].payload.downcast_ref::<u32>(),Some(&5678));
    drop(errors);
    m.close();
    assert!(m.last_callback_errors().is_empty());
    m.close();
    assert!(m.last_callback_errors().is_empty());
}
