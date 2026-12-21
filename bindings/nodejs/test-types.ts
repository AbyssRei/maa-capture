import {CaptureOptions,CapturePolicy,Manager,customTarget,monitorTarget,providerFrame,CaptureFrame} from './index';
const options: CaptureOptions = {target:customTarget('test'),methods:0n};
const manager = new Manager(options);
// @ts-expect-error Cache flags belong to policy only.
new Manager({target:customTarget('test'),framepoolCache:true});
manager.registerCustomUnit('test',{screencap:():CaptureFrame => providerFrame('test',Buffer.from([1,2,3]),1,1,3)});
const frame:CaptureFrame|null=manager.screencap();
if(frame)console.log(frame.image.width,frame.source.source_key);
manager.close();
for(const failure of manager.lastCallbackErrors())console.log(failure.phase,failure.error);
const policy:CapturePolicy={connectTimeoutNs:1000000000n,maxSampleAgeNs:101,maxNativeSampleAgeNs:9007199254740993n,
    freshOnly:true,dxgiCache:true,pipewireCache:false,diagnostics:true};
const advanced=new Manager({target:monitorTarget('monitor'),policy});
// @ts-expect-error Native age requires a number or bigint, not a string.
new Manager({target:monitorTarget('monitor'),policy:{maxNativeSampleAgeNs:'1'}});
if(frame?.sample){const status:0|1|2=frame.sample.protected_content_status;console.log(status);}
const cancellation=advanced.cancellationHandle();cancellation.request();advanced.close();cancellation.close();
