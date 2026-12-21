"use strict";
const [key, method, modeOrCount, ...cases] = process.argv.slice(2);
const mode = ['age', 'legacy-age'].includes(modeOrCount) ? modeOrCount : 'mask';
const { Manager, customTarget, monitorTarget } = require("../../bindings/nodejs");

function reportLegacy(lib, koffi) {
    const fs = require('node:fs');
    const { createHash } = require('node:crypto');
    const { MaaWSRuntimeInfo } = require('../../bindings/nodejs/types');
    const kernel = koffi.load('kernel32.dll');
    const getModule = kernel.func('int GetModuleHandleExW(uint32, void *, _Out_ void **)');
    const getPath = kernel.func('uint32 GetModuleFileNameW(void *, void *, uint32)');
    const module = [null];
    // FROM_ADDRESS | UNCHANGED_REFCOUNT: resolve the owner of Manager's export,
    // not whichever DLL a filename lookup or a second koffi.load would return.
    if (!getModule(6, lib.symbol('MaaWSManagerCreate'), module)) {
        throw new Error('GetModuleHandleExW failed for MaaWSManagerCreate');
    }
    const buffer = Buffer.alloc(32768 * 2);
    const length = getPath(module[0], buffer, buffer.length / 2);
    if (!length || length >= buffer.length / 2) throw new Error('GetModuleFileNameW failed');
    const path = buffer.toString('utf16le', 0, length * 2);
    const info = {struct_size: koffi.sizeof(MaaWSRuntimeInfo)};
    if (!lib.func('uint8 MaaWSGetRuntimeInfo(_Inout_ MaaWSRuntimeInfo *)')(info)) {
        throw new Error('legacy runtime query failed');
    }
    console.log('LEGACY', JSON.stringify({
        path, sha256: createHash('sha256').update(fs.readFileSync(path)).digest('hex'),
        abi: lib.func('uint32 MaaWSGetAbiVersion(void)')(), runtime_abi: info.abi_version,
        features: Number(lib.func('uint64 MaaWSGetApiFeatures(void)')()), runtime_features: Number(info.features),
        methods: Number(lib.func('uint64 MaaWSManagerGetAvailableMethods(void)')()),
        commit: info.commit, version: info.version, platform: info.platform, architecture: info.architecture,
    }));
}

function withLegacyIdentity(run) {
    const { createRequire } = require('node:module');
    const koffi = createRequire(require.resolve('../../bindings/nodejs'))('koffi');
    const load = koffi.load;
    const handles = [];
    // Observe (but do not redirect) the lazy load by Manager, including when
    // its constructor throws before it returns an instance.
    koffi.load = (...args) => {
        const lib = load(...args);
        handles.push(lib);
        return lib;
    };
    try { run(); } finally { koffi.load = load; }
    if (handles.length !== 1) throw new Error(`Expected one Manager library, got ${handles.length}`);
    reportLegacy(handles[0], koffi);
}

function age(name, maxSampleAgeNs, maxNativeSampleAgeNs, flags = 0) {
    const custom = name === 'custom';
    let manager;
    try {
        manager = new Manager({target: custom ? customTarget(key) : monitorTarget(key),
            methods: custom ? 0 : Number(method), policy: {maxSampleAgeNs, maxNativeSampleAgeNs,
                dxgiCache: Boolean(flags & 2), freshOnly: Boolean(flags & 8)}});
    } catch (error) {
        console.log('AGE', name, error.name, error.message);
        return;
    }
    try {
        if (!manager.connect()) throw new Error('fixture connect failed');
        const {sample} = manager.screencap();
        console.log(`AGE ${name} ${sample.session_id} ${sample.delivered_at_ns} ${sample.sampled_at_ns} ${sample.native_sampled_at_ns}`);
    } finally {
        manager.close();
    }
}

function ageCases() {
    for (const entry of cases) {
        const [name, flags, library, native] = entry.split(':');
        age(name, BigInt(library), BigInt(native), Number(flags));
    }
    if (mode === 'age') {
        age('negative-native', 0, -1n);
        age('negative-library', -1n, 0);
        age('overflow-native', 0, 1n << 64n);
        age('overflow-library', 1n << 64n, 0);
        age('unsafe-native', 0, Number.MAX_SAFE_INTEGER + 1);
    }
}

if (mode === 'legacy-age') {
    withLegacyIdentity(ageCases);
} else if (mode === 'age') {
    ageCases();
} else {
    const manager = new Manager({target: monitorTarget(key), methods: Number(method)});
    try {
        if (!manager.connect()) throw new Error("fixture connect failed");
        const frameCount = Number(modeOrCount);
        for (let i = 0; i < frameCount; ++i) {
            const {sample} = manager.screencap();
            console.log(`MASK ${sample.session_id} ${sample.sample_id} ${sample.protected_content_status}`);
        }
    } finally {
        manager.close();
    }
}
