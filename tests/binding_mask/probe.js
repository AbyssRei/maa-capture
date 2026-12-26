"use strict";
const [key, method, modeOrCount, ...cases] = process.argv.slice(2);
const mode = modeOrCount === 'age' ? 'age' : 'mask';
const { Manager, customTarget, monitorTarget } = require("../../bindings/nodejs");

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
    age('negative-native', 0, -1n);
    age('negative-library', -1n, 0);
    age('overflow-native', 0, 1n << 64n);
    age('overflow-library', 1n << 64n, 0);
    age('unsafe-native', 0, Number.MAX_SAFE_INTEGER + 1);
}

if (mode === 'age') {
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
