"use strict";
const { Manager, monitorTarget } = require("../../bindings/nodejs");
const [key, method, count] = process.argv.slice(2);
const manager = new Manager({target: monitorTarget(key), methods: Number(method)});
try {
    if (!manager.connect()) throw new Error("fixture connect failed");
    for (let i = 0; i < Number(count); ++i) {
        const {sample} = manager.screencap();
        console.log(`MASK ${sample.session_id} ${sample.sample_id} ${sample.protected_content_status}`);
    }
} finally {
    manager.close();
}
