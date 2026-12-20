//! ABI 4 explicit targets and owned frames. Windows x64 runtime support.
pub mod types;
pub use types::*;
use std::ffi::{c_char,c_void,CString};
use std::ptr;
use std::mem::size_of;
use std::panic::{catch_unwind,AssertUnwindSafe};
use std::sync::Arc;
use std::any::Any;
use std::cell::{Ref,RefCell};
use std::rc::Rc;
#[link(name="maa-capture")]
unsafe extern "C" {
    fn MaaWSGetAbiVersion()->u32;
    fn MaaWSGetApiFeatures()->u64;
    fn MaaWSManagerCreate(o:*const MaaWSCaptureOptions,e:*mut MaaWSError)->*mut c_void;
    fn MaaWSManagerDestroy(h:*mut c_void);
    fn MaaWSManagerConnect(h:*mut c_void)->u8;
    fn MaaWSManagerScreencap(h:*mut c_void,f:*mut *mut c_void)->u8;
    fn MaaWSFrameGetImage(f:*mut c_void,i:*mut MaaWSImageView)->u8;
    fn MaaWSFrameGetInfo(f:*mut c_void,i:*mut MaaWSFrameInfo)->u8;
    fn MaaWSFrameDestroy(f:*mut c_void);
    fn MaaWSManagerGetLastError(h:*mut c_void,e:*mut MaaWSError)->u8;
    fn MaaWSManagerInactive(h:*mut c_void);
    fn MaaWSManagerRegisterCustomUnit(h:*mut c_void,key:*const c_char,scope:u32,valid:u32,cb:*const Callbacks,ctx:*mut c_void)->u8;
}
// Resolve optional symbols only when advertised by the ABI 4 library.
#[cfg(windows)]
fn extension(name:&[u8])->*const c_void {
    #[link(name="kernel32")]
    unsafe extern "system" {fn GetModuleHandleW(name:*const u16)->*mut c_void;fn GetProcAddress(module:*mut c_void,name:*const c_char)->*const c_void;}
    let dll:Vec<u16>="maa-capture.dll\0".encode_utf16().collect();
    unsafe{GetProcAddress(GetModuleHandleW(dll.as_ptr()),name.as_ptr() as *const c_char)}
}
#[cfg(not(windows))]
fn extension(_name:&[u8])->*const c_void {ptr::null()}
type SampleQuery=unsafe extern "C" fn(*mut c_void,*mut MaaWSFrameSampleInfo)->u8;
type CancelGet=unsafe extern "C" fn(*mut c_void)->*mut c_void;
type CancelRequest=unsafe extern "C" fn(*mut c_void)->u8;
type CancelFree=unsafe extern "C" fn(*mut c_void);
#[derive(Default,Clone,Copy)]
pub struct CapturePolicy {pub flags:u64,pub max_sample_age_ns:u64,pub max_native_sample_age_ns:u64,pub connect_timeout_ns:u64,pub capture_timeout_ns:u64,pub first_frame_timeout_ns:u64}
impl CapturePolicy {pub const FRAMEPOOL_CACHE:u64=1;pub const DXGI_CACHE:u64=2;pub const STRICT_BACKGROUND:u64=4;pub const FRESH_ONLY:u64=8;pub const DIAGNOSTICS:u64=16;pub const PIPEWIRE_CACHE:u64=32;}
pub const FEATURE_PIPEWIRE_CACHE:u64=4096;
pub const FEATURE_PROTECTED_CONTENT_STATUS:u64=8192;
pub const FEATURE_NATIVE_SAMPLE_AGE:u64=16384;
/// Unknown status codes must be interpreted as unknown.
pub fn protected_content_status(value:u32)->u32 {match value {1|2=>value,_=>0}}
fn validate_policy(policy:CapturePolicy,features:u64)->Result<(),String>{
    if policy.flags&CapturePolicy::FRAMEPOOL_CACHE!=0 && features&16==0{return Err("Native library does not support FramePool caching".into());}
    if policy.flags&CapturePolicy::PIPEWIRE_CACHE!=0 && features&FEATURE_PIPEWIRE_CACHE==0{return Err("Native library does not support PipeWire caching".into());}
    if policy.max_native_sample_age_ns!=0 && features&FEATURE_NATIVE_SAMPLE_AGE==0{return Err("Native library does not support native sample age".into());}
    Ok(())
}
struct CancelInner {handle:*mut c_void,request:CancelRequest,free:CancelFree}
// The independently owned native handle contains only an immutable shared_ptr
// to an atomic signal. It never invokes the Manager or its provider callbacks.
unsafe impl Send for CancelInner {}
unsafe impl Sync for CancelInner {}
impl Drop for CancelInner {fn drop(&mut self){unsafe{(self.free)(self.handle)}}}
#[derive(Clone)]
pub struct Cancellation(Arc<CancelInner>);
impl Cancellation {pub fn request(&self)->bool{unsafe{(self.0.request)(self.0.handle)!=0}}}
pub fn method_behavior(method:u64)->Result<MaaWSMethodBehavior,String>{
    if unsafe{MaaWSGetAbiVersion()}!=4||unsafe{MaaWSGetApiFeatures()}&64==0{return Err("Native library does not support method behavior queries".into());}
    let address=extension(b"MaaWSGetMethodBehavior\0");if address.is_null(){return Err("Native behavior symbol missing".into());}
    type Query=unsafe extern "C" fn(u64,*mut MaaWSMethodBehavior,*mut MaaWSError)->u8;
    let query=unsafe{std::mem::transmute::<*const c_void,Query>(address)};
    let mut out:MaaWSMethodBehavior=zero();out.struct_size=size_of::<MaaWSMethodBehavior>() as u32;
    let mut e:MaaWSError=zero();e.struct_size=size_of::<MaaWSError>() as u32;
    if unsafe{query(method,&mut out,&mut e)}==0{return Err(String::from_utf8_lossy(&e.message).trim_end_matches('\0').into());}Ok(out)
}
pub fn text<const N:usize>(s:&str)->Result<[u8;N],String> {
    if s.len()>=N||s.contains('\0'){return Err("UTF-8 key exceeds capacity or contains NUL".into());}
    let mut out=[0;N];out[..s.len()].copy_from_slice(s.as_bytes());Ok(out)
}
fn zero<T>()->T {unsafe{std::mem::zeroed()}}
pub struct Target(MaaWSCaptureTarget);
impl Target {
    pub fn monitor(key:&str)->Result<Self,String>{let mut t:MaaWSCaptureTarget=zero();t.struct_size=size_of::<MaaWSCaptureTarget>() as u32;t.type_=1;t.source_key=text(key)?;Ok(Self(t))}
    pub fn window(id:u64,pid:u64)->Result<Self,String>{if id==0{return Err("Window ID is required".into());}let mut t:MaaWSCaptureTarget=zero();t.struct_size=size_of::<MaaWSCaptureTarget>() as u32;t.type_=2;t.platform=1;t.window_id=id;t.process_id=pid;Ok(Self(t))}
    pub fn custom(key:&str,scope:u32)->Result<Self,String>{let mut t:MaaWSCaptureTarget=zero();t.struct_size=size_of::<MaaWSCaptureTarget>() as u32;t.type_=5;t.scope=scope;t.source_key=text(key)?;Ok(Self(t))}
}
#[derive(Clone)]
pub struct CaptureFrame {pub data:Vec<u8>,pub width:u32,pub height:u32,pub channels:u32,pub step:u64,pub source:MaaWSFrameInfo,pub sample:MaaWSFrameSampleInfo}
impl CaptureFrame {
    pub fn provider(key:&str,data:Vec<u8>,width:u32,height:u32,channels:u32,step:u64,scope:u32)->Result<Self,String>{
        let mut source:MaaWSFrameInfo=zero();source.struct_size=size_of::<MaaWSFrameInfo>() as u32;source.target_type=5;source.scope=scope;source.source_key=text(key)?;
        Ok(Self{data,width,height,channels,step,source,sample:zero()})
    }
}
#[repr(C)]
struct Callbacks {size:u32,reserved:u32,connect:Option<unsafe extern "C" fn(*mut c_void)->u8>,capture:unsafe extern "C" fn(*mut c_void,*mut MaaWSFrameInput,*mut MaaWSError)->u8,release:unsafe extern "C" fn(*mut c_void),inactive:unsafe extern "C" fn(*mut c_void)}
/// An original Rust panic raised by a provider callback during the last operation.
pub struct CallbackFailure {pub phase:&'static str,pub payload:Box<dyn Any+Send>}
type CallbackErrors=Rc<RefCell<Vec<CallbackFailure>>>;
struct Provider {capture:Box<dyn FnMut()->Option<CaptureFrame>>,frame:Option<CaptureFrame>,inactive:Box<dyn FnMut()>,errors:CallbackErrors}
unsafe extern "C" fn capture(ctx:*mut c_void,out:*mut MaaWSFrameInput,_error:*mut MaaWSError)->u8 {
    catch_unwind(AssertUnwindSafe(||{
        let p=unsafe{&mut *(ctx as *mut Provider)};p.frame=(p.capture)();
        if let Some(f)=&p.frame {
            let mut input:MaaWSFrameInput=zero();input.struct_size=size_of::<MaaWSFrameInput>() as u32;
            input.image=MaaWSImageView{struct_size:size_of::<MaaWSImageView>() as u32,width:f.width,height:f.height,channels:f.channels,step:f.step,data_size:f.data.len() as u64,data:f.data.as_ptr() as *const c_void};
            input.info=f.source;unsafe{*out=input};1
        }else{0}
    })).unwrap_or_else(|payload|{unsafe{(&*(ctx as *mut Provider)).errors.borrow_mut().push(CallbackFailure{phase:"capture",payload})};0})
}
unsafe extern "C" fn release(ctx:*mut c_void){unsafe{(*(ctx as *mut Provider)).frame=None;}}
unsafe extern "C" fn inactive(ctx:*mut c_void){if let Err(payload)=catch_unwind(AssertUnwindSafe(||unsafe{((*(ctx as *mut Provider)).inactive)()})){unsafe{(&*(ctx as *mut Provider)).errors.borrow_mut().push(CallbackFailure{phase:"inactive",payload})};}}
pub struct CaptureOptions {
    pub target: Target,
    pub methods: u64,
    pub policy: CapturePolicy,
}
impl CaptureOptions {
    pub fn new(target: Target) -> Self {
        Self { target, methods: 0, policy: CapturePolicy::default() }
    }
}

pub struct Manager {handle:*mut c_void,scope:u32,providers:Vec<Box<Provider>>,sample_query:Option<SampleQuery>,features:u64,callback_errors:CallbackErrors}
impl Manager {
    pub fn new(options: CaptureOptions) -> Result<Self, String> {
        let CaptureOptions { target, methods, policy } = options;
        if !cfg!(all(target_os="windows",target_arch="x86_64")){return Err("Rust binding runtime supports Windows x64".into());}
        if unsafe{MaaWSGetAbiVersion()}!=4{return Err("maa-capture binding requires ABI 4".into());}
        let scope=target.0.scope;
        let options=MaaWSCaptureOptions{struct_size:size_of::<MaaWSCaptureOptions>() as u32,reserved:0,target:target.0,methods,policy:MaaWSCapturePolicy{flags:policy.flags,max_sample_age_ns:policy.max_sample_age_ns,max_native_sample_age_ns:policy.max_native_sample_age_ns,connect_timeout_ns:policy.connect_timeout_ns,capture_timeout_ns:policy.capture_timeout_ns,first_frame_timeout_ns:policy.first_frame_timeout_ns}};
        let mut e:MaaWSError=zero();e.struct_size=size_of::<MaaWSError>() as u32;
        let features=unsafe{MaaWSGetApiFeatures()};
        validate_policy(policy,features)?;
        let sample_query=if features&8!=0 {
            let address=extension(b"MaaWSFrameGetSampleInfo\0");
            if address.is_null(){return Err("Native sample metadata symbol missing".into());}
            Some(unsafe{std::mem::transmute::<*const c_void,SampleQuery>(address)})
        }else{None};
        let h=unsafe{MaaWSManagerCreate(&options,&mut e)};
        if h.is_null(){return Err(String::from_utf8_lossy(&e.message).trim_end_matches('\0').into());}
        Ok(Self{handle:h,scope,providers:Vec::new(),sample_query,features,callback_errors:Rc::new(RefCell::new(Vec::new()))})
    }
    fn require(&self)->*mut c_void{assert!(!self.handle.is_null(),"Manager is closed");self.handle}
    /// Callback panics from the most recent connect, screencap, inactive or first close.
    pub fn last_callback_errors(&self)->Ref<'_,[CallbackFailure]>{Ref::map(self.callback_errors.borrow(),|errors|errors.as_slice())}
    pub fn connect(&mut self)->bool{self.callback_errors.borrow_mut().clear();unsafe{MaaWSManagerConnect(self.require())!=0}}
    pub fn cancellation_handle(&self)->Result<Cancellation,String>{
        if self.features&128==0{return Err("Native library does not support cancellation".into());}
        let get=extension(b"MaaWSManagerGetCancellationHandle\0");let request=extension(b"MaaWSCancelRequest\0");let free=extension(b"MaaWSCancelHandleDestroy\0");
        if get.is_null()||request.is_null()||free.is_null(){return Err("Native cancellation symbols missing".into());}
        let get=unsafe{std::mem::transmute::<*const c_void,CancelGet>(get)};let handle=unsafe{get(self.require())};
        if handle.is_null(){return Err("Cancellation handle creation failed".into());}
        Ok(Cancellation(Arc::new(CancelInner{handle,request:unsafe{std::mem::transmute::<*const c_void,CancelRequest>(request)},free:unsafe{std::mem::transmute::<*const c_void,CancelFree>(free)}})))
    }
    pub fn register_custom(&mut self,key:&str,callback:impl FnMut()->Option<CaptureFrame>+'static,stop:impl FnMut()+'static)->Result<bool,String>{
        let key=CString::new(key).map_err(|e|e.to_string())?;
        let mut p=Box::new(Provider{capture:Box::new(callback),frame:None,inactive:Box::new(stop),errors:self.callback_errors.clone()});
        let callbacks=Callbacks{size:size_of::<Callbacks>() as u32,reserved:0,connect:None,capture,release,inactive};
        let ok=unsafe{MaaWSManagerRegisterCustomUnit(self.require(),key.as_ptr(),self.scope,0,&callbacks,(&mut *p) as *mut Provider as *mut c_void)!=0};
        if ok{self.providers.push(p);}Ok(ok)
    }
    pub fn screencap(&mut self)->Option<CaptureFrame>{
        self.callback_errors.borrow_mut().clear();
        let mut f=ptr::null_mut();if unsafe{MaaWSManagerScreencap(self.require(),&mut f)}==0{return None;}
        struct Frame(*mut c_void);impl Drop for Frame{fn drop(&mut self){unsafe{MaaWSFrameDestroy(self.0)}}}
        let guard=Frame(f);let mut i:MaaWSImageView=zero();i.struct_size=size_of::<MaaWSImageView>() as u32;
        let mut source:MaaWSFrameInfo=zero();source.struct_size=size_of::<MaaWSFrameInfo>() as u32;
        if unsafe{MaaWSFrameGetImage(guard.0,&mut i)==0||MaaWSFrameGetInfo(guard.0,&mut source)==0}{return None;}
        let length=usize::try_from(i.data_size).ok()?;
        let data=unsafe{std::slice::from_raw_parts(i.data as *const u8,length)}.to_vec();
        let mut sample:MaaWSFrameSampleInfo=zero();sample.struct_size=size_of::<MaaWSFrameSampleInfo>() as u32;
        if let Some(query)=self.sample_query {if unsafe{query(guard.0,&mut sample)}==0{return None;}}
        sample.protected_content_status = if self.features & FEATURE_PROTECTED_CONTENT_STATUS != 0 {
            protected_content_status(sample.protected_content_status)
        } else { 0 };
        Some(CaptureFrame{data,width:i.width,height:i.height,channels:i.channels,step:i.step,source,sample})
    }
    pub fn last_error(&self)->MaaWSError{let mut e:MaaWSError=zero();e.struct_size=size_of::<MaaWSError>() as u32;unsafe{MaaWSManagerGetLastError(self.require(),&mut e)};e}
    pub fn inactive(&mut self){self.callback_errors.borrow_mut().clear();unsafe{MaaWSManagerInactive(self.require())}}
    pub fn close(&mut self){if !self.handle.is_null(){self.callback_errors.borrow_mut().clear();unsafe{MaaWSManagerDestroy(self.handle)};self.handle=ptr::null_mut();self.providers.clear();}}
}
impl Drop for Manager{fn drop(&mut self){self.close();}}

#[cfg(test)]
mod abi4_tests {
    use super::*;
    #[test]
    fn layouts_and_policy_features() {
        assert_eq!(size_of::<MaaWSCapturePolicy>(),48);
        assert_eq!(size_of::<MaaWSCaptureOptions>(),880);
        assert_eq!(std::mem::offset_of!(MaaWSCaptureOptions,policy),832);
        assert_eq!(size_of::<MaaWSFrameSampleInfo>(),64);
        assert_eq!(std::mem::offset_of!(MaaWSFrameSampleInfo,protected_content_status),56);
        assert!(validate_policy(CapturePolicy{connect_timeout_ns:1,..Default::default()},0).is_ok());
        let age=CapturePolicy{max_native_sample_age_ns:1,..Default::default()};
        assert!(validate_policy(age,0).is_err());
        assert!(validate_policy(age,FEATURE_NATIVE_SAMPLE_AGE).is_ok());
        let cache=CapturePolicy{flags:CapturePolicy::PIPEWIRE_CACHE,..Default::default()};
        assert!(validate_policy(cache,0).is_err());
        assert!(validate_policy(cache,FEATURE_PIPEWIRE_CACHE).is_ok());
        assert_eq!(protected_content_status(1),1);
        assert_eq!(protected_content_status(2),2);
        assert_eq!(protected_content_status(3),0);
    }
}
