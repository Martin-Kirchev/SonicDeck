# Sonic Deck Spotify (C++)

This MiraBox Stream Dock plugin signs in to Spotify using Authorization Code with PKCE and provides **Spotify Play / Pause**, **Spotify Previous Track**, **Spotify Next Track**, and **Spotify Now Playing** keys. Each key has a Spotify connection inspector for connecting or disconnecting the shared account. The Spotify app Client ID is built into the plugin, so users do not need to configure it. The refresh token is shared across keys for the current Windows user. Playback status refreshes every two seconds, with visible keys sharing the same Spotify response. Now Playing scales its title and artist text to fit the key image and truncates exceptionally long text with an ellipsis.

## Requirements

- Windows 10 or newer
- MiraBox Stream Dock software 2.9 or newer
- Visual Studio 2022 or newer with the C++ desktop workload, MSVC x64/x86 build tools, and a Windows SDK
- CMake 3.25 or newer

## Build and install for a local test

Open **Developer PowerShell for Visual Studio** (the version installed on your computer) so the MSVC build environment is initialized. From the project root, run:

```powershell
cmake -S cpp -B cpp/build -A x64
cmake --build cpp/build --config Release
Copy-Item cpp/build/Release/SonicDeck.exe com.sonicdeck.streamdock.sonicdeck.sdPlugin/
Copy-Item -Recurse com.sonicdeck.streamdock.sonicdeck.sdPlugin "$env:APPDATA/Hotspot/StreamDock/plugins/"
```

Restart Stream Dock and drag any Sonic Deck action onto a key. Open that key's inspector and choose **Connect Spotify**. The browser will ask you to authorize playback control. Once connected, Play / Pause toggles playback, Previous Track and Next Track change tracks, and Now Playing shows the current track and artists. Track command errors show a short explanation on the key and trigger its alert indicator. Choose **Disconnect Spotify** in any key's inspector to clear the shared saved sign-in token and cached access token. All keys use the same connection state.

The plugin requests `user-read-playback-state` and `user-modify-playback-state` to determine whether playback is active and then pause or resume it. When Spotify has no current playback snapshot, the key tries to resume Spotify's remembered context; if none is available, it prompts you to start playback in Spotify. The key does not choose a new track or playlist. Spotify requires Premium for these playback endpoints and an active device for playback changes. Refresh tokens are stored in the current Windows user's roaming AppData and protected with DPAPI. Access tokens, refresh tokens, authorization codes, and token response bodies are never written to plugin logs. No Spotify client secret is used or stored.

The redirect listener binds only to `127.0.0.1` and waits up to three minutes for the browser callback. If port 43821 is occupied, close the conflicting app and retry. Refresh tokens are stored in `%APPDATA%\SonicDeck\spotify-token.bin` and protected with DPAPI.

This prototype has not yet been built or tested against a Spotify account after the PKCE integration was added.

The connection inspector and shared account behavior can be checked with `node tests/spotify-onboarding.test.cjs` from the repository root. To manually test a fresh sign-in, build and install the plugin, remove `%APPDATA%\SonicDeck\spotify-token.bin`, restart Stream Dock, add either action, and choose **Connect Spotify** in its inspector. A complete PKCE and playback check requires authorizing with a Spotify account.

The CMake project uses the dependency archives bundled in `cpp/StreamDockCPPSDK/Vendor`; the first CMake configure extracts those local archives. This folder is a development plugin, not a signed or store-ready release package.

The local install is a `.sdPlugin` package folder copied into `%APPDATA%\Hotspot\StreamDock\plugins\`. The folder contains `manifest.json`, the built Windows executable, and image assets. For this prototype, `manifest.json` declares `SDKVersion` 3. This is a development folder package; it is not a signed installer or a plugin-store release.

## SDK source and license

The C++ runtime and bundled SDK dependencies are from MiraBox's [StreamDock Plugin SDK](https://github.com/MiraboxSpace/StreamDock-Plugin-SDK). The SDK sources retain their included license and copyright notices. The SDK template is MIT licensed; see [the SDK license](../cpp/LICENSE).
