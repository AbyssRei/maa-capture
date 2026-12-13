'use strict';
// Real Koffi callbacks and the real native Manager. Only the selected Koffi
// registration call is made to throw; retained handles are explicitly cleaned
// by this probe after observing the binding's own behavior.
const assert = require('node:assert/strict');
const koffi = require('koffi');
const {Manager, customTarget} = require('../../bindings/nodejs');

const realRegister = koffi.register;
const realUnregister = koffi.unregister;

function run(failAt, wrongKey) {
    const manager = new Manager({target: customTarget('audit')});
    const nativeRegister = manager.api.register;
    let nativeCalls = 0;
    let attempts = 0;
    const created = [];
    const removed = new Set();
    manager.api.register = (...args) => { ++nativeCalls; return nativeRegister(...args); };
    koffi.register = (...args) => {
        if (++attempts === failAt) throw new Error('injected Koffi registration failure');
        const handle = realRegister(...args);
        created.push(handle);
        return handle;
    };
    koffi.unregister = handle => { removed.add(handle); return realUnregister(handle); };
    try {
        let result, thrown = false;
        try {
            result = manager.registerCustomUnit(wrongKey ? 'different' : 'audit', {screencap: () => null});
        } catch (e) {
            assert.match(e.message, /injected Koffi registration failure/);
            thrown = true;
        }
        manager.close();
        if (failAt) {
            assert.equal(thrown, true);
            assert.equal(nativeCalls, 0);
            assert.equal(created.length, failAt - 1);
            assert.equal(removed.size, 0);
        } else {
            assert.equal(thrown, false);
            assert.equal(result, !wrongKey);
            assert.equal(nativeCalls, 1);
            assert.equal(created.length, 3);
            assert.equal(removed.size, 3);
        }
        console.log(`failAt=${failAt} wrongKey=${wrongKey} created=${created.length} binding_unregistered=${removed.size} native_calls=${nativeCalls}`);
    } finally {
        manager.api.register = nativeRegister;
        koffi.register = realRegister;
        koffi.unregister = realUnregister;
        manager.close();
        for (const handle of created) if (!removed.has(handle)) realUnregister(handle);
    }
}
run(2, false);
run(3, false);
run(0, true);
run(0, false);
