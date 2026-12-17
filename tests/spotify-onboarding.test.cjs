const assert = require('node:assert/strict');
const filesystem = require('node:fs');
const virtualMachine = require('node:vm');

const pluginPackagePath = 'com.sonicdeck.streamdock.sonicdeck.sdPlugin';
const pluginManifest = JSON.parse(
    filesystem.readFileSync(`${pluginPackagePath}/manifest.json`, 'utf8'),
);
const localizationStrings = JSON.parse(
    filesystem.readFileSync(`${pluginPackagePath}/en.json`, 'utf8'),
);
const propertyInspectorPath = `${pluginPackagePath}/sonicdeck-inspector.html`;
const propertyInspectorHtml = filesystem.readFileSync(propertyInspectorPath, 'utf8');

assert.equal(pluginManifest.Actions.length, 7, 'all Spotify actions remain available');

assert.equal(pluginManifest.CodePathWin, 'SonicDeck.exe');

for (const pluginAction of pluginManifest.Actions) {
    if (pluginAction.UUID.endsWith('.openspotify')) {
        assert.equal(
            pluginAction.PropertyInspectorPath,
            undefined,
            'Open Spotify has no Spotify sign-in inspector',
        );
    } else {
        assert.equal(
            pluginAction.PropertyInspectorPath,
            'sonicdeck-inspector.html',
            `${pluginAction.Name} has a Spotify connection inspector`,
        );
    }

    assert.ok(
        pluginAction.UUID.startsWith('com.sonicdeck.streamdock.sonicdeck.'),
        `${pluginAction.Name} uses the Sonic Deck action namespace`,
    );

    assert.ok(
        localizationStrings[pluginAction.UUID],
        `${pluginAction.Name} has localized metadata`,
    );

    for (const actionState of pluginAction.States) {
        const iconPath = `${pluginPackagePath}/${actionState.Image}.png`;
        assert.ok(filesystem.existsSync(iconPath), `${iconPath} exists`);
    }
}

assert.equal(
    pluginManifest.Actions.find((pluginAction) => pluginAction.UUID.endsWith('.playpause')).States
        .length,
    2,
);

for (const suffix of ['.previous', '.next', '.openspotify', '.volumeup', '.volumedown']) {
    assert.ok(
        pluginManifest.Actions.some((pluginAction) => pluginAction.UUID.endsWith(suffix)),
        `${suffix} action is present`,
    );
}

// Run the inspector script against browser and WebSocket fakes.
const inspectorScriptMatch = propertyInspectorHtml.match(/<script>([\s\S]*?)<\/script>/i);
assert.ok(inspectorScriptMatch, 'inspector has an executable script');

const authButton = {
    textContent: '',
    appliedClassNames: new Set(),
    registeredEventHandlers: {},
    classList: {
        toggle(className, shouldApplyClass) {
            if (shouldApplyClass) {
                authButton.appliedClassNames.add(className);
            } else {
                authButton.appliedClassNames.delete(className);
            }
        },
    },
    addEventListener(eventName, eventHandler) {
        authButton.registeredEventHandlers[eventName] = eventHandler;
    },
};

const statusTextNode = { textContent: '' };
const sentMessages = [];
const registeredIntervals = [];

class FakeWebSocket {
    static OPEN = 1;

    constructor(webSocketUrl) {
        this.url = webSocketUrl;
        this.readyState = FakeWebSocket.OPEN;
        FakeWebSocket.lastCreatedSocket = this;
    }

    send(serializedMessage) {
        sentMessages.push(JSON.parse(serializedMessage));
    }
}

const sandbox = {
    WebSocket: FakeWebSocket,
    document: {
        getElementById(elementId) {
            return elementId === 'auth' ? authButton : statusTextNode;
        },
    },
    window: {
        setInterval(intervalCallback, intervalDelayMilliseconds) {
            registeredIntervals.push({ intervalCallback, intervalDelayMilliseconds });
            return registeredIntervals.length;
        },
        clearInterval() {},
    },
    JSON,
};

virtualMachine.runInNewContext(inspectorScriptMatch[1], sandbox);

sandbox.window.connectElgatoStreamDeckSocket(
    1234,
    'context-1',
    'register',
    '{}',
    JSON.stringify({ action: 'com.sonicdeck.streamdock.sonicdeck.playpause' }),
);

const fakeWebSocket = FakeWebSocket.lastCreatedSocket;
assert.equal(fakeWebSocket.url, 'ws://127.0.0.1:1234');

fakeWebSocket.onopen();

assert.equal(sentMessages[0].event, 'register');
assert.equal(sentMessages[1].event, 'sendToPlugin');
assert.deepEqual(sentMessages[1].payload, { event: 'status' });
assert.ok(
    registeredIntervals.some(
        (interval) => interval.intervalDelayMilliseconds === 750,
    ),
    'inspector periodically refreshes connection status',
);

authButton.registeredEventHandlers.click();

assert.equal(
    sentMessages.at(-1).payload.event,
    'connect',
    'clicking connect requests sign-in',
);
assert.match(authButton.textContent, /Cancel sign-in/);

fakeWebSocket.onmessage({
    data: JSON.stringify({
        event: 'sendToPropertyInspector',
        payload: {
            connected: true,
            connecting: false,
            status: 'Spotify is connected.',
        },
    }),
});

assert.equal(authButton.textContent, 'Disconnect Spotify');
assert.equal(statusTextNode.textContent, 'Spotify is connected.');

authButton.registeredEventHandlers.click();

assert.equal(
    sentMessages.at(-1).payload.event,
    'disconnect',
    'clicking disconnect clears the shared connection',
);
assert.equal(authButton.textContent, 'Connect Spotify');
assert.equal(statusTextNode.textContent, 'Spotify disconnected.');

console.log('Spotify onboarding behavior and shipped data passed.');
