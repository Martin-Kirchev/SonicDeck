# Sonic Deck Spotify (C++)

This MiraBox Stream Dock plugin signs in to Spotify using Authorization Code with PKCE and provides **Spotify Play / Pause**, **Spotify Previous Track**, **Spotify Next Track**, **Spotify Volume Up**, **Spotify Volume Down**, and **Spotify Now Playing** keys. These playback keys have a Spotify connection inspector for connecting or disconnecting the shared account. **Open Spotify** launches or foregrounds the desktop app without requiring sign-in; it checks for an existing Spotify process before launching, chooses the main window, and closes additional large Spotify windows created by a cold launch while preserving windows that were already open. The Spotify app Client ID is built into the plugin, so users do not need to configure it. The refresh token is shared across keys for the current Windows user. Playback status refreshes about once per second, with visible playback keys sharing the same Spotify response. Now Playing scales its title and artist text to fit the key image and truncates exceptionally long text with an ellipsis. Spotify HTTP 429 responses start a shared cooldown using `Retry-After` (one second if the header is missing or invalid). Network and Spotify server errors show **Spotify offline**, then polling retries and restores the current display automatically. Worker threads, sign-in callback handling, Stream Dock callbacks, and WinHTTP resources have exception containment and cleanup guards.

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

Close Stream Dock before copying an updated executable or plugin package, then restart it and drag a Sonic Deck action onto a key. To connect, open a playback key's inspector and choose **Connect Spotify**. The browser will ask you to authorize playback control. While idle, playback keys show their command; Play / Pause shows **Play** when paused and **Pause** when playing. Pressing a playback key shows **Working…**, then returns to the command on success or shows a short error message. Playback, track skip, volume, and Open Spotify commands run through a shared worker so slow operations do not block SDK event handling. Now Playing is display-only: it shows the current track and artists, restores the text when its key reappears after a page switch, and continues polling while visible. Messages use key text without Stream Dock alert indicators. Choose **Disconnect Spotify** in any playback key's inspector to clear the shared saved sign-in token and cached access token. All playback keys use the same connection state. The Open Spotify key launches or foregrounds Spotify without requiring sign-in, keeps the main window and closes additional large windows created by a cold launch, and displays a message if launching fails.

The plugin requests `user-read-playback-state` and `user-modify-playback-state` to determine whether playback is active and then pause or resume it. When Spotify has no current playback snapshot, the key tries to resume Spotify's remembered context; if none is available, it prompts you to start playback in Spotify. The key does not choose a new track or playlist. Spotify requires Premium for these playback endpoints and an active device for playback and volume changes. Refresh tokens are stored in the current Windows user's roaming AppData and protected with DPAPI. Access tokens, refresh tokens, authorization codes, and token response bodies are never written to plugin logs. No Spotify client secret is used or stored.

The redirect listener binds only to `127.0.0.1` and waits up to three minutes for the browser callback. If port 43821 is occupied, close the conflicting app and retry. Refresh tokens are stored in `%APPDATA%\SonicDeck\spotify-token.bin` and protected with DPAPI.

The current source has been built and installed locally, but it has not yet been validated against a live Spotify account and playback device. Actual rate-limit responses, Wi-Fi interruption/recovery, and injected failure paths remain unverified.

The connection inspector and shared account behavior can be checked with `node tests/spotify-onboarding.test.cjs` from the repository root. The C++ helper test can be run after configuring/building with CMake by running `ctest --test-dir cpp/build -C Release --output-on-failure`.

To manually test a fresh sign-in, build and install the plugin, remove `%APPDATA%\SonicDeck\spotify-token.bin`, restart Stream Dock, add either action, and choose **Connect Spotify** in its inspector. To check outage recovery, play a track, turn Wi-Fi off, and wait for the playback keys to show **Spotify offline**; turn Wi-Fi back on and confirm the buttons return to the current playback state without restarting Stream Dock. Testing a real 429 depends on Spotify returning that response; do not generate excess traffic to try to force a rate limit. The delay parser and fallback are covered by the C++ helper test. Full PKCE, playback, and outage validation requires an authorized Spotify account and device.

The CMake project uses the dependency archives bundled in `cpp/StreamDockCPPSDK/Vendor`; the first CMake configure extracts those local archives. This folder is a development plugin, not a signed or store-ready release package.

The local install is a `.sdPlugin` package folder copied into `%APPDATA%\Hotspot\StreamDock\plugins\`. The folder contains `manifest.json`, the built Windows executable, and image assets. For this prototype, `manifest.json` declares `SDKVersion` 3. This is a development folder package; it is not a signed installer or a plugin-store release.

## SDK source and license

The C++ runtime and bundled SDK dependencies are from MiraBox's [StreamDock Plugin SDK](https://github.com/MiraboxSpace/StreamDock-Plugin-SDK). The SDK sources retain their included license and copyright notices. The SDK template is MIT licensed; see [the SDK license](../cpp/LICENSE).
