import test from 'node:test';
import assert from 'node:assert/strict';
import { createClipboardHarness, createFakeClock, flushMicrotasks } from './clipboard-harness.mjs';

function drop(h, name) {
  h.emitWindow('drop', { preventDefault() {}, clientX: 640, clientY: 360, target: null,
    dataTransfer: { types: ['Files'], items: [], files: [{ name, size: 64 * 1024 * 1024 }] } });
}

test('view-only viewer never starts a dropped-file upload or clipboard sync', async () => {
  const h = createClipboardHarness({ session: { id: 'restricted', viewOnly: true } });
  drop(h, 'secret.txt');
  await h.transfer.handleRemoteMessage({ type: 'clipboard-text', text: 'secret' });
  await flushMicrotasks(30);
  assert.equal(h.xhrCalls.length, 0);
  assert.equal(h.fetchCalls.length, 0);
  assert.equal(h.writeCalls.length, 0);
});

test('stalled uploads expire and release slots for subsequent files', async () => {
  const clock = createFakeClock();
  try {
    const h = createClipboardHarness({ session: { id: 'owned-session' } });
    h.setFetchHandler(async () => ({ ok: true, status: 200, async json() { return { kind: 'downloads' }; } }));
    h.setXhrHandler(() => {});
    for (const name of ['one.bin', 'two.bin', 'three.bin']) { drop(h, name); await flushMicrotasks(30); }
    assert.equal(h.xhrCalls.length, 2);
    assert.equal(h.xhrCalls[0].headers['X-TailRemote-Session'], 'owned-session');
    await clock.advance(30001);
    await flushMicrotasks(30);
    assert.equal(h.xhrCalls.length, 3);
    h.transfer.resetSession();
    await flushMicrotasks(30);
  } finally { clock.restore(); }
});
