const assert = require('node:assert/strict');
const fs = require('node:fs');
const vm = require('node:vm');

const manifest = JSON.parse(fs.readFileSync('com.sonicdeck.streamdock.hello.sdPlugin/manifest.json', 'utf8'));
const strings = JSON.parse(fs.readFileSync('com.sonicdeck.streamdock.hello.sdPlugin/en.json', 'utf8'));
const inspectorPath = 'com.sonicdeck.streamdock.hello.sdPlugin/spotify-inspector-v2.html';
const inspector = fs.readFileSync(inspectorPath, 'utf8');

assert.equal(manifest.Actions.length, 5, 'all Spotify actions remain available');
for (const action of manifest.Actions) {
  assert.equal(action.PropertyInspectorPath, 'spotify-inspector-v2.html', `${action.Name} has a Spotify connection inspector`);
  assert.ok(strings[action.UUID], `${action.Name} has localized metadata`);
  for (const state of action.States) {
    const iconPath = `com.sonicdeck.streamdock.hello.sdPlugin/${state.Image}.png`;
    assert.ok(fs.existsSync(iconPath), `${iconPath} exists`);
  }
}
assert.equal(manifest.Actions.find(action => action.UUID.endsWith('.hello')).States.length, 2);
for (const suffix of ['.previous', '.next', '.openspotify']) {
  assert.ok(manifest.Actions.some(action => action.UUID.endsWith(suffix)), `${suffix} action is present`);
}

// Run the actual inspector script against small browser/WebSocket fakes and assert its messages and UI state.
const scriptMatch = inspector.match(/<script>([\s\S]*?)<\/script>/i);
assert.ok(scriptMatch, 'inspector has an executable script');
const button = {
  textContent: '',
  classes: new Set(),
  listeners: {},
  classList: {
    toggle(name, enabled) { enabled ? button.classes.add(name) : button.classes.delete(name); },
  },
  addEventListener(name, callback) { button.listeners[name] = callback; },
};
const status = { textContent: '' };
const sent = [];
const intervals = [];
class FakeWebSocket {
  static OPEN = 1;
  constructor(url) { this.url = url; this.readyState = FakeWebSocket.OPEN; FakeWebSocket.last = this; }
  send(message) { sent.push(JSON.parse(message)); }
}
const sandbox = {
  WebSocket: FakeWebSocket,
  document: { getElementById(id) { return id === 'auth' ? button : status; } },
  window: {
    setInterval(callback, delay) { intervals.push({ callback, delay }); return intervals.length; },
    clearInterval() {},
  },
  JSON,
};
vm.runInNewContext(scriptMatch[1], sandbox);
sandbox.window.connectElgatoStreamDeckSocket(1234, 'context-1', 'register', '{}', JSON.stringify({ action: 'com.sonicdeck.streamdock.hello.hello' }));
const socket = FakeWebSocket.last;
assert.equal(socket.url, 'ws://127.0.0.1:1234');
socket.onopen();
assert.equal(sent[0].event, 'register');
assert.equal(sent[1].event, 'sendToPlugin');
assert.deepEqual(sent[1].payload, { event: 'status' });
assert.ok(intervals.some(interval => interval.delay === 750), 'inspector periodically refreshes connection status');

button.listeners.click();
assert.equal(sent.at(-1).payload.event, 'connect', 'clicking connect requests sign-in');
assert.match(button.textContent, /Cancel sign-in/);
socket.onmessage({ data: JSON.stringify({ event: 'sendToPropertyInspector', payload: { connected: true, connecting: false, status: 'Spotify is connected.' } }) });
assert.equal(button.textContent, 'Disconnect Spotify');
assert.equal(status.textContent, 'Spotify is connected.');
button.listeners.click();
assert.equal(sent.at(-1).payload.event, 'disconnect', 'clicking disconnect clears the shared connection');
assert.equal(button.textContent, 'Connect Spotify');
assert.equal(status.textContent, 'Spotify disconnected.');

console.log('Spotify onboarding behavior and shipped data passed.');
