'use strict';
const assert = require('assert');
const crypto = require('crypto');
const fs = require('fs');
const os = require('os');
const path = require('path');
const vm = require('vm');
const zlib = require('zlib');
const { Worker } = require('worker_threads');

assert.match(process.version, /^v18\./);
assert.strictEqual(crypto.createHash('sha256').update('abc').digest('hex'),
  'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');
assert.strictEqual(zlib.gunzipSync(zlib.gzipSync('nodejs-mobile')).toString(), 'nodejs-mobile');
assert.strictEqual(vm.runInNewContext('6 * 7'), 42);
const file = path.join(os.tmpdir(), `smoke-${process.pid}.txt`);
fs.writeFileSync(file, 'ok');
assert.strictEqual(fs.readFileSync(file, 'utf8'), 'ok');
fs.unlinkSync(file);
require('http2');
require('https');

const bridge = process._linkedBinding('smoke_bridge');
const worker = new Worker('require("worker_threads").parentPort.postMessage(6 * 7)', { eval: true });
worker.once('message', (value) => {
  assert.strictEqual(value, 42);
  let pings = 0;
  bridge.registerListener((message) => {
    pings += 1;
    assert.strictEqual(message, `ping${pings}`);
    bridge.send(`pong${pings}`);
    if (pings === 3) {
      const timing = performance.nodeTiming;
      const rss = process.memoryUsage().rss / 1048576;
      console.log(`smoke: ok ${process.version} bootstrap_ms ${timing.bootstrapComplete.toFixed(1)} rss_mb ${rss.toFixed(1)}`);
    }
  });
});
