const assert = require('node:assert/strict');
const fs = require('node:fs');

const manifest = JSON.parse(fs.readFileSync('com.sonicdeck.streamdock.hello.sdPlugin/manifest.json', 'utf8'));
const strings = JSON.parse(fs.readFileSync('com.sonicdeck.streamdock.hello.sdPlugin/en.json', 'utf8'));
const source = fs.readFileSync('cpp/SonicDeckAction.cpp', 'utf8');
const inspectorPath = 'com.sonicdeck.streamdock.hello.sdPlugin/spotify-inspector-v2.html';
const inspector = fs.readFileSync(inspectorPath, 'utf8');

assert.equal(manifest.Actions.length, 2, 'both Spotify actions remain available');
for (const action of manifest.Actions) {
  assert.equal(action.PropertyInspectorPath, 'spotify-inspector-v2.html', `${action.Name} has a Spotify connection inspector`);
  assert.ok(strings[action.UUID], `${action.Name} has localized metadata`);
  for (const state of action.States) {
    const iconPath = `com.sonicdeck.streamdock.hello.sdPlugin/${state.Image}.png`;
    assert.ok(fs.existsSync(iconPath), `${iconPath} exists`);
  }
}
assert.equal(manifest.Actions[0].States.length, 2, 'play/pause action keeps its paused and playing states');

assert.match(source, /spotifyClientId\[\] = "6522f30ace80424c826eb949b9a6cdbe"/, 'the Spotify Client ID is built into the plugin');
assert.match(source, /std::string SonicDeckAction::GetClientId\(\)\s*\{\s*return spotifyClientId;/, 'all keys use the same built-in Client ID');
assert.doesNotMatch(source, /ShowFirstUseSetup|SetupWindowProc|StartFirstUseSetup|CreateWindowExW/, 'first-use setup popup has been removed');
assert.match(source, /if\(event=="connect"\) ConnectSpotify\(\)/, 'the inspector can start Spotify sign-in');
assert.match(source, /connected\?"Spotify is connected\.":GetAuthStatus\(\)/, 'connection status comes from the shared saved token');
assert.match(source, /if\(event=="disconnect"\)[\s\S]*?DeleteToken\(\)/, 'the inspector disconnect clears the saved token');
const deleteToken = source.match(/void DeleteToken\(\)[\s\S]*?\n\}/)?.[0] || '';
assert.match(deleteToken, /DeleteFileW\(path\.c_str\(\)\)/, 'disconnect removes the persisted token');
assert.match(deleteToken, /cachedAccessToken\.clear\(\)/, 'disconnect clears the cached access token');
assert.match(source, /authGeneration\.load\(\)!=generation/, 'disconnect cancels in-progress sign-in before it can save a token');
assert.match(source, /if\(trackDisplay\) SetTrackDisplay\(playback\)/, 'Now Playing updates from Spotify playback polling');
assert.match(source, /CurrentPlayback\(client\)/, 'visible keys share cached playback responses');
assert.match(inspector, /Connect Spotify/);
assert.match(inspector, /Disconnect Spotify/);
assert.match(inspector, /event: 'disconnect'/, 'the inspector sends the disconnect action');
assert.doesNotMatch(inspector, /Connect an account to use Spotify controls|redirect URI registered for the app/, 'the inspector omits the extra connection description');
assert.match(inspector, /setInterval\(\(\) => send\('sendToPlugin', \{ event: 'status' \}\), 750\)/, 'each key inspector polls the shared connection status');

console.log('Spotify connection inspector and shared account checks passed.');
