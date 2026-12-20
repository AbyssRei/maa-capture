using System;
using System.Runtime.InteropServices;
using MaaCapture;
class TestProgram {
    static void CallbackTests() {
        var capture=new Exception("capture sentinel");var inactive=new Exception("inactive sentinel");
        using(var m=new Manager(new CaptureOptions(CaptureTarget.Custom("test")))) {
            if(!m.RegisterCustomUnit("test",()=>throw capture,()=>throw inactive)||m.Connect()||m.LastError().code!=13)throw new Exception("native failure changed");
            var reports=m.LastCallbackErrors();
            if(reports.Count!=2)throw new Exception("capture and inactive failures missing");
            for(int i=0;i<2;i++)if(reports[i].Phase!=(i==0?"capture":"inactive")||!ReferenceEquals(reports[i].Error,i==0?capture:inactive))throw new Exception("callback identity or phase");
            if(m.Screencap()!=null||m.LastCallbackErrors().Count!=0||reports.Count!=2)throw new Exception("reset or snapshot failed");
            m.Inactive();if(m.LastCallbackErrors().Count!=0)throw new Exception("inactive reset failed");
        }
        var closeError=new Exception("close sentinel");var source=Abi.New<MaaWSFrameInfo>();source.target_type=5;source.scope=8;source.source_key=Abi.Text("test",512);
        var manager=new Manager(new CaptureOptions(CaptureTarget.Custom("test")));int stopped=0;
        Func<CaptureFrame?> provider=()=>new CaptureFrame(new byte[]{10,20,30,255},1,1,4,4,source);
        var weak=new WeakReference(provider);
        if(manager.RegisterCustomUnit("wrong",provider)||!manager.RegisterCustomUnit("test",provider,()=>{stopped++;throw closeError;})||manager.RegisterCustomUnit("test",provider))throw new Exception("registration");
        provider=null!;GC.Collect();GC.WaitForPendingFinalizers();GC.Collect();
        if(!weak.IsAlive||!manager.Connect())throw new Exception("callback retention");
        var frame=manager.Screencap();if(frame==null||frame.Data[0]!=10)throw new Exception("copied pixels");
        manager.Dispose();var closeReports=manager.LastCallbackErrors();manager.Dispose();
        if(stopped!=1||closeReports.Count!=1||closeReports[0].Phase!="inactive"||!ReferenceEquals(closeReports[0].Error,closeError)||manager.LastCallbackErrors().Count!=1||frame.Data[0]!=10)throw new Exception("close diagnostics");
    }
    static int Main(string[] args) {
        if (args.Length == 1 && args[0] == "--reject-abi3") {
            try {
                using var manager = new Manager(new CaptureOptions(CaptureTarget.Custom("test")));
                throw new Exception("ABI 3 library accepted");
            } catch (InvalidOperationException e) when (e.Message == "maa-capture binding requires ABI 4") {
                Console.WriteLine("C# ABI 3 library rejected");
                return 0;
            }
        }
        if(Marshal.SizeOf<MaaWSCapturePolicy>()!=48 || Marshal.SizeOf<MaaWSCaptureOptions>()!=880 || Marshal.OffsetOf<MaaWSCaptureOptions>("policy").ToInt32()!=832 || Marshal.SizeOf<MaaWSFrameSampleInfo>()!=64 || Marshal.OffsetOf<MaaWSFrameSampleInfo>("protected_content_status").ToInt32()!=56 || Marshal.OffsetOf<MaaWSFrameSampleInfo>("reserved2").ToInt32()!=60)throw new Exception("ABI 4 layout");
        var sample=Abi.New<MaaWSFrameSampleInfo>();
        sample.protected_content_status=1;if(sample.ProtectionStatus()!=ProtectedContentStatus.NotReportedMasked)throw new Exception("protection status");
        sample.protected_content_status=2;if(sample.ProtectionStatus()!=ProtectedContentStatus.Masked)throw new Exception("protection status");
        sample.protected_content_status=99;if(sample.ProtectionStatus()!=ProtectedContentStatus.Unknown)throw new Exception("unknown protection status");
        if(args.Length>0 && args[0]=="--layout-only"){Console.WriteLine("C# ABI 4 layout OK");return 0;}
        CallbackTests();
        int stopped=0;
        bool rejected=false;try{using var invalid=new Manager(new CaptureOptions(CaptureTarget.Custom("test"),Policy:new CapturePolicy(CapturePolicyFlags.FramePoolCache)));}catch(NotSupportedException){rejected=true;}catch(InvalidOperationException){rejected=true;}
        if(!rejected)return 4;
        try {
            using var invalid=new Manager(new CaptureOptions(CaptureTarget.Custom("test"),Policy:new CapturePolicy(CapturePolicyFlags.PipeWireCache)));
            throw new Exception("Unadvertised PipeWire cache accepted");
        } catch(NotSupportedException e) when(e.Message.Contains("PipeWire")) {}
        using var m=new Manager(new CaptureOptions(CaptureTarget.Custom("test")));
        var source=Abi.New<MaaWSFrameInfo>();source.target_type=5;source.scope=8;source.source_key=Abi.Text("test",512);
        if(!m.RegisterCustomUnit("test",()=>new CaptureFrame(new byte[]{10,20,30,255},1,1,4,4,source),()=>++stopped)||!m.Connect())return 1;
        var f=m.Screencap();if(f==null||f.Data[0]!=10||f.Channels!=3||Abi.Text(f.Source.source_key)!="test")return 2;
        if(f.Sample.sample_id!=0||f.Sample.sampled_at_ns!=0||f.Sample.native_sampled_at_ns!=0||f.Sample.native_clock!=0||f.Sample.reserved!=0||f.Sample.reserved2!=0||f.Sample.protected_content_status!=0)return 5;
        m.Inactive();m.Inactive();if(stopped!=1)return 3;
        m.Dispose();m.Dispose();
        using(var advanced=new Manager(new CaptureOptions(CaptureTarget.Custom("test"),Policy:new CapturePolicy(ConnectTimeoutNs:1000000000))))
        using(var signal=advanced.CancellationHandle()){
                if(signal.Request())return 6;
                if(!advanced.RegisterCustomUnit("test",()=>{if(!signal.Request())throw new Exception("request");return new CaptureFrame(new byte[]{1,2,3,255},1,1,4,4,source);})||advanced.Connect()||advanced.LastError().code!=15)return 7;
                advanced.Dispose();if(signal.Request())return 8;
                if((Manager.MethodBehavior(16).flags&1)==0)return 9;
        }
        Console.WriteLine("C# ABI 4 OK");return 0;
    }
}
