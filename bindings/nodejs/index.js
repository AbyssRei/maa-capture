'use strict';
const path = require('path');
const koffi = require('koffi');
const T = require('./types');
const CaptureCb = koffi.proto('uint8 MwsCapture(void *, void *, void *)');
const VoidCb = koffi.proto('void MwsVoid(void *)');
const Callbacks = koffi.struct('MwsCallbacks', {struct_size:'uint32',reserved:'uint32',connect:'void *',
    screencap:koffi.pointer(CaptureCb),release_frame:koffi.pointer(VoidCb),inactive:koffi.pointer(VoidCb)});
let api;
function load() {
    if (api) return api;
    if (process.platform !== 'win32' || process.arch !== 'x64') throw new Error('Node.js binding supports Windows x64');
    const requested = process.env.MAA_WS_LIB || path.resolve(__dirname,'../../build/Release/maa-capture.dll');
    const lib = koffi.load(requested);
    try {
        const abi = lib.func('uint32 MaaWSGetAbiVersion(void)')();
        if (abi !== 2) throw new Error('Expected ABI 2, got '+abi);
        api = {
            features:lib.func('uint64 MaaWSGetApiFeatures(void)')(),
            create:lib.func('void *MaaWSManagerCreate(MaaWSCaptureOptions *, _Inout_ MaaWSError *)'),
            destroy:lib.func('void MaaWSManagerDestroy(void *)'),
            connect:lib.func('uint8 MaaWSManagerConnect(void *)'),
            capture:lib.func('uint8 MaaWSManagerScreencap(void *, _Out_ void **)'),
            image:lib.func('uint8 MaaWSFrameGetImage(void *, _Inout_ MaaWSImageView *)'),
            info:lib.func('uint8 MaaWSFrameGetInfo(void *, _Inout_ MaaWSFrameInfo *)'),
            free:lib.func('void MaaWSFrameDestroy(void *)'),
            error:lib.func('uint8 MaaWSManagerGetLastError(void *, _Inout_ MaaWSError *)'),
            inactive:lib.func('void MaaWSManagerInactive(void *)'),
            register:lib.func('uint8 MaaWSManagerRegisterCustomUnit(void *, const char *, uint32, uint32, MwsCallbacks *, void *)'),
        };
        if(BigInt(api.features)&8n)api.sample=lib.func('uint8 MaaWSFrameGetSampleInfo(void *, _Inout_ MaaWSFrameSampleInfo *)');
        if(BigInt(api.features)&16n)api.createPolicy=lib.func('void *MaaWSManagerCreateWithPolicy(MaaWSCaptureOptions *, MaaWSCapturePolicy *, _Inout_ MaaWSError *)');
        if(BigInt(api.features)&32n)api.createAdvanced=lib.func('void *MaaWSManagerCreateAdvanced(MaaWSCaptureOptions *, MaaWSAdvancedCapturePolicy *, _Inout_ MaaWSError *)');
        if(BigInt(api.features)&64n)api.behavior=lib.func('uint8 MaaWSGetMethodBehavior(uint64, _Inout_ MaaWSMethodBehavior *, _Inout_ MaaWSError *)');
        if(BigInt(api.features)&128n){
            api.cancelHandle=lib.func('void *MaaWSManagerGetCancellationHandle(void *)');
            api.cancel=lib.func('uint8 MaaWSCancelRequest(void *)');api.cancelFree=lib.func('void MaaWSCancelHandleDestroy(void *)');
        }
    } catch (e) {api=null;throw new Error('maa-capture package='+require('./package.json').version+' native=unknown path='+requested+': '+e.message);}
    return api;
}
function init(type) {const value=koffi.decode(Buffer.alloc(koffi.sizeof(type)),type);value.struct_size=koffi.sizeof(type);return value;}
function writeCallbackError(out,error) {
    // Keep the original thrown value in the Manager report; the C error has
    // a bounded UTF-8 message and cannot represent arbitrary JavaScript values.
    try {
        let message=Buffer.from(String(error?.message??error).replaceAll('\0','\\0'));
        if(message.length>255){let end=255;while((message[end]&0xc0)===0x80)--end;message=message.subarray(0,end);}
        const value=init(T.MaaWSError);Object.assign(value,{code:13,stage:5,message:message.toString()||'Provider capture callback threw'});
        koffi.encode(out,T.MaaWSError,value);
    }catch{} // The DLL supplies CAPTURE_FAILED if no valid error was written.
}
function key(value,capacity=512) {if(typeof value!=='string'||value.includes('\0')||Buffer.byteLength(value)>=capacity)throw new RangeError('Invalid UTF-8 key');return value;}
function uint(value,bits=64) {if(typeof value==='number'&&!Number.isSafeInteger(value))throw new RangeError('Unsafe integer; use bigint');if(typeof value!=='number'&&typeof value!=='bigint')throw new TypeError('Expected integer');const b=BigInt(value);if(b<0n||b>=(1n<<BigInt(bits)))throw new RangeError('Integer out of range');return b;}
function monitorTarget(value) {return Object.freeze({type:1,source_key:key(value)});}
function windowTarget(id,processId=0n) {return Object.freeze({type:2,platform:1,window_id:uint(id),process_id:uint(processId)});}
function customTarget(value,scope=8) {uint(scope,32);return Object.freeze({type:5,scope,source_key:key(value)});}
function providerFrame(sourceKey,data,width,height,channels=4,step=width*channels,scope=8) {
    uint(width,32);uint(height,32);uint(channels,32);uint(step);
    const source=init(T.MaaWSFrameInfo);Object.assign(source,{target_type:5,scope,source_key:key(sourceKey)});
    return {image:{width,height,channels,step,data:Buffer.from(data)},source};
}
class Manager {
    #callbackFailures=[];
    #retired=[];
    constructor({target,methods=0n,framepoolCache=false,policy=null}) {
        if(!target||![1,2,5].includes(target.type))throw new TypeError('Explicit target is required');
        const allowed=target.type===1?['type','source_key']:target.type===2?['type','platform','window_id','process_id']:['type','scope','source_key'];
        if(Object.keys(target).some(k=>!allowed.includes(k)))throw new TypeError('Conflicting or unknown target fields');
        if(target.type===2&&target.platform!==1)throw new TypeError('Window platform must be Windows');
        const normalized=target.type===1?monitorTarget(target.source_key):target.type===2?windowTarget(target.window_id,target.process_id??0n):customTarget(target.source_key,target.scope??8);
        this.api=load();this.callbacks=[];this.target=normalized;
        const o=init(T.MaaWSCaptureOptions);o.target=Object.assign(init(T.MaaWSCaptureTarget),normalized);o.methods=uint(methods);
        if(typeof framepoolCache!=='boolean')throw new TypeError('framepoolCache must be boolean');
        const e=init(T.MaaWSError);
        if(policy!==null){
            if(!this.api.createAdvanced)throw new Error('Native library does not support advanced capture policies');
            const native=init(T.MaaWSAdvancedCapturePolicy);native.flags=framepoolCache?1n:0n;
            const flags={framepoolCache:1n,dxgiCache:2n,strictBackground:4n,freshOnly:8n,diagnostics:16n};
            const durations={maxSampleAgeNs:'max_sample_age_ns',connectTimeoutNs:'connect_timeout_ns',captureTimeoutNs:'capture_timeout_ns',firstFrameTimeoutNs:'first_frame_timeout_ns'};
            if(typeof policy!=='object'||Array.isArray(policy)||Object.keys(policy).some(k=>!Object.hasOwn(flags,k)&&!Object.hasOwn(durations,k)))throw new TypeError('Unknown capture policy field');
            for(const [name,bit] of Object.entries(flags)){const value=policy[name]??false;if(typeof value!=='boolean')throw new TypeError(name+' must be boolean');if(value)native.flags=BigInt(native.flags)|bit;}
            for(const [name,field] of Object.entries(durations))native[field]=uint(policy[name]??0n);
            this.handle=this.api.createAdvanced(o,native,e);
        }else if(framepoolCache){
            if(!this.api.createPolicy)throw new Error('Native library does not support FramePool caching');
            const policy=init(T.MaaWSCapturePolicy);policy.flags=1n;this.handle=this.api.createPolicy(o,policy,e);
        }else this.handle=this.api.create(o,e);
        if(!this.handle)throw new Error(e.message);
    }
    require(){if(!this.handle)throw new Error('Manager is closed');return this.handle;}
    connect(){const h=this.require();this.#callbackFailures.length=0;return !!this.api.connect(h);}
    cancellationHandle(){if(!this.api.cancelHandle)throw new Error('Native library does not support cancellation');const h=this.api.cancelHandle(this.require());if(!h)throw new Error('Cancellation handle creation failed');return new Cancellation(this.api,h);}
    lastError(){const e=init(T.MaaWSError);this.api.error(this.require(),e);return Object.freeze(e);}
    lastCallbackErrors(){return Object.freeze(this.#callbackFailures.slice());}
    #record(phase,error){this.#callbackFailures.push(Object.freeze({phase,error}));}
    #unregister(pointers) {
        const failures=[];
        for(const p of pointers){
            try{koffi.unregister(p);}
            catch(error){this.#retired.push(p);failures.push(error);}
        }
        return failures;
    }
    registerCustomUnit(sourceKey,{screencap,inactive}) {
        const handle=this.require(),source=key(sourceKey);
        let pixels=null;
        const release=()=>{if(pixels){koffi.free(pixels);pixels=null;}};
        const pointers=[];
        const register=(fn,type)=>{const p=koffi.register(fn,koffi.pointer(type));pointers.push(p);return p;};
        let ok=false,threw=false;
        this.callbacks.push(pointers);
        try {
            const cb={struct_size:koffi.sizeof(Callbacks),reserved:0,connect:null,
                screencap:register((_ctx,out,errorOut)=>{
                    try {
                        // Retry a previous failed release before replacing its pointer.
                        release();
                        const f=screencap();if(!f)return 0;const i=f.image;
                        pixels=koffi.alloc('uint8',i.data.length);koffi.encode(pixels,koffi.array('uint8',i.data.length),i.data);
                        const input=init(T.MaaWSFrameInput);
                        input.image=Object.assign(init(T.MaaWSImageView),{width:Number(uint(i.width,32)),height:Number(uint(i.height,32)),channels:Number(uint(i.channels,32)),step:uint(i.step),data_size:BigInt(i.data.length),data:pixels});
                        input.info=Object.assign(init(T.MaaWSFrameInfo),f.source);
                        koffi.encode(out,T.MaaWSFrameInput,input);return 1;
                    }catch(error){this.#record('capture',error);writeCallbackError(errorOut,error);return 0;}
                },CaptureCb),
                release_frame:register(()=>{try{release();}catch(error){this.#record('release',error);}},VoidCb),
                inactive:register(()=>{
                    try{release();}catch(error){this.#record('release',error);}
                    try{if(inactive)inactive();}catch(error){this.#record('inactive',error);}
                },VoidCb)};
            ok=!!this.api.register(handle,source,this.target.scope,0,cb,null);
            return ok;
        }catch(error){threw=true;throw error;}
        finally {
            if(!ok){
                this.callbacks.pop();
                const failures=this.#unregister(pointers);
                for(const error of failures)this.#record('unregister',error);
                if(!threw&&failures.length)throw failures[0];
            }
        }
    }
    screencap(){
        const h=this.require();this.#callbackFailures.length=0;
        const out=[null];if(!this.api.capture(h,out))return null;
        try {
            const image=init(T.MaaWSImageView),source=init(T.MaaWSFrameInfo);
            if(!this.api.image(out[0],image)||!this.api.info(out[0],source))throw new Error('Invalid frame');
            const data=Buffer.from(koffi.decode(image.data,'uint8',Number(image.data_size)));
            const sample=init(T.MaaWSFrameSampleInfo);
            if(this.api.sample&&!this.api.sample(out[0],sample))throw new Error('Invalid sample metadata');
            return Object.freeze({image:Object.freeze({width:image.width,height:image.height,channels:image.channels,step:image.step,data}),source:Object.freeze(source),sample:Object.freeze(sample)});
        }finally{this.api.free(out[0]);}
    }
    inactive(){const h=this.require();this.#callbackFailures.length=0;this.api.inactive(h);}
    close(){
        if(this.handle){
            this.#callbackFailures.length=0;
            this.api.destroy(this.handle);this.handle=null;
        }
        const pointers=this.#retired.concat(...this.callbacks);
        this.#retired=[];this.callbacks=[];
        const failures=this.#unregister(pointers);
        for(const error of failures)this.#record('unregister',error);
        if(failures.length)throw failures[0];
    }
}
class Cancellation {
    constructor(api,handle){this.api=api;this.handle=handle;}
    request(){if(!this.handle)throw new Error('Cancellation handle is closed');return !!this.api.cancel(this.handle);}
    close(){if(this.handle){this.api.cancelFree(this.handle);this.handle=null;}}
}
function methodBehavior(method){const api=load();if(!api.behavior)throw new Error('Native library does not support method behavior queries');const out=init(T.MaaWSMethodBehavior),error=init(T.MaaWSError);if(!api.behavior(uint(method),out,error))throw new Error(error.message);return Object.freeze(out);}
module.exports={Manager,Cancellation,methodBehavior,monitorTarget,windowTarget,customTarget,providerFrame};
