import {CaptureOptions,Manager,customTarget,providerFrame,CaptureFrame} from './index';
const options: CaptureOptions = {target:customTarget('test'),methods:0n};
const manager = new Manager(options);
// @ts-expect-error Cache flags belong to policy only.
new Manager({target:customTarget('test'),framepoolCache:true});
manager.registerCustomUnit('test',{screencap:():CaptureFrame => providerFrame('test',Buffer.from([1,2,3]),1,1,3)});
const frame:CaptureFrame|null=manager.screencap();
if(frame)console.log(frame.image.width,frame.source.source_key);
manager.close();
for(const failure of manager.lastCallbackErrors())console.log(failure.phase,failure.error);
const advanced=new Manager({target:customTarget('test'),policy:{connectTimeoutNs:1000000000n,maxNativeSampleAgeNs:0n,pipewireCache:false,diagnostics:true}});
if(frame?.sample){const status:0|1|2=frame.sample.protected_content_status;console.log(status);}
const cancellation=advanced.cancellationHandle();cancellation.request();advanced.close();cancellation.close();
