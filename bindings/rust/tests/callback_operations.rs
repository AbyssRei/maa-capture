use maa_capture::{CaptureOptions,CaptureFrame,Manager,Target};
use std::cell::Cell;
use std::rc::Rc;
fn frame()->CaptureFrame{CaptureFrame::provider("test",vec![1,2,3,255],1,1,4,4,8).unwrap()}
fn manager()->Manager{Manager::new(CaptureOptions::new(Target::custom("test",8).unwrap())).unwrap()}
fn check(m:&Manager,phase:&str,value:u32){let errors=m.last_callback_errors();assert_eq!(errors.len(),1);assert_eq!(errors[0].phase,phase);assert_eq!(errors[0].payload.downcast_ref::<u32>(),Some(&value));}
#[test]
fn capture_report_resets_and_inactive_reports(){
 let mut m=manager();let calls=Rc::new(Cell::new(0));let c=calls.clone();
 assert!(m.register_custom("test",move||{let n=c.get();c.set(n+1);if n==1{std::panic::panic_any(77u32)}Some(frame())},||std::panic::panic_any(88u32)).unwrap());
 assert!(m.connect());assert!(m.last_callback_errors().is_empty());
 assert!(m.screencap().is_some());assert!(m.screencap().is_none());check(&m,"capture",77);
 m.inactive();check(&m,"inactive",88);
 assert!(m.connect());assert!(m.last_callback_errors().is_empty());
 m.close();check(&m,"inactive",88);m.close();check(&m,"inactive",88);
}
#[test]
fn drop_swallows_callback_panic(){let result=std::panic::catch_unwind(||{let mut m=manager();assert!(m.register_custom("test",||Some(frame()),||std::panic::panic_any(99u32)).unwrap());assert!(m.connect());});assert!(result.is_ok());}

#[test]
fn runtime_rejects_pipewire_cache() {
    let mut options = CaptureOptions::new(Target::custom("test", 8).unwrap());
    options.policy.flags = maa_capture::CapturePolicy::PIPEWIRE_CACHE;
    let error = Manager::new(options).err().expect("unavailable PipeWire cache accepted");
    assert!(error.contains("PipeWire caching"), "{error}");
}

#[test]
fn custom_protection_is_unknown() {
    let mut m = manager();
    assert!(m.register_custom("test", || Some(frame()), || {}).unwrap());
    assert!(m.connect());
    assert_eq!(m.screencap().unwrap().sample.protected_content_status, 0);
}
