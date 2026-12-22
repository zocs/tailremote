import test from 'node:test';
import assert from 'node:assert/strict';
import { renderStreamPanel } from '../web/panel-stream.js';

test('upstream extracted stream panel retains fork controls and validates bandwidth edits', () => {
  const priorDocument = globalThis.document;
  const priorWindow = globalThis.window;
  const priorOption = globalThis.Option;
  const nodes = [];
  const element = (tag) => {
    const node = { tag, children: [], options: [], attributes: {}, value: '', isConnected: true,
      setAttribute(key, value) { this.attributes[key] = value; },
      append(...children) { this.children.push(...children); },
      add(option) { this.options.push(option); },
      querySelectorAll() { return this.children.flatMap((child) => child.tag === 'button' ? [child] : child.querySelectorAll?.() || []); },
      querySelector(selector) { return selector === 'select' ? this.children.find((child) => child.tag === 'select') : null; },
    };
    nodes.push(node);
    return node;
  };
  globalThis.document = { createElement: element, documentElement: { lang: 'en' }, visibilityState: 'visible' };
  globalThis.window = {};
  globalThis.Option = class { constructor(text, value) { this.text = text; this.value = value; } };
  const changes = [];
  const errors = [];
  try {
    const result = renderStreamPanel({ panel: { open: true }, content: element('div'), touchViewer: false,
      getHost: () => ({ codecs: [], platform: 'macos' }), getDisplay: () => ({}),
      getPrefs: () => ({ resolution: 'auto', fpsLimit: 'auto', codec: 'auto', maxBitrateMbps: null }),
      getCurrent: () => null, save() {}, preference() {}, setDataSaver() {}, refreshHud() {},
      codecName: (name) => name, closePanel() {},
      setStreamPreference: (key, value) => changes.push({ key, value }), showToast: (error) => errors.push(error),
    });
    const [resolution, fps] = nodes.filter((node) => node.tag === 'select');
    assert.deepEqual(resolution.options.map((option) => option.value), ['auto', '720p', '1080p', '1440p', 'native']);
    resolution.value = '1440p'; resolution.onchange();
    fps.value = '30'; fps.onchange();
    const bandwidth = nodes.find((node) => node.tag === 'input' && node.type === 'number');
    bandwidth.value = '8'; bandwidth.onchange();
    bandwidth.value = '0'; bandwidth.onchange();
    bandwidth.value = ''; bandwidth.onchange();
    assert.deepEqual(changes, [{ key: 'resolution', value: '1440p' }, { key: 'fpsLimit', value: 30 },
      { key: 'maxBitrateMbps', value: 8 }, { key: 'maxBitrateMbps', value: null }]);
    assert.equal(errors.length, 1);
    assert.ok(nodes.some((node) => node.className === 'streamActual'));
    result.dispose();
  } finally { globalThis.document = priorDocument; globalThis.window = priorWindow; globalThis.Option = priorOption; }
});
