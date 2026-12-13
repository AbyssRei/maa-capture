'use strict';
// Public Node binding and native DLL; no visible desktop required.
const {Manager, customTarget, providerFrame} = require('../../bindings/nodejs');
const bytes = Buffer.from([10,20,30,255]);
const sample = providerFrame('audit', bytes, 1, 1, 4, 4, 8);
bytes[0] = 99;
if (sample.image.data[0] !== 10) throw new Error('input was not copied');
const short = providerFrame('audit', Buffer.from([1]), 1, 1, 4, 4, 8);
const invalid = new Manager({target:customTarget('audit')});
try {
    if (!invalid.registerCustomUnit('audit', {screencap:()=>short}) || invalid.connect()) throw new Error('short frame unexpectedly accepted');
    console.log(`node short constructor accepted; connect error=${invalid.lastError().code}`);
    if (!invalid.lastError().code) throw new Error('missing native error');
} finally { invalid.close(); }
const manager = new Manager({target:customTarget('audit')});
try {
    if (!manager.registerCustomUnit('audit', {screencap:()=>sample}) || !manager.connect()) throw new Error('connect failed');
    const frame = manager.screencap();
    if (!frame || !frame.image.data.equals(Buffer.from([10,20,30]))) throw new Error('pixel mismatch');
    const s = frame.source;
    console.log(`node unit=${s.coordinate_unit} space=${s.coordinate_space} axis=${s.axis} valid=${s.valid_fields} semantics=${s.pixel_semantics} verification=${s.verification}`);
    if (s.valid_fields !== 0 || s.pixel_semantics !== 2 || s.verification !== 1) throw new Error('metadata mismatch');
} finally { manager.close(); }
