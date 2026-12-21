'use strict';
const assert=require('node:assert/strict');
const {test}=require('node:test');
const koffi=require('koffi');
const {Manager,customTarget,providerFrame}=require('./index');
assert.throws(()=>new Manager({target:{type:2,platform:1,window_id:1e30}}),RangeError);
assert.throws(()=>new Manager({target:{type:5,source_key:'test',window_id:1}}),TypeError);
let stopped=0;
const manager=new Manager({target:customTarget('test')});
assert.throws(()=>new Manager({target:customTarget('test'),framepoolCache:true}),TypeError);
assert.throws(()=>new Manager({target:customTarget('test'),policy:{framepoolCache:true}}));
try{
    assert(manager.registerCustomUnit('test',{screencap:()=>providerFrame('test',Buffer.from([10,20,30,255]),1,1),inactive:()=>++stopped}));
    assert(manager.connect());
    const first=manager.screencap();assert.deepEqual(first.image.data,Buffer.from([10,20,30]));assert.equal(first.source.source_key,'test');
    assert.equal(Number(first.sample.sample_id),0);assert.equal(Number(first.sample.sampled_at_ns),0);assert.equal(Number(first.sample.native_sampled_at_ns),0);assert.equal(first.sample.native_clock,0);assert.equal(first.sample.reserved,0);
    assert.equal(first.sample.protected_content_status,0);assert.equal(first.sample.reserved2,0);
    manager.inactive();manager.inactive();assert.equal(stopped,1);
}finally{manager.close();manager.close();}

function registrationRollback(failAt, rejectKey=false, failCleanup=false) {
    const m=new Manager({target:customTarget('test')});
    const register=koffi.register, unregister=koffi.unregister;
    const registered=[], freed=new Set();
    const injection=new Error('registration interrupted');
    const cleanup=new Error('unregistration interrupted');
    let calls=0;
    koffi.register=(...args)=>{
        if(++calls===failAt)throw injection;
        const handle=register(...args);registered.push(handle);return handle;
    };
    let blocked=false;
    koffi.unregister=handle=>{
        if(failCleanup&&!blocked){blocked=true;throw cleanup;}
        unregister(handle);freed.add(handle);
    };
    try {
        const add=()=>m.registerCustomUnit(rejectKey?'wrong':'test',{screencap:()=>null});
        if(failAt)assert.throws(add,e=>e===injection);
        else if(failCleanup)assert.throws(add,e=>e===cleanup);
        else assert.equal(add(),!rejectKey);
        if(rejectKey)assert.equal(m.lastError().code,7);
        if(failAt||rejectKey)assert.equal(freed.size,registered.length-Number(failCleanup));
        else assert.equal(freed.size,0);
        m.close();m.close();
        assert.deepEqual(freed,new Set(registered));
    }finally {
        try{m.close();}catch{}
        koffi.register=register;koffi.unregister=unregister;
        for(const p of registered)if(!freed.has(p))unregister(p);
    }
}
for(const failAt of [1,2,3])test('roll back Koffi registration failure '+failAt,()=>registrationRollback(failAt));
test('roll back native rejection',()=>registrationRollback(0,true));
test('close unregisters retained callbacks once',()=>registrationRollback(0,false));
test('retry cleanup after native rejection',()=>registrationRollback(0,true,true));
test('retry cleanup without replacing the original error',()=>registrationRollback(3,false,true));

test('keep callback errors and copied frames after native cleanup',()=>{
    const m=new Manager({target:customTarget('test')});
    const fault=new Error('capture 雪');const stop=Symbol('stop');
    let fail=false;
    const frame=()=>providerFrame('test',Buffer.from([10,20,30,255]),1,1);
    try {
        assert(m.registerCustomUnit('test',{screencap:()=>{if(fail)throw fault;return frame();},inactive:()=>{throw stop;}}));
        assert.equal(m.registerCustomUnit('test',{screencap:()=>null}),false);
        assert.equal(m.lastError().code,7);
        fail=true;assert.equal(m.connect(),false);
        assert.equal(m.lastError().code,13);
        assert.equal(m.lastError().message,'capture 雪');
        assert.deepEqual(m.lastCallbackErrors().map(e=>e.phase),['capture','inactive']);
        assert.equal(m.lastCallbackErrors()[0].error,fault);
        assert.equal(m.lastCallbackErrors()[1].error,stop);
        fail=false;assert(m.connect());
        assert.deepEqual(m.lastCallbackErrors(),[]);
        const first=m.screencap();assert.deepEqual(first.image.data,Buffer.from([10,20,30]));
        m.inactive();assert.equal(m.lastCallbackErrors()[0].error,stop);
        assert(m.connect());
        m.close();m.close();
        assert.equal(m.lastCallbackErrors()[0].error,stop);
        assert.deepEqual(first.image.data,Buffer.from([10,20,30]));
    }finally{m.close();}
});
test('report a failed pixel release and retry during inactive',()=>{
    const m=new Manager({target:customTarget('test')});
    const free=koffi.free;
    const failure=new Error('pixel release interrupted');
    let attempts=0;
    koffi.free=ptr=>{if(++attempts===1)throw failure;free(ptr);};
    try {
        assert(m.registerCustomUnit('test',{screencap:()=>providerFrame('test',Buffer.from([10,20,30,255]),1,1)}));
        assert(m.connect());
        assert.equal(attempts,1);
        assert.deepEqual(m.lastCallbackErrors(),[{phase:'release',error:failure}]);
        assert.equal(m.lastCallbackErrors()[0].error,failure);
        m.inactive();
        assert.equal(attempts,2);
        assert.deepEqual(m.lastCallbackErrors(),[]);
    }finally{try{m.close();}finally{koffi.free=free;}}
});
console.log('Node.js ABI 4 OK');
// On the Windows SDK this reaches native creation: a custom provider cannot certify native age.
assert.throws(()=>new Manager({target:customTarget('test'),policy:{maxNativeSampleAgeNs:1n}}),
    /Native sample age requires a trusted Windows capture method/);
assert.throws(()=>new Manager({target:customTarget('test'),policy:{pipewireCache:true}}),/temporarily unavailable/);
assert.throws(()=>new Manager({target:customTarget('test'),policy:{maxSampleAgeNs:Number.MAX_SAFE_INTEGER+1}}),/Unsafe integer/);
const old=process.env.MAA_WS_ABI3_LIB;
if(old){
    const result=require('node:child_process').spawnSync(process.execPath,['-e',"const {Manager,customTarget}=require('./index'); new Manager({target:customTarget('test')})"],{cwd:__dirname,env:{...process.env,MAA_WS_LIB:old},encoding:'utf8'});
    assert.notEqual(result.status,0);assert.match(result.stderr,/Expected ABI 4, got 3/);
}
const advanced=new Manager({target:customTarget('test'),policy:{connectTimeoutNs:1000000000n}});
{
    const signal=advanced.cancellationHandle();
    try{
        assert(!signal.request());
        assert(advanced.registerCustomUnit('test',{screencap:()=>{assert(signal.request());return providerFrame('test',Buffer.from([1,2,3,255]),1,1);}}));
        assert(!advanced.connect());assert.equal(advanced.lastError().code,15);
        advanced.close();assert(!signal.request());
        assert(BigInt(require('./index').methodBehavior(16).flags)&1n);
    }finally{advanced.close();signal.close();}
}
