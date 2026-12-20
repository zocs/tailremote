import test from 'node:test';
import assert from 'node:assert/strict';
import { initSession } from '../web/session.js';

const noop = () => {};
const flush = async () => { for (let i = 0; i < 30; i++) await Promise.resolve(); };

for (const [initial, latest] of [[true, false], [false, true]]) {
  test('access choice changed during an offer is reconciled: ' + initial + ' to ' + latest, async () => {
    const globals = ['document', 'window', 'navigator', 'screen', 'BroadcastChannel', 'RTCPeerConnection', 'RTCRtpReceiver', 'MediaStream', 'fetch'];
    const saved = new Map(globals.map((key) => [key, Object.getOwnPropertyDescriptor(globalThis, key)]));
    const elements = new Map();
    const getElement = (id) => {
      if (!elements.has(id)) elements.set(id, {
        hidden: true, style: {}, classList: { remove: noop, toggle: noop }, querySelector: () => null,
        addEventListener: noop, focus: noop, play: () => Promise.resolve(), videoWidth: 0, srcObject: null,
      });
      return elements.get(id);
    };
    const sent = [];
    class Peer {
      constructor() { this.connectionState = 'new'; this.iceConnectionState = 'new'; }
      createDataChannel() { return { readyState: 'open', bufferedAmount: 0, send: (message) => sent.push(message), addEventListener: noop }; }
      addTransceiver() { return { setCodecPreferences: noop }; }
      async createOffer() { return { type: 'offer', sdp: 'v=0' }; }
      async setLocalDescription(description) { this.localDescription = description; }
      async setRemoteDescription() {}
      async getStats() { return new Map(); }
      close() { this.connectionState = 'closed'; }
    }
    const requests = [];
    let completeOffer;
    const values = {
      document: { getElementById: getElement, addEventListener: noop, visibilityState: 'visible' },
      window: { RTCPeerConnection: Peer, addEventListener: noop, devicePixelRatio: 1 },
      navigator: {}, screen: { width: 1920, height: 1080 }, BroadcastChannel: undefined,
      RTCPeerConnection: Peer, RTCRtpReceiver: { getCapabilities: () => ({ codecs: [] }) },
      MediaStream: class { addTrack() {} getVideoTracks() { return []; } },
      fetch: async (path, options = {}) => {
        const body = options.body ? JSON.parse(options.body) : {};
        requests.push({ path, body, headers: options.headers });
        if (path === '/api/offer') return new Promise((resolve) => {
          completeOffer = () => resolve({ ok: true, status: 200, text: async () => JSON.stringify({ sessionID: 'owned', sdp: 'v=0', viewOnly: body.viewOnly, hostViewOnly: false }) });
        });
        return { ok: true, status: 200, text: async () => JSON.stringify({ viewOnly: Boolean(body.viewOnly), hostViewOnly: false }) };
      },
    };
    for (const [key, value] of Object.entries(values)) Object.defineProperty(globalThis, key, { configurable: true, writable: true, value });
    const prefs = { viewOnly: initial, codec: 'H264', audio: false, fps: 60, resolution: 'native' };
    const controller = initSession({
      touchViewer: false, getHost: () => ({ name: 'host', codecs: ['H264'], viewOnly: false }),
      getDisplay: () => ({ id: 'display', pixelWidth: 1920, pixelHeight: 1080 }), getPrefs: () => prefs,
      refreshSound: noop, scheduleHide: noop, onFirstFrame: noop, onDisplayChange: () => noop,
      getInput: () => ({ releaseAll: noop }), getTransfer: () => ({ resetSession: noop }),
      overlay: { showConnection: noop, startSlowConnectDiag: noop, clearSlowConnect: noop },
    });
    try {
      const connecting = controller.connect();
      await flush();
      assert.equal(typeof completeOffer, 'function');
      prefs.viewOnly = latest;
      await controller.current.setViewOnly(latest);
      completeOffer();
      await connecting;
      assert.equal(controller.current.viewOnly, latest);
      assert.equal(controller.current.hostViewOnly, false);
      const access = requests.find((request) => request.path.endsWith('/access'));
      assert.equal(access.body.viewOnly, latest);
      assert.equal(access.headers['X-TailRemote-Session'], 'owned');
      const accepted = controller.current.sendInput({ type: 'key', action: 'down', code: 'KeyA', modifiers: 0 });
      assert.equal(accepted, !latest);
      assert.equal(sent.length, latest ? 0 : 1);
    } finally {
      controller.stopSession();
      for (const key of globals) { const descriptor = saved.get(key); if (descriptor) Object.defineProperty(globalThis, key, descriptor); else delete globalThis[key]; }
    }
  });
}
