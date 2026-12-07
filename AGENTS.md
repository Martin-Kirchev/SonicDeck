# AGENTS.md

## Project Overview

- Sonic Deck is a plugin for MiraBox Stream Dock, a program for customizing Stream Dock keys.
- Sonic Deck's main purpose is to control the Spotify app on your machine with a set of buttons, that can be accessed directly from the Stream Deck as a shortcut.

## Project Features

- The plugin sends playback requests to Spotify’s Web API for the user’s active device; Spotify handles the audio.

- Sonic Deck provides Spotify Play / Pause action.
- Sonic Deck provides Spotify Now Playing action.
- Sonic Deck provides Spotify Next / Previous action.
- Sonic Deck provides Spotify open action.

## Environment

- **Primary language:** C++ 20
- **Platform:** Windows 10 or newer
- **Plugin host:** MiraBox Stream Dock software 2.9 or newer
- **Plugin SDK:** MiraBox StreamDock Plugin SDK, SDK version 3
- **Build system:** CMake 3.25 or newer
- **Compiler:** Visual Studio 2022 or newer with the C++ desktop workload, MSVC, and a Windows SDK
- **Test tooling:** Node.js for the JavaScript tests

## Project Structure

- `AGENTS.md` — Project-specific instructions and conventions.
- `README.md` — Project overview and current status.
- `Sonic Deck Product Specification.md` — Beta scope, requirements, and acceptance criteria.
- `Sonic Deck Idea.md` — Original product vision and deferred ideas.

- `cpp/` — C++20 plugin and CMake project.
  - `CMakeLists.txt` — Plugin build and C++ helper test configuration.
  - `SonicDeckAction.cpp/.h` — Stream Dock actions, playback polling, and key feedback.
  - `SonicDeckOAuthAction.cpp` — Spotify sign-in callback handling.
  - `SpotifyAuth.cpp/.h` — PKCE and shared sign-in state.
  - `SpotifyClient.cpp/.h` — Spotify API calls and access-token handling.
  - `SpotifyHttp.cpp/.h` — HTTP transport.
  - `SpotifyTokenStore.cpp/.h` — Protected refresh-token storage.
  - `SpotifyHelpers.cpp/.h` — URL, callback, and error-label helpers.
  - `TrackTextImageRenderer.cpp/.h` — Now Playing text rendering.
  - `SonicDeckPlugin.cpp/.h`, `main.cpp` — Action registration and plugin entry point.
  - `StreamDockCPPSDK/` — Vendored MiraBox SDK; do not modify during normal project work.
  - `build/` — Generated build output.

- `com.sonicdeck.streamdock.sonicdeck.sdPlugin/` — Installable development plugin package.
  - `manifest.json` — Action declarations and plugin metadata.
  - `sonicdeck-inspector.html`, `en.json` — Connection inspector and localization.
  - `images/` — Plugin and action artwork.
  - `README.md` — Local build, install, and manual testing instructions.

- `tests/` — Automated tests.
  - `spotify-onboarding.test.cjs` — Node.js test for the manifest and connection inspector.
  - `spotify-helpers.test.cpp` — C++ helper test, configured through CMake/CTest.

## Important paths:

- **Developer PowerShell for VS path:** D:\VS\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe

## Important:

- Never change AGENTS.md without asking first (bold the permission message).
- Always check for a relevant skill before executing a prompt on your own.
- After each change change to the plugin code, run tests.
- After a medium or a major change to the code, prompt the user to create a git commit on a separate paragraph.
- After a medium or a major change to the code, prompt the user to update the project documents (specification/idea/README) that describe the projects current status on a separate paragraph.

## Code Conventions

- Treat `cpp/StreamDockCPPSDK` as vendored third-party code. Do not edit, reformat, rename, or remove files there during normal project work. If an SDK change is essential, keep it narrowly scoped and document the reason and affected files.

- Always follow this C++ naming convention:

    - Class names must be nouns and follow PascalCase (e.g., StudentRecord).
    - Function names must describe actions and use camelCase (e.g., calculateSum).
    - Variable names must be meaningful and descriptive rather than generic.
    - Constants must be written in UPPER_CASE with underscores (e.g., MAX_SIZE).

- Always write code that will be easy to read, review and debug.

## Code Style

- Follow the example style for code spacing when writing code

Bad Example:

```C++
string my_function(const string some_parameter) {
    if (someParameter == "value") {
        // some code
        return "found";
    } 
    // some code
    return "missing";
}
```

Corrected Example:

```C++
string myFunction(const string someParameter) {

    if (someParameter == "value") {

        // some code

        return "found";
    }
    
    // some code

    return "missing";
}
```

## Security

- Never log, print, or persist Spotify access tokens, refresh tokens, authorization codes, client secrets, or authorization headers. This applies to console output, files, telemetry, test snapshots, and error messages. Log only safe details such as the operation, status code, and a redacted error message.
