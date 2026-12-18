package maa.capture;
public class Sample {
    public static void main(String[] args){
        if (args.length == 1 && args[0].equals("--reject-abi3")) {
            try (var manager = new MaaCapture.Manager(new MaaCapture.CaptureOptions(MaaCapture.customTarget("test", 8)))) {
                throw new AssertionError("ABI 3 library accepted");
            } catch (IllegalStateException e) {
                if (!"maa-capture binding requires ABI 4".equals(e.getMessage())) throw e;
                System.out.println("Java ABI 3 library rejected");
                return;
            }
        }
        int[] stopped={0};
        boolean rejected=false;try(var invalid=new MaaCapture.Manager(new MaaCapture.CaptureOptions(MaaCapture.customTarget("test",8),0,new MaaCapture.CapturePolicy(MaaCapture.POLICY_FRAMEPOOL_CACHE)))){}catch(IllegalArgumentException|UnsupportedOperationException e){rejected=true;}
        if(!rejected)throw new AssertionError("policy silently accepted");
        try(var m=new MaaCapture.Manager(new MaaCapture.CaptureOptions(MaaCapture.customTarget("test",8)))){
            if(!m.registerCustomUnit("test",()->MaaCapture.providerFrame("test",new byte[]{10,20,30,(byte)255},1,1,4,4,8),()->++stopped[0])||!m.connect())throw new AssertionError("connect");
            var f=m.screencap();if(f==null||f.data()[0]!=10||f.channels()!=3||!MaaCapture.text(f.source().source_key).equals("test"))throw new AssertionError("frame");
            if(f.sample().sample_id!=0||f.sample().sampled_at_ns!=0||f.sample().native_sampled_at_ns!=0||f.sample().native_clock!=0||f.sample().reserved!=0||f.sample().reserved2!=0||f.sample().protected_content_status!=0)throw new AssertionError("invented provider sampling");
            m.inactive();m.inactive();if(stopped[0]!=1)throw new AssertionError("cleanup");
        }
        var failure=new IllegalStateException("provider failed");
        try(var m=new MaaCapture.Manager(new MaaCapture.CaptureOptions(MaaCapture.customTarget("test",8)))){
            if(!m.registerCustomUnit("test",()->{throw failure;},null)||m.connect())throw new AssertionError("callback failure");
            var errors=m.lastCallbackErrors();
            if(errors.size()!=1||!errors.get(0).phase().equals("capture")||errors.get(0).error()!=failure)throw new AssertionError("callback diagnostics");
        }
        try(var m=new MaaCapture.Manager(new MaaCapture.CaptureOptions(MaaCapture.customTarget("test",8),0,new MaaCapture.CapturePolicy(0,0,0,1000000000,0,0)));var signal=m.cancellationHandle()){
                if(signal.request())throw new AssertionError("idle cancel");
                if(!m.registerCustomUnit("test",()->{if(!signal.request())throw new AssertionError("cancel request");return MaaCapture.providerFrame("test",new byte[]{1,2,3,(byte)255},1,1,4,4,8);},null)||m.connect()||m.lastError().code!=15)throw new AssertionError("cancel");
                m.close();if(signal.request())throw new AssertionError("retained cancel");
                if((MaaCapture.methodBehavior(16).flags&1)==0)throw new AssertionError("behavior");
        }
        System.out.println("Java ABI 4 OK");
    }
}
