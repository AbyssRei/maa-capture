'use strict';
// Actual Node binding/native Manager; stop callback deliberately throws once.
const assert = require('node:assert/strict');
const {Manager, customTarget, providerFrame} = require('../../bindings/nodejs');
let dirty = true, stops = 0;
const manager = new Manager({target:customTarget('audit')});
try {
    const registered = manager.registerCustomUnit('audit', {
        screencap:()=>providerFrame('audit', Buffer.from([10,20,30,255]), 1, 1, 4, 4, 8),
        inactive:()=>{if (++stops === 1) throw new Error('injected stop failure'); dirty=false;},
    });
    assert(registered && manager.connect());
    assert.equal(manager.inactive(), undefined);
    const error = manager.lastError();
    assert.equal(error.code, 0); assert.equal(stops, 1); assert(dirty);
    manager.inactive(); assert.equal(stops, 1);
    assert(manager.connect()); assert(manager.screencap()); assert(dirty);
    console.log(`node: inactive_throws error=${error.code} stop_calls=${stops} reconnect=1 dirty=1`);
} finally {manager.close();}
assert.equal(stops, 2); assert.equal(dirty, false);
