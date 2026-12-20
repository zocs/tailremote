import test from 'node:test';
import assert from 'node:assert/strict';
import { normalizeStreamPreferences, streamSettings, streamSize } from '../web/stream-settings.js';
import { applySessionAccess, canControl } from '../web/viewer-access.js';
import { readStorage, writeStorage } from '../web/storage.js';

test('invalid stored stream values cannot create unsupported rates or capture sizes', () => {
  assert.deepEqual(normalizeStreamPreferences({ resolution: '8k', fpsLimit: 1000, maxBitrateMbps: -1, viewOnly: 'false' }),
    { resolution: 'auto', fpsLimit: 'auto', maxBitrateMbps: null, viewOnly: false });
  assert.equal(normalizeStreamPreferences({ maxBitrateMbps: 2.5 }).maxBitrateMbps, null);
});

test('explicit resolution follows source orientation rather than viewer orientation', () => {
  assert.deepEqual(streamSize({ resolution: '1080p' }, { pixelWidth: 3840, pixelHeight: 2160 }, true), { maxWidth: 1920, maxHeight: 1080 });
  assert.deepEqual(streamSize({ resolution: '1440p' }, { pixelWidth: 2160, pixelHeight: 3840 }), { maxWidth: 1440, maxHeight: 2560 });
  assert.deepEqual(streamSize({ resolution: 'native' }, {}), { maxWidth: null, maxHeight: null });
});

test('manual settings survive preset state and obey supported frame rate', () => {
  const result = streamSettings({ resolution: '720p', fpsLimit: 120, maxBitrateMbps: 8, dataSaver: false }, { pixelWidth: 1920, pixelHeight: 1080 }, false, 60);
  assert.deepEqual(result, { fps: 60, updateBitrate: true, maxBitrateMbps: 8, maxWidth: 1280, maxHeight: 720 });
});

test('view-only downgrade releases held input before blocking and resets pending transfers', () => {
  const events = [];
  const session = { viewOnly: false, sendInput: Object.assign(() => {}, { cancelPending: () => events.push('cancel') }) };
  applySessionAccess(session, true, { releaseInput: () => { assert.equal(canControl(session), true); events.push('release'); }, resetTransfer: () => events.push('transfer') });
  assert.deepEqual(events, ['release', 'cancel', 'transfer']);
  assert.equal(canControl(session), false);
  applySessionAccess(session, false);
  assert.equal(canControl(session), true);
});

test('blocked browser storage retains preferences in memory', () => {
  const old = Object.getOwnPropertyDescriptor(globalThis, 'localStorage');
  Object.defineProperty(globalThis, 'localStorage', { configurable: true, get() { throw new Error('blocked'); } });
  try { writeStorage('review.stream', '1080p'); assert.equal(readStorage('review.stream'), '1080p'); }
  finally { if (old) Object.defineProperty(globalThis, 'localStorage', old); else delete globalThis.localStorage; }
});
