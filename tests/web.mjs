import {readFileSync} from 'node:fs';
import {buildReports, upload, sha256Hex} from '../web/flasher-core.js';
import assert from 'node:assert/strict';

const image = new Uint8Array(readFileSync('out/flow84.bin'));
assert.ok(readFileSync('web/install.js', 'utf8').includes(await sha256Hex(image)));
const reports = buildReports(image);
assert.equal(reports.length, 2006);
assert.equal(await sha256Hex(Buffer.concat(reports)), 'b0ac863e8dd5299fdeded4da5eb55602c6d2a062867d0ab0388adf07a728a78d');
const state = n => Uint8Array.from([6, 0x5b, 0xb5, n, 1, ...Array(44).fill(0)]);
function fake(mode) {
  const queue = [];
  return {
    count: 0,
    async send(r) {
      this.count++;
      if (this.count === 1) queue.push(state(2));
      else if (mode === 'early') queue.push(state(136));
      else if (mode === 'bad') queue.push(Uint8Array.from([6, 0xb1, ...Array(47).fill(0)]));
      else {
        queue.push(r);
        if (this.count === reports.length) queue.push(state(5), state(136));
      }
    },
    async receive() { assert.ok(queue.length); return queue.shift(); }
  };
}
const t = fake();
await upload(t, reports);
assert.equal(t.count, reports.length);
await assert.rejects(upload(fake('early'), reports), /before the whole/);
await assert.rejects(upload(fake('bad'), reports), /echo mismatch/);
image[0x3000] ^= 1;
assert.throws(() => buildReports(image), /invalid/);
console.log('Verified image, byte-for-byte USB stream, completion, wrong echo, early success and corruption.');
