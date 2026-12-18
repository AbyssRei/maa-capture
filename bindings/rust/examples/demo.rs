use maa_capture::{CaptureOptions,Manager,Target,CaptureFrame,CapturePolicy,method_behavior};
fn main(){
    if std::env::args().nth(1).as_deref() == Some("--reject-abi3") {
        let options = CaptureOptions::new(Target::custom("test", 8).unwrap());
        assert_eq!(Manager::new(options).err().as_deref(), Some("maa-capture binding requires ABI 4"));
        println!("Rust ABI 3 library rejected");
        return;
    }
    assert!(Manager::new(CaptureOptions { policy: CapturePolicy{flags:CapturePolicy::FRAMEPOOL_CACHE,..Default::default()}, ..CaptureOptions::new(Target::custom("test",8).unwrap()) }).is_err());
    let mut m=Manager::new(CaptureOptions::new(Target::custom("test",8).unwrap())).unwrap();
    assert!(m.register_custom("test",||Some(CaptureFrame::provider("test",vec![10,20,30,255],1,1,4,4,8).unwrap()),||{}).unwrap());
    assert!(m.connect());
    let f=m.screencap().unwrap();assert_eq!(f.data,vec![10,20,30]);assert_eq!(f.source.source_key[0],b't');
    assert_eq!(f.sample.sample_id,0);assert_eq!(f.sample.sampled_at_ns,0);assert_eq!(f.sample.native_sampled_at_ns,0);assert_eq!(f.sample.native_clock,0);assert_eq!(f.sample.reserved,0);
    m.inactive();m.close();m.close();
    {
        let mut manager=Manager::new(CaptureOptions { policy: CapturePolicy{connect_timeout_ns:1_000_000_000,..Default::default()}, ..CaptureOptions::new(Target::custom("test",8).unwrap()) }).unwrap();
            let signal=manager.cancellation_handle().unwrap();assert!(!signal.request());let callback_signal=signal.clone();
            assert!(manager.register_custom("test",move||{assert!(callback_signal.request());Some(CaptureFrame::provider("test",vec![1,2,3,255],1,1,4,4,8).unwrap())},||{}).unwrap());
            assert!(!manager.connect());assert_eq!(manager.last_error().code,15);manager.close();assert!(!signal.request());
            assert_ne!(method_behavior(16).unwrap().flags&1,0);
    }
    println!("Rust ABI 4 OK");
}
