package maa.capture;
import com.sun.jna.*;
import com.sun.jna.ptr.PointerByReference;
import java.nio.charset.StandardCharsets;
import java.util.*;
import java.util.function.Supplier;
public final class MaaCapture extends NativeTypes {
    public interface Api extends Library {
        int MaaWSGetAbiVersion();
        long MaaWSGetApiFeatures();
        byte MaaWSGetMethodBehavior(long method,MaaWSMethodBehavior behavior,MaaWSError e);
        Pointer MaaWSManagerGetCancellationHandle(Pointer manager);
        byte MaaWSCancelRequest(Pointer cancellation);
        void MaaWSCancelHandleDestroy(Pointer cancellation);
        byte MaaWSFrameGetSampleInfo(Pointer f,MaaWSFrameSampleInfo i);
        Pointer MaaWSManagerCreate(MaaWSCaptureOptions o,MaaWSError e);
        void MaaWSManagerDestroy(Pointer h);
        byte MaaWSManagerConnect(Pointer h);
        byte MaaWSManagerScreencap(Pointer h,PointerByReference f);
        byte MaaWSManagerGetLastError(Pointer h,MaaWSError e);
        byte MaaWSFrameGetImage(Pointer f,MaaWSImageView i);
        byte MaaWSFrameGetInfo(Pointer f,MaaWSFrameInfo i);
        void MaaWSFrameDestroy(Pointer f);
        void MaaWSManagerInactive(Pointer h);
        byte MaaWSManagerRegisterCustomUnit(Pointer h,String key,int scope,int valid,Callbacks cb,Pointer ctx);
    }
    public static ProtectedContentStatus protectedContentStatus(MaaWSFrameSampleInfo sample) {
        return switch(sample.protected_content_status) {
            case 1 -> ProtectedContentStatus.NOT_REPORTED_MASKED;
            case 2 -> ProtectedContentStatus.MASKED;
            default -> ProtectedContentStatus.UNKNOWN;
        };
    }
    public enum ProtectedContentStatus { UNKNOWN, NOT_REPORTED_MASKED, MASKED }
    public static final long FEATURE_PIPEWIRE_CACHE=4096, FEATURE_PROTECTED_CONTENT_STATUS=8192, FEATURE_NATIVE_SAMPLE_AGE=16384;
    public static final long POLICY_FRAMEPOOL_CACHE=1, POLICY_DXGI_CACHE=2, POLICY_STRICT_BACKGROUND=4,
        POLICY_FRESH_ONLY=8, POLICY_DIAGNOSTICS=16, POLICY_PIPEWIRE_CACHE=32;
    public interface CaptureCallback extends Callback {byte invoke(Pointer ctx,Pointer frame,Pointer error);}
    public interface VoidCallback extends Callback {void invoke(Pointer ctx);}
    @Structure.FieldOrder({"struct_size","reserved","connect","screencap","release_frame","inactive"})
    public static class Callbacks extends Structure {
        public int struct_size,reserved;public Pointer connect;
        public CaptureCallback screencap;public VoidCallback release_frame,inactive;
    }
    public static <T extends Structure> T sized(T s) {
        try{s.getClass().getField("struct_size").setInt(s,s.size());return s;}catch(ReflectiveOperationException e){throw new IllegalStateException(e);}
    }
    public static byte[] text(String s,int capacity) {
        if(s.indexOf(0)>=0)throw new IllegalArgumentException("NUL in UTF-8 string");
        byte[] bytes=s.getBytes(StandardCharsets.UTF_8);if(bytes.length>=capacity)throw new IllegalArgumentException("UTF-8 string exceeds capacity");
        return Arrays.copyOf(bytes,capacity);
    }
    public static String text(byte[] bytes){int n=0;while(n<bytes.length&&bytes[n]!=0)++n;return new String(bytes,0,n,StandardCharsets.UTF_8);}
    public static MaaWSCaptureTarget customTarget(String key,int scope){var t=sized(new MaaWSCaptureTarget());t.type=5;t.scope=scope;t.source_key=text(key,512);return t;}
    public static MaaWSCaptureTarget monitorTarget(String key){var t=sized(new MaaWSCaptureTarget());t.type=1;t.source_key=text(key,512);return t;}
    public static MaaWSCaptureTarget windowTarget(long id){if(id<=0)throw new IllegalArgumentException("Positive window ID required");var t=sized(new MaaWSCaptureTarget());t.type=2;t.platform=1;t.window_id=id;return t;}
    public record CaptureFrame(byte[] data,int width,int height,int channels,long step,MaaWSFrameInfo source,MaaWSFrameSampleInfo sample){
        public CaptureFrame(byte[] data,int width,int height,int channels,long step,MaaWSFrameInfo source){this(data,width,height,channels,step,source,sized(new MaaWSFrameSampleInfo()));}
    }
    public record CapturePolicy(long flags,long maxSampleAgeNs,long maxNativeSampleAgeNs,long connectTimeoutNs,long captureTimeoutNs,long firstFrameTimeoutNs){
        public CapturePolicy(long flags){this(flags,0,0,0,0,0);}
        public CapturePolicy{if(flags<0||(flags&~63L)!=0||maxSampleAgeNs<0||maxNativeSampleAgeNs<0||connectTimeoutNs<0||captureTimeoutNs<0||firstFrameTimeoutNs<0)throw new IllegalArgumentException("Invalid policy flags or negative duration");}
    }
    public static final class Cancellation implements AutoCloseable {
        private final Api api;private Pointer handle;
        private Cancellation(Api api,Pointer handle){this.api=api;this.handle=handle;if(handle==null)throw new IllegalStateException("Cancellation handle creation failed");}
        public synchronized boolean request(){if(handle==null)throw new IllegalStateException("Cancellation handle is closed");return api.MaaWSCancelRequest(handle)!=0;}
        public synchronized void close(){if(handle!=null){api.MaaWSCancelHandleDestroy(handle);handle=null;}}
    }
    public static MaaWSMethodBehavior methodBehavior(long method){
        var api=Native.load("maa-capture",Api.class);
        if(api.MaaWSGetAbiVersion()!=4||(api.MaaWSGetApiFeatures()&64)==0)throw new UnsupportedOperationException("Native library does not support method behavior queries");
        var behavior=sized(new MaaWSMethodBehavior());var error=sized(new MaaWSError());
        if(api.MaaWSGetMethodBehavior(method,behavior,error)==0)throw new IllegalArgumentException(text(error.message));return behavior;
    }
    public static CaptureFrame providerFrame(String key,byte[] data,int width,int height,int channels,long step,int scope){
        if(width<=0||height<=0||step<0)throw new IllegalArgumentException("Invalid image dimensions");
        var source=sized(new MaaWSFrameInfo());source.target_type=5;source.scope=scope;source.source_key=text(key,512);
        return new CaptureFrame(data.clone(),width,height,channels,step,source);
    }
    public record CallbackFailure(String phase, Throwable error) {}
    public record CaptureOptions(MaaWSCaptureTarget target, long methods, CapturePolicy policy) {
        public CaptureOptions {
            Objects.requireNonNull(target, "target");
            Objects.requireNonNull(policy, "policy");
            if (methods < 0) throw new IllegalArgumentException("Methods must be nonnegative");
        }
        public CaptureOptions(MaaWSCaptureTarget target) { this(target, 0); }
        public CaptureOptions(MaaWSCaptureTarget target, long methods) { this(target, methods, new CapturePolicy(0)); }
    }
    public static final class Manager implements AutoCloseable {
        private final List<CallbackFailure> callbackErrors=Collections.synchronizedList(new ArrayList<>());
        public List<CallbackFailure> lastCallbackErrors(){synchronized(callbackErrors){return List.copyOf(callbackErrors);}}
        private final Api api;
        private Pointer handle;
        private final int scope;
        private final long features;
        private final List<Callbacks> callbacks=new ArrayList<>();
        public Manager(CaptureOptions options) {
            var policy = options.policy();
            if(!Platform.isWindows()||!Platform.ARCH.equals("x86-64"))throw new UnsupportedOperationException("Java binding supports Windows x64");
            api=Native.load("maa-capture",Api.class,Map.of(Library.OPTION_STRING_ENCODING,"UTF-8"));
            if(api.MaaWSGetAbiVersion()!=4)throw new IllegalStateException("maa-capture binding requires ABI 4");
            features=api.MaaWSGetApiFeatures();
            var library=NativeLibrary.getInstance("maa-capture");
            for(String symbol:new String[]{"MaaWSManagerCreate","MaaWSManagerDestroy","MaaWSManagerConnect","MaaWSManagerScreencap","MaaWSFrameGetImage","MaaWSFrameGetInfo","MaaWSFrameDestroy","MaaWSManagerRegisterCustomUnit","MaaWSManagerGetLastError","MaaWSManagerInactive"})
                library.getFunction(symbol);
            var o=sized(new MaaWSCaptureOptions());o.target=options.target();o.methods=options.methods();scope=o.target.scope;
            o.policy.flags=policy.flags();
            o.policy.max_sample_age_ns=policy.maxSampleAgeNs();o.policy.max_native_sample_age_ns=policy.maxNativeSampleAgeNs();
            o.policy.connect_timeout_ns=policy.connectTimeoutNs();o.policy.capture_timeout_ns=policy.captureTimeoutNs();o.policy.first_frame_timeout_ns=policy.firstFrameTimeoutNs();
            if((o.policy.flags&POLICY_FRAMEPOOL_CACHE)!=0&&(features&16)==0)throw new UnsupportedOperationException("Native library does not support FramePool caching");
            if((o.policy.flags&POLICY_PIPEWIRE_CACHE)!=0&&(features&4096)==0)throw new UnsupportedOperationException("Native library does not support PipeWire caching");
            if(o.policy.max_native_sample_age_ns!=0&&(features&FEATURE_NATIVE_SAMPLE_AGE)==0)throw new UnsupportedOperationException("Native library does not support native sample age limits");
            var e=sized(new MaaWSError());
            handle=api.MaaWSManagerCreate(o,e);
            if(handle==null)throw new IllegalArgumentException(text(e.message));
        }
        private Pointer require(){if(handle==null)throw new IllegalStateException("Manager is closed");return handle;}
        public boolean connect(){var h=require();callbackErrors.clear();return api.MaaWSManagerConnect(h)!=0;}
        public Cancellation cancellationHandle(){if((features&128)==0)throw new UnsupportedOperationException("Native library does not support cancellation");return new Cancellation(api,api.MaaWSManagerGetCancellationHandle(require()));}
        public MaaWSError lastError(){var e=sized(new MaaWSError());api.MaaWSManagerGetLastError(require(),e);return e;}
        public boolean registerCustomUnit(String key,Supplier<CaptureFrame> provider,Runnable stop){
            var cb=new Callbacks();cb.struct_size=cb.size();final Memory[] pixels={null};
            cb.screencap=(ctx,out,err)->{
                try {
                    var f=provider.get();if(f==null)return 0;
                    pixels[0]=new Memory(f.data.length);pixels[0].write(0,f.data,0,f.data.length);
                    var input=new MaaWSFrameInput(out);input.image=sized(new MaaWSImageView());input.image.width=f.width;input.image.height=f.height;
                    input.image.channels=f.channels;input.image.step=f.step;input.image.data_size=f.data.length;input.image.data=pixels[0];input.info=f.source;
                    input.write();return 1;
                }catch(Throwable error){callbackErrors.add(new CallbackFailure("capture",error));return 0;}
            };
            cb.release_frame=ctx->{if(pixels[0]!=null){pixels[0].close();pixels[0]=null;}};
            cb.inactive=ctx->{try{if(stop!=null)stop.run();}catch(Throwable error){callbackErrors.add(new CallbackFailure("inactive",error));}};
            boolean ok=api.MaaWSManagerRegisterCustomUnit(require(),key,scope,0,cb,null)!=0;if(ok)callbacks.add(cb);return ok;
        }
        public CaptureFrame screencap(){
            var h=require();callbackErrors.clear();var ref=new PointerByReference();if(api.MaaWSManagerScreencap(h,ref)==0)return null;
            Pointer f=ref.getValue();
            try {
                var i=sized(new MaaWSImageView());var source=sized(new MaaWSFrameInfo());
                if(api.MaaWSFrameGetImage(f,i)==0||api.MaaWSFrameGetInfo(f,source)==0)throw new IllegalStateException("Invalid native frame");
                var sample=sized(new MaaWSFrameSampleInfo());
                if((features&8)!=0&&api.MaaWSFrameGetSampleInfo(f,sample)==0)throw new IllegalStateException("Invalid sample metadata");
                if ((features & FEATURE_PROTECTED_CONTENT_STATUS) == 0 || protectedContentStatus(sample) == ProtectedContentStatus.UNKNOWN)
                    sample.protected_content_status = 0;
                return new CaptureFrame(i.data.getByteArray(0,Math.toIntExact(i.data_size)),i.width,i.height,i.channels,i.step,source,sample);
            }finally{api.MaaWSFrameDestroy(f);}
        }
        public void inactive(){var h=require();callbackErrors.clear();api.MaaWSManagerInactive(h);}
        public void close(){if(handle!=null){callbackErrors.clear();api.MaaWSManagerDestroy(handle);handle=null;callbacks.clear();}}
    }
}
