// The Bluetooth help shows only where the address is the problem (http), never where the browser lacks Web Bluetooth.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { FLAGS_LINK, HTTPS_PAGE, isApple, needsSecureAddress } from '../../web/bluetooth_help.js';
assert.equal(needsSecureAddress({ isSecureContext: false, navigator: {} }), true);
assert.equal(needsSecureAddress({ isSecureContext: true, navigator: {} }), false);
assert.equal(needsSecureAddress({ isSecureContext: true, navigator: { bluetooth: {} } }), false);
assert.equal(isApple({ userAgent: 'Mozilla/5.0 (iPhone; CPU iPhone OS 18_0 like Mac OS X)', maxTouchPoints: 5 }), true);
assert.equal(isApple({ userAgent: 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)', maxTouchPoints: 5 }), true);
assert.equal(isApple({ userAgent: 'Mozilla/5.0 (Macintosh; Intel Mac OS X 10_15_7)', maxTouchPoints: 0 }), false);
assert.equal(isApple({ userAgent: 'Mozilla/5.0 (Linux; Android 14) Chrome/130 Mobile', maxTouchPoints: 5 }), false);
assert.match(FLAGS_LINK, /^chrome:\/\/flags\/#/);
assert.ok(readFileSync(new URL('../../README.md', import.meta.url), 'utf8').includes(HTTPS_PAGE), 'the https page is the one in the README');
console.log('bluetooth_help: ok');
