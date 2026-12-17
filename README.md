# Sonic Deck

Sonic Deck is a Windows plugin for MiraBox Stream Dock software that lets users control Spotify playback from customizable Stream Dock buttons. The current implementation provides seven actions: Open Spotify, Play / Pause, Previous Track, Next Track, Volume Up, Volume Down, and Now Playing. The playback actions' inspectors can connect or disconnect the shared Spotify account; Open Spotify launches the app without requiring sign-in.

Sonic Deck does not play or stream audio. Spotify remains the player, and playback commands are sent to the user's active Spotify device.

## Planned January 2027 beta

The first beta is targeted for January 2027, is intended for Windows, and is for the project owner and up to four testers (five Spotify developer-mode users total). Its actions are implemented in the current source; live Spotify account validation and beta acceptance checks remain:

| Action | Description |
| --- | --- |
| Open Spotify | Launch Spotify or bring its existing window to the foreground. On a cold launch, the action keeps the main Spotify window and closes additional large Spotify windows created by that launch. |
| Play / Pause | Toggle playback on the active Spotify device. |
| Previous Track | Request the previous track. |
| Next Track | Skip to the next track. |
| Volume Up | Raise the active Spotify device volume by 5 percentage points. |
| Volume Down | Lower the active Spotify device volume by 5 percentage points. |
| Now Playing | Display the current track title and artist, restoring the text when its key reappears. |

Playback keys show their command while idle, **Working…** during a press, and a short error when a command fails. Playback, track skip, and Open Spotify commands run through a shared background worker, keeping slow operations off the SDK websocket event thread while preserving key press order. Play / Pause shows **Play** when playback is paused and **Pause** when playback is active. The keys show **Sign in** when disconnected, **No device found** when Spotify reports no active device, and concise messages for other Spotify errors. Now Playing is display-only and polls about once per second while visible, showing **Nothing playing** when Spotify has playback state but no current item. Errors and successes use key text without Stream Dock alert indicators. If Spotify returns HTTP 429, the plugin observes `Retry-After` for subsequent API calls (using a one-second fallback if the header is missing or invalid) and resumes polling automatically. Network failures and Spotify server errors show **Spotify offline**; playback keys clear the stale Play / Pause state, share a brief offline result across visible keys, and retry automatically. Polling, command, sign-in, and HTTP resource failure paths are guarded so ordinary and unexpected C++ exceptions do not escape their worker or callback boundaries.

## Code organization

The C++ action handles Stream Dock events, playback polling, and key feedback. OAuth callback handling is in `cpp/SonicDeckOAuthAction.cpp`; PKCE and shared sign-in state are in `cpp/SpotifyAuth.cpp`; Spotify API and access-token handling are in `cpp/SpotifyClient.cpp`; WinHTTP transport and DPAPI token storage are isolated in `cpp/SpotifyHttp.cpp` and `cpp/SpotifyTokenStore.cpp`. URL and callback parsing helpers remain in `cpp/SpotifyHelpers.cpp`, Now Playing image rendering is in `cpp/TrackTextImageRenderer.cpp`, and the visible track-text cache is in `cpp/TrackTextDisplayCache.h`. The MiraBox SDK under `cpp/StreamDockCPPSDK` remains vendored and unchanged.

## Spotify connection and requirements

Users connect their Spotify account through Authorization Code with PKCE in a playback action's inspector. The app Client ID is built into the plugin; a refresh token is stored for the current Windows user and protected with DPAPI, and disconnecting removes the saved token and cached access token. Access tokens, refresh tokens, authorization codes, and message payloads are not written to plugin logs. Playback control depends on Spotify account eligibility and an available active playback device. Spotify's developer access limits mean the beta is intended for the project owner and up to four testers, not public distribution.

Spotify's API access policies and requirements may affect who can use the plugin. See Spotify's [Web API documentation](https://developer.spotify.com/documentation/web-api) for current details. Sonic Deck will report unavailable commands rather than implying that a failed command succeeded.

## Deferred features

The following features are outside the January 2027 beta commitment and may be considered later:

- Mute / Unmute.
- Submission to the MiraBox plugin store. This can be reconsidered after the beta and if Spotify access supports broader distribution.
- Album artwork and playback progress or time display
- Shuffle and repeat controls
- Starting a selected album or playlist
- Selecting or changing the Spotify Connect device
- Searching Spotify, queue management, or support for music services other than Spotify
- macOS and Linux support, unless the plugin host and Spotify launch integration are verified early and can be supported without putting the core release at risk; Windows is the initial target platform

## Project status

The Stream Dock loader and key-event path were confirmed in a local test on November 27, 2026. Since that check, the source and manifest have been extended to include all seven beta actions, Spotify PKCE sign-in, rate-limit cooldown handling, outage display and recovery, and stronger exception and resource cleanup at thread and HTTP boundaries. The code builds and the C++ helper and Node onboarding test suites pass, but Spotify playback, live HTTP 429 behavior, Wi-Fi recovery, and injected failure paths have not yet been validated against a live account and device. See the [test plugin guide](com.sonicdeck.streamdock.sonicdeck.sdPlugin/README.md) for setup and local build steps. Playback control requires an eligible Spotify account and an available active device. The January 2027 beta remains targeted at the project owner and up to four testers. Store submission and public distribution remain deferred. See the [product specification](Sonic%20Deck%20Product%20Specification.md) for validation scope and package details.

The product specification is in [Sonic Deck Product Specification.md](Sonic%20Deck%20Product%20Specification.md), and the original concept is in [Sonic Deck Idea.md](Sonic%20Deck%20Idea.md).
