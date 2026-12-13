'use strict';
// Actual Node binding and native DLL. No real desktop source is used.
const {Manager, customTarget, providerFrame} = require('../../bindings/nodejs');

function trial(target, registered, expectedRegistered, expectedReturned) {
    const manager = new Manager({target: customTarget(target)});
    try {
        const sample = providerFrame(registered, Buffer.from([10, 20, 30, 255]), 1, 1);
        const ok = manager.registerCustomUnit(registered, {screencap: () => sample});
        if (ok !== expectedRegistered) throw new Error('unexpected registration outcome');
        let returned = null;
        if (ok) {
            if (!manager.connect()) throw new Error('connect failed');
            const frame = manager.screencap();
            if (!frame) throw new Error('frame missing');
            returned = frame.source.source_key;
            if (returned !== expectedReturned) throw new Error('unexpected source key');
        }
        console.log(JSON.stringify({target, registered, ok, returned, error: manager.lastError().code}));
    } finally { manager.close(); }
}
trial('\ud800', '\ufffd', true, '\ufffd');
trial('alpha', 'beta', false, null);
trial('\ud83d\ude00', '\ud83d\ude00', true, '\ud83d\ude00');
{
    const manager = new Manager({target: customTarget('audit')});
    try {
        let rejected = false;
        try { manager.registerCustomUnit('audit\0suffix', {screencap: () => null}); }
        catch (e) { rejected = e instanceof RangeError; }
        if (!rejected) throw new Error('embedded NUL unexpectedly accepted');
        console.log('embedded_nul=RangeError');
    } finally { manager.close(); }
}
