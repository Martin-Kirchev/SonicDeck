Sonic Deck is a Windows plugin for MiraBox Stream Dock, a program for customizing Stream Dock keys. The current implementation includes Spotify sign-in and playback controls; validation against a live Spotify account is still outstanding. The January 2027 beta scope is defined in the [product specification](Sonic%20Deck%20Product%20Specification.md).

Sonic Deck's purpose is to control Spotify from customizable Stream Dock buttons.

The current beta actions are:

* open Spotify
* play/pause song in Spotify
* change song to previous/next in Spotify
* show information about current song (song name, artist)

* connect to or disconnect from the shared Spotify account through a key inspector

These longer-term ideas are deferred from the January 2027 beta:

* change volume up/down/mute in Spotify, subject to Spotify API support or separate Windows audio-control work
* show information about current song (art)
* show current song time (song progress)
* turn on/off shuffle/repeat
* start a chosen album
* change song device


The end product should:

* include at least all of the listed must have shortcuts
* include a design for all of the available shortcut (dynamic if relevant for the shortcut)
* be able to be updated and modified (for updates and bug fixes)
* be downloadable for anyone from the MiraBox plugin store (if access policies and store requirements permit)

The January 2027 beta scope is narrower than this vision; see [Sonic Deck Product Specification](Sonic%20Deck%20Product%20Specification.md) for its committed actions, deferred features, and validated prototype SDK/package details.

## Current implementation note

The current C++ implementation separates Stream Dock key behavior, OAuth callback handling, Spotify API and token handling, HTTP transport, protected token storage, shared URL helpers, and Now Playing image rendering into project modules. Rate-limit cooldowns, outage status and recovery, guarded worker/callback exception boundaries, and automatic HTTP/socket resource cleanup are also implemented. The C++ release build and automated helper/onboarding checks pass, while live Spotify, Wi-Fi recovery, real rate-limit responses, and injected failure validation remain outstanding as described in the product specification.
