'use strict';
// Capture the --serve fixture through the public Node.js binding.
const {Manager, windowTarget} = require('../../bindings/nodejs');
const [hwnd, pid] = process.argv.slice(2).map(BigInt);
const manager = new Manager({target:windowTarget(hwnd,pid), methods:8n});
let first, frame;
try {
    if (!manager.connect()) throw new Error(JSON.stringify(manager.lastError()));
    first = manager.screencap(); frame = manager.screencap();
    if (!first || !frame) throw new Error(JSON.stringify(manager.lastError()));
} finally { manager.close(); }
const expected = Buffer.alloc(24000).fill(Buffer.from([0, 0, 255]));
for (const [label, captured, flags] of [['first', first, 5], ['new', frame, 1]]) {
    const {image, sample, source} = captured;
    console.log(`node ${label}: step=${image.step} bytes=${image.data.length} flags=${sample.flags}`);
    if (image.width !== 100 || image.height !== 80 || image.channels !== 3 || Number(image.step) !== 300 ||
        sample.flags !== flags || BigInt(source.native_id) !== hwnd || BigInt(source.process_id) !== pid || !image.data.equals(expected))
        throw new Error(`${label}: unexpected layout, source, flags or fixture pixels`);
}
if (BigInt(first.sample.session_id) === 0n || BigInt(frame.sample.session_id) !== BigInt(first.sample.session_id) ||
    BigInt(frame.sample.sample_id) <= BigInt(first.sample.sample_id)) throw new Error('unexpected sample sequence');
