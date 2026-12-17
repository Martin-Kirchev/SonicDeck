# Sonic Deck — January 2027 Beta Specification

**Status:** Beta in development; loader/package path validated; Spotify integration implemented but not yet validated against a live Spotify account  
**Target:** January 2027  
**Product:** Sonic Deck plugin for MiraBox Stream Dock software

## 1. Product in one sentence

Sonic Deck puts essential Spotify controls and the currently playing track on a MiraBox Stream Dock, so a user can manage music without switching away from their current task.

## 2. Who it is for

The first beta is for the project owner and up to four testers who use Spotify on Windows and have a MiraBox Stream Dock device supported by the Stream Dock application. This matches Spotify's five-user Development Mode limit, which includes the app owner. Sonic Deck is a focused companion plugin, not a Spotify player or a general music service controller.

## 3. What ships by January 2027

The January beta will include an installable plugin with these seven actions:

| Stream Dock action | What it does | Button appearance |
|---|---|---|
| Open Spotify | Launches the Spotify desktop app or brings the existing app window to the foreground. On a cold launch, it keeps the main Spotify window and closes additional large Spotify windows created by that launch. | Spotify-inspired app icon; brief pressed state. |
| Play / Pause | Toggles playback on the user's active Spotify device. | Play or pause glyph reflects the latest known playback state. |
| Previous Track | Requests the previous track on the active device. | Previous-track glyph. |
| Next Track | Skips to the next track on the active device. | Next-track glyph. |
| Volume Up | Raises the active Spotify device volume by 5 percentage points, up to 100. | Speaker-plus glyph. |
| Volume Down | Lowers the active Spotify device volume by 5 percentage points, down to 0. | Speaker-minus glyph. |
| Now Playing | Displays the current track title and artist. | Two-line, truncated text layout with a neutral idle state when nothing is playing. |

The actions will have a consistent visual style, recognizable at Stream Dock button size, with readable labels and clear unavailable, loading, and disconnected states. Dynamic states will update without requiring the user to press a key.

### Included setup and recovery experience

- A short setup guide covering plugin installation, Spotify sign-in, and common connection problems.
- An explicit Spotify account connection flow using the supported authorization method; tokens are stored locally and can be disconnected by the user.
- Clear feedback when Spotify is not signed in, the account lacks the required playback entitlement, there is no active Spotify device, or Spotify cannot be reached.
- Reconnection behavior after a temporary network/API failure, with rate-limit responses respected.
- A distributable plugin package and versioned source so the plugin can be updated and bug-fixed.

## 4. User experience

### First use

1. The user installs Sonic Deck in MiraBox Stream Dock software and adds the desired actions to keys.
2. From a playback action's inspector, the user can connect an account and open Spotify's authorization page, or disconnect the shared account. Open Spotify has no sign-in control because launching the app does not use Spotify's API.
3. After authorization, the user returns to Stream Dock and presses a control key. Sonic Deck shows a short message when sign-in is needed, no active device is available, or Spotify cannot be reached.
4. The Now Playing key begins showing the current song and artist when Spotify playback information is available.

### Normal use

Playback keys show the primary command while idle, show “Working…” during a press, and return to the command after success. Play / Pause shows “Play” while paused and “Pause” while playing. On failure, keys show a concise error under the key icon. Missing sign-in and active-device errors are always visible in text; the keys do not use Stream Dock alert or success indicators. Playback state polls about once per second while visible, and visible playback keys share the response through a short-lived cache. The Now Playing key is display-only and responds to track changes.

There may be a short delay between a press and the displayed state changing because commands and playback status are obtained through Spotify services. The UI must not imply success when Spotify reports that a command failed.

When Spotify returns HTTP 429, the plugin reads the `Retry-After` seconds value and pauses subsequent Spotify API requests until that delay passes; a missing or invalid value uses a one-second fallback. Network errors and Spotify server errors show **Spotify offline**. Playback keys clear the stale Play / Pause icon, visible keys share the temporary offline result, and polling retries automatically. Polling and command threads, the OAuth callback worker, Stream Dock callbacks, and WinHTTP handles have exception or resource cleanup guards. These protections are implemented in source; their live and injected-failure behavior still needs validation.

## 5. Requirements and acceptance criteria

The January beta is ready when all of these are true:

1. Every action listed in Section 3 can be added to a Stream Dock key and has its own finished icon/state design.
2. With a connected, eligible Spotify account and an active playback device, play/pause, previous, next, volume up, and volume down commands work and report failures clearly.
3. Open Spotify launches or foregrounds the Spotify desktop app on the supported release platform.
4. Now Playing shows the current track title and artist, updates on track changes, restores its text when its key reappears after a page switch, and handles no playback and unavailable metadata without showing stale details.
5. The user can connect and disconnect Spotify through the documented flow; access tokens, refresh tokens, authorization codes, and message payloads are not written to plugin logs or included in the distributable package.
6. Temporary network/API failures do not crash the Stream Dock plugin. The plugin displays a useful state and can recover when service returns.
7. A clean installation guide, troubleshooting notes, beta package, and version number are included.
8. The beta can be shared with the project owner and a few testers who are permitted to use the Spotify app integration.

## 6. Explicitly deferred

These ideas are not part of the January delivery commitment:

- Mute / Unmute; mute is deferred because it is not implemented.
- Submission to the MiraBox plugin store. Store distribution can be reconsidered if the beta is successful and Spotify access supports a broader audience.
- Album artwork and progress/time display.
- Shuffle and repeat controls.
- Starting a chosen album or playlist.
- Selecting or changing the Spotify Connect device.
- Searching Spotify, queue management, or support for services other than Spotify.
- macOS/Linux support unless the chosen plugin host and Spotify launch integration are verified early and fit without risking the core release. The initial target platform is Windows.

These can be considered for a later release after the core plugin has been tested with users.

## 7. Important platform assumptions and release risk

- **Spotify account:** Playback control through Spotify's Web API requires Spotify Premium. Sonic Deck will not stream audio itself; Spotify remains the player.
- **Spotify developer access:** Spotify's published 2026 Development Mode limits include an active Premium subscription for the app owner and a limit of five users for a new app, including the app owner. The January goal is intentionally a working beta for the project owner and up to four testers, not a public release. Before inviting testers, confirm the app's current user limit and add only eligible testers through Spotify's developer dashboard.
- **Active device:** Spotify playback commands need an available Spotify playback device. Sonic Deck will not silently start an unrelated device or claim to select the desktop app.
- **MiraBox compatibility:** The prototype's declared minimum is Stream Dock software 2.9, and its SDK manifest version and local package format have now been validated as described below. The exact Stream Dock application build used for the successful test was not recorded. Store-specific packaging and submission remain unconfirmed and are outside the beta commitment.

### Confirmed prototype SDK and package format

- **Stream Dock SDK version:** SDK version 3, as declared by `SDKVersion: 3` in the prototype's `manifest.json`.
- **SDK implementation:** MiraBox's C++ StreamDock Plugin SDK/template, with its source and bundled dependencies under `cpp/StreamDockCPPSDK`.
- **Plugin package format:** A Windows `.sdPlugin` directory bundle. The package contains `manifest.json`, the plugin executable named by `CodePath`/`CodePathWin`, and the referenced image assets. The local test installs this folder under `%APPDATA%\Hotspot\StreamDock\plugins\` and restarts Stream Dock. This describes the validated development install format, not a signed installer or store submission format.
- **Prototype compatibility declaration:** Windows 10 minimum and Stream Dock software 2.9 minimum, as declared in the prototype manifest. On 27 November 2026, the Hello Sonic Deck package was built, installed, loaded, and its key press behavior was confirmed by the project owner.
- **Scope of validation:** The November 27 check confirmed the plugin host/package/key-event path for the Hello Sonic Deck prototype. Since then, the current source has added PKCE sign-in, shared protected refresh-token storage, playback status polling, Play / Pause, Previous Track, Next Track, Now Playing, and Open Spotify. Those Spotify flows and controls are implemented in source, but have not yet been validated against a live Spotify account and playback device. The development package and the finished visual design for every action also still need end-to-end checking against the acceptance criteria.

These constraints must be checked early, before promising tester access. Spotify documents the Premium and development-mode restrictions in its [Web API reference](https://developer.spotify.com/documentation/web-api/reference/start-a-users-playback) and [February 2026 migration guide](https://developer.spotify.com/documentation/web-api/tutorials/february-2026-migration-guide); available permissions are listed in its [OAuth scopes reference](https://developer.spotify.com/documentation/web-api/concepts/scopes).

### Current code organization

The project-owned C++ implementation separates Stream Dock key and playback behavior (`SonicDeckAction`), OAuth callback orchestration (`SonicDeckOAuthAction`), PKCE and sign-in state (`SpotifyAuth`), Spotify API and access-token handling (`SpotifyClient`), HTTPS transport (`SpotifyHttp`), protected refresh-token storage (`SpotifyTokenStore`), shared URL and error helpers (`SpotifyHelpers`), and Now Playing text rendering (`TrackTextImageRenderer`). This organization does not change the beta feature scope or the outstanding live Spotify validation requirement. The vendored MiraBox SDK remains unchanged.

## 8. Plan for finishing by January 2027

The work is split into four stages. Each stage has a clear result so we can spot problems early and keep the January deadline realistic.

### Stage 1 — Check the basics (by November 30, 2026)

Before building every button, confirm that Sonic Deck can be made into a MiraBox Stream Dock plugin and can connect to Spotify on Windows. Get one Spotify command working and confirm that Sonic Deck can read the current playback state. Check that the project owner's Spotify developer account and the intended few testers can be added to the app.

**Progress (December 10, 2026):** The implementation now includes all five beta actions—Open Spotify, Play / Pause, Previous Track, Next Track, and Now Playing—plus PKCE sign-in, playback action inspector connect/disconnect controls backed by a shared DPAPI-protected refresh token, playback polling, and key feedback. Playback, track skip, and Open Spotify commands run through a shared background worker so slow operations do not block the SDK websocket event thread. Playback keys show their command, a working state, or concise text errors without Stream Dock alert/success indicators. Now Playing is display-only. Open Spotify has no sign-in controls, checks for an existing Spotify process before launching, and selects the main visible Spotify window. On a cold launch, it closes additional large Spotify windows created during that launch while preserving windows that were already open. SDK version 3 and the `.sdPlugin` directory bundle format are recorded above. The loader/package check is complete. Stage 1's November 30 target date has passed, but its live Spotify authorization and playback validation are still outstanding, so Stage 1 is not complete and the beta acceptance criteria have not yet been met.

**Progress (December 17, 2026):** Playback polling was shortened from two seconds to about one second, with visible playback keys still sharing the Spotify response. The updated Release build was copied into the development package and installed in the local Stream Dock plugins folder. Live Spotify authorization and playback validation remain outstanding, so Stage 1 is not complete and the beta acceptance criteria have not yet been met.

**Volume controls update (December 17, 2026):** Spotify Volume Up and Spotify Volume Down have been added to the source and development package. Each press adjusts the active Spotify device volume by 5 percentage points, clamped to 0–100. The official volume endpoint requires a Premium account; live account and device validation remains outstanding.

**Reliability implementation update (December 17, 2026):** Spotify API rate limits now honor `Retry-After` with a safe fallback; temporary network/server failures display an offline state and retry automatically; and failure boundaries cover polling, queued commands, OAuth sign-in, SDK callbacks, and WinHTTP handle cleanup. Release builds and the C++ helper and Node onboarding tests pass. Live Spotify commands, actual HTTP 429 responses, Wi-Fi interruption/recovery, and injected thread/transport failures have not been tested. Therefore acceptance criterion 6 is implemented but not yet verified end to end.

**Ready to move on when:** the plugin has connected to Spotify, sent a command, and received playback information on the target Windows setup; the Stream Dock loader/package check is already complete. The Spotify validation portion remains open.

**Why this comes first:** if Spotify access or the Stream Dock plugin format blocks the project, we need to know while there is still time to adjust the beta plan.

### Stage 2 — Build the required features (December 2026)

Finish and validate the Spotify sign-in and connection flow, the seven required actions, Now Playing information, button designs, and useful messages for errors or unavailable controls. The source implementation is in place; live-account validation and any fixes it surfaces remain. Do not add the deferred features from Section 6 during this stage.

**Ready to move on when:** every required action in Section 3 works on the target setup, including its normal display and its unavailable or error display.

### Stage 3 — Prepare the beta (early January 2027)

Create an installable beta version. Check that a fresh installation works, work through the acceptance criteria in Section 5, fix problems that prevent the beta from working, and finish the setup and troubleshooting instructions.

**Ready to move on when:** the required features pass the acceptance criteria and a tester can install and set up the plugin using the instructions.

### Stage 4 — Share the beta (by January 31, 2027)

Package the beta with a version number, release notes, and setup instructions. Share it with the project owner and a few testers who have been added to the Spotify developer app.

**What we can commit to:** preparing a working beta for the project owner and up to four permitted testers by the deadline. Public availability and MiraBox store submission are future decisions, after Spotify's access limits and the beta results are understood.

## 9. Definition of success

The beta succeeds if the project owner and up to four testers can install the plugin, connect eligible Spotify accounts, control active Spotify playback from Stream Dock, identify the current track, and understand when a command is unavailable. The beta is versioned and documented so it can be updated as issues are found. Public availability and store distribution are not goals for this milestone.

## 10. Terminology

**MiraBox Stream Dock** refers to the software and customizable buttons the plugin is designed for. Sonic Deck sends playback commands to the user's active Spotify device; Spotify remains responsible for playing and streaming audio. This project does not promise compatibility with Elgato Stream Deck or other button-controller platforms.
