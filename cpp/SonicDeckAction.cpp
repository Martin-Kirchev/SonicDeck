#include "SonicDeckAction.h"
#include "SpotifyAuth.h"
#include "SpotifyClient.h"
#include "SpotifyHttp.h"
#include "SpotifyHelpers.h"
#include "TrackTextImageRenderer.h"

#include "StreamDockCPPSDK/StreamDockSDK/HSDLogger.h"
#include <windows.h>
#include <atomic>
#include <chrono>
#include <mutex>
#include <shellapi.h>
#include <stdexcept>
#include <thread>
#include <tlhelp32.h>

namespace {

constexpr LONG MIN_SPOTIFY_WINDOW_WIDTH = 220;

constexpr LONG MIN_SPOTIFY_WINDOW_HEIGHT = 160;

std::mutex spotifyLaunchMutex;

std::chrono::steady_clock::time_point lastSpotifyLaunchRequestAt{};

bool isSpotifyProcessRunning() {

    HANDLE processSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);

    if (processSnapshot == INVALID_HANDLE_VALUE)
        return false;
    PROCESSENTRY32W processEntry{};

    processEntry.dwSize = sizeof(processEntry);

    bool spotifyProcessFound = false;

    if (Process32FirstW(processSnapshot, &processEntry)) {

        do {

            if (_wcsicmp(processEntry.szExeFile, L"Spotify.exe") == 0) {

                spotifyProcessFound = true;

                break;
            }

        } while (Process32NextW(processSnapshot, &processEntry));

    }
    CloseHandle(processSnapshot);

    return spotifyProcessFound;
}

HWND findSpotifyWindow() {

    struct WindowSearch {

        HWND spotifyWindowHandle = nullptr;

        long long largestWindowArea = 0;

    } spotifyWindowSearch;

    EnumWindows(
        [](HWND enumeratedWindow, LPARAM windowSearchContext) -> BOOL {

            if (!IsWindowVisible(enumeratedWindow))
                return TRUE;

            RECT windowRectangle{};

            if (!GetWindowRect(enumeratedWindow, &windowRectangle))
                return TRUE;

            const LONG windowWidth = windowRectangle.right - windowRectangle.left;

            const LONG windowHeight = windowRectangle.bottom - windowRectangle.top;

            if (windowWidth < MIN_SPOTIFY_WINDOW_WIDTH ||
                windowHeight < MIN_SPOTIFY_WINDOW_HEIGHT)
                return TRUE;

            DWORD spotifyProcessId = 0;

            GetWindowThreadProcessId(enumeratedWindow, &spotifyProcessId);

            HANDLE spotifyProcess =
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, spotifyProcessId);

            if (!spotifyProcess)
                return TRUE;
            wchar_t spotifyExecutablePath[MAX_PATH]{};

            DWORD executablePathLength = MAX_PATH;

            const bool spotifyExecutableFound =
                QueryFullProcessImageNameW(spotifyProcess, 0, spotifyExecutablePath,
                                           &executablePathLength) != FALSE;

            CloseHandle(spotifyProcess);

            if (!spotifyExecutableFound || _wcsicmp(wcsrchr(spotifyExecutablePath, L'\\')
                                                        ? wcsrchr(spotifyExecutablePath, L'\\') + 1
                                                        : spotifyExecutablePath,
                                                    L"Spotify.exe") != 0 ||
                GetWindow(enumeratedWindow, GW_OWNER))
                return TRUE;
            auto* windowSearchResult = reinterpret_cast<WindowSearch*>(windowSearchContext);

            const long long windowArea = static_cast<long long>(windowWidth) * windowHeight;

            if (windowArea <= windowSearchResult->largestWindowArea)
                return TRUE;

            windowSearchResult->spotifyWindowHandle = enumeratedWindow;

            windowSearchResult->largestWindowArea = windowArea;

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&spotifyWindowSearch));

    return spotifyWindowSearch.spotifyWindowHandle;
}

void bringSpotifyWindowToFront(HWND spotifyWindowHandle) {

    if (!spotifyWindowHandle)
        return;
    DWORD spotifyProcessId = 0;

    const DWORD spotifyThreadId = GetWindowThreadProcessId(spotifyWindowHandle, &spotifyProcessId);

    const DWORD currentThreadId = GetCurrentThreadId();

    MSG threadMessage{};

    PeekMessageW(&threadMessage, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    const bool inputThreadsAttached =
        spotifyThreadId != currentThreadId &&
        AttachThreadInput(currentThreadId, spotifyThreadId, TRUE) != FALSE;

    if (spotifyProcessId != 0)
        AllowSetForegroundWindow(spotifyProcessId);

    ShowWindowAsync(spotifyWindowHandle, SW_RESTORE);

    SetWindowPos(spotifyWindowHandle, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);

    BringWindowToTop(spotifyWindowHandle);

    SetForegroundWindow(spotifyWindowHandle);

    SetActiveWindow(spotifyWindowHandle);

    SetFocus(spotifyWindowHandle);

    SetWindowPos(spotifyWindowHandle, HWND_NOTOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);

    if (inputThreadsAttached)
        AttachThreadInput(currentThreadId, spotifyThreadId, FALSE);

}

} // namespace

SonicDeckAction::SonicDeckAction(HSDConnectionManager* connectionManager,
                                 const std::string& actionId, const std::string& actionContext,
                                 bool shouldShowTrack, bool isTrackSkipAction,
                                 bool isPreviousTrackAction, bool shouldLaunchSpotify)
    : HSDAction(connectionManager, actionId, actionContext), trackDisplayEnabled(shouldShowTrack),
      isTrackSkipAction(isTrackSkipAction), isPreviousTrackAction(isPreviousTrackAction),
      isOpenSpotifyAction(shouldLaunchSpotify) {

    startCommandWorker();

}

SonicDeckAction::~SonicDeckAction() {

    stopPollingThread();

    stopCommandWorker();

}

std::string SonicDeckAction::getSpotifyClientId() {

    return SpotifyAuth::clientId();
}

void SonicDeckAction::WillAppear(const nlohmann::json&) {

    lastDisplayedPlaybackState = -1;

    startPlaybackPolling();

}

void SonicDeckAction::DidReceiveSettings(const nlohmann::json&) {

}

void SonicDeckAction::SendToPlugin(const nlohmann::json& actionPayload) {

    const auto pluginEventName = actionPayload.value("event", std::string{});

    if (pluginEventName == "status") {

        const bool isSignInInProgress = SpotifyAuth::isSignInInProgress();

        const bool isSpotifyConnected = !SpotifyClient::loadToken().empty();

        const std::string authStatusMessage = isSignInInProgress ? "Spotify sign-in is in progress…"
                                              : isSpotifyConnected ? "Spotify is connected."
                                                                   : getSpotifyAuthStatus();

        SendToPropertyInspector({{"status", authStatusMessage},
                                 {"connected", isSpotifyConnected},
                                 {"connecting", isSignInInProgress}});

        return;
    }
    if (pluginEventName == "disconnect") {

        SpotifyAuth::cancelSignIn();

        try {

            SpotifyClient::deleteToken();

            SpotifyClient::invalidatePlaybackCache();

            setSpotifyAuthStatus("Spotify disconnected.");

            SendToPropertyInspector({{"status", getSpotifyAuthStatus()},
                                     {"connected", false},
                                     {"connecting", SpotifyAuth::isSignInInProgress()}});

        } catch (const std::exception&) {

            SpotifyClient::invalidatePlaybackCache();

            setSpotifyAuthStatus("Could not disconnect Spotify. Please try again.");

            SendToPropertyInspector({{"status", getSpotifyAuthStatus()},
                                     {"connected", !SpotifyClient::loadToken().empty()},
                                     {"connecting", SpotifyAuth::isSignInInProgress()}});

        }
        return;
    }
    if (pluginEventName == "connect")
        connectSpotify();

}

void SonicDeckAction::setSpotifyAuthStatus(const std::string& statusMessage) {

    SpotifyAuth::setStatus(statusMessage);

}

std::string SonicDeckAction::getSpotifyAuthStatus() {

    return SpotifyAuth::getStatus();

}

std::string SonicDeckAction::getPrimaryCommandTitle() const {

    if (trackDisplayEnabled)
        return "Now Playing";
    if (isTrackSkipAction)
        return isPreviousTrackAction ? "Previous Track" : "Next Track";
    return lastDisplayedPlaybackState.load() == 1 ? "Pause" : "Play";

}

void SonicDeckAction::stopPollingThread() {

    shouldStopPolling = true;

    if (playbackPollingThread.joinable())
        playbackPollingThread.join();

}

void SonicDeckAction::startCommandWorker() {

    commandWorkerThread = std::thread(&SonicDeckAction::processPlaybackCommands, this);

}

void SonicDeckAction::stopCommandWorker() {

    {
        std::lock_guard commandLock(commandMutex);

        commandWorkerStopping = true;

    }
    commandCondition.notify_one();

    if (commandWorkerThread.joinable())
        commandWorkerThread.join();

}

void SonicDeckAction::queuePlaybackCommand(bool isTrackCommand) {

    {
        std::lock_guard commandLock(commandMutex);

        if (commandWorkerStopping)
            return;

        if (isTrackCommand)
            trackCommandPending = true;

        else
            playbackCommandPending = true;

    }
    commandCondition.notify_one();

}

void SonicDeckAction::processPlaybackCommands() {

    while (true) {

        bool shouldRunTrackCommand = false;

        {
            std::unique_lock commandLock(commandMutex);

            commandCondition.wait(commandLock, [this]() {

                return commandWorkerStopping || playbackCommandPending || trackCommandPending;

            });

            if (commandWorkerStopping)
                return;

            shouldRunTrackCommand = trackCommandPending;

            trackCommandPending = false;

            if (!shouldRunTrackCommand)
                playbackCommandPending = false;

        }

        if (shouldRunTrackCommand)
            skipToAdjacentTrack();

        else
            togglePlayback();

    }

}

void SonicDeckAction::startPlaybackPolling() {

    stopPollingThread();

    if (isOpenSpotifyAction) {

        SetState(0);

        SetTitle("Open Spotify");

        return;
    }

    shouldStopPolling = false;

    if (trackDisplayEnabled) {

        if (SpotifyClient::loadToken().empty())
            setTrackStatusDisplay("Sign in to Spotify");

        else {

            SetState(0);

            SetTitle(getPrimaryCommandTitle());

        }

    }

    else if (isTrackSkipAction) {

        SetState(0);

        lastDisplayedPlaybackState = 0;

        SetTitle(SpotifyClient::loadToken().empty() ? "Sign in to Spotify"
                                                   : getPrimaryCommandTitle());

    } else {

        SetState(0);

        lastDisplayedPlaybackState = 0;

        SetTitle(SpotifyClient::loadToken().empty() ? "Sign in to Spotify"
                                                   : getPrimaryCommandTitle());

    }
    playbackPollingThread = std::thread([this]() {

        while (!shouldStopPolling) {

            if (!isActionBusy.load()) {

                std::unique_lock playbackRequestLock(playbackRequestMutex, std::try_to_lock);

                const auto spotifyClientId = getSpotifyClientId();

                if (playbackRequestLock.owns_lock() && !SpotifyClient::loadToken().empty() &&
                    !isActionBusy.load()) {

                    try {

                        const auto playbackResponse = SpotifyClient::getCurrentPlayback(spotifyClientId);

                        if (!shouldStopPolling && !isActionBusy.load()) {

                            if (playbackResponse.statusCode == 204) {

                                if (trackDisplayEnabled)
                                    setTrackStatusDisplay("No active device");

                                else {

                                    if (!isTrackSkipAction)
                                        SetState(0);

                                    SetTitle("No active device");

                                }

                            } else if (playbackResponse.statusCode == 200) {

                                const auto playback =
                                    nlohmann::json::parse(playbackResponse.responseBody);

                                const bool isPlaying = playback.value("is_playing", false);

                                const bool hasContext =
                                    !playback.value("item", nlohmann::json()).is_null() ||
                                    !playback.value("context", nlohmann::json()).is_null();

                                if (trackDisplayEnabled)
                                    setTrackDisplay(playback);

                                else if (!isTrackSkipAction) {

                                    if (!isPlaying && !hasContext)
                                        setNoPlaybackDisplay();

                                    else
                                        setPlaybackDisplay(isPlaying);

                                } else if (!shouldPreserveCommandError) {

                                    SetTitle(getPrimaryCommandTitle());

                                }
                            } else {

                                const auto errorLabel = SpotifyHelpers::createSpotifyErrorLabel(
                                    playbackResponse.statusCode);

                                if (trackDisplayEnabled)
                                    setTrackStatusDisplay(errorLabel);

                                else
                                    SetTitle(errorLabel);

                            }

                        }
                    } catch (const std::exception& error) {

                        if (!shouldStopPolling && !isActionBusy.load()) {

                            const auto errorLabel =
                                SpotifyHelpers::createSpotifyExceptionLabel(error.what());

                            if (trackDisplayEnabled)
                                setTrackStatusDisplay(errorLabel);

                            else
                                SetTitle(errorLabel);

                        }

                    }
                } else if (playbackRequestLock.owns_lock() && SpotifyClient::loadToken().empty() &&
                           !isActionBusy.load()) {

                    if (trackDisplayEnabled)
                        setTrackStatusDisplay("Sign in to Spotify");

                    else
                        SetTitle("Sign in to Spotify");

                }

            }
            for (int pollDelayIteration = 0; pollDelayIteration < 20 && !shouldStopPolling;

                 ++pollDelayIteration) {

                std::this_thread::sleep_for(std::chrono::milliseconds(100));

            }

        }
    });

}

void SonicDeckAction::WillDisAppear(const nlohmann::json&) {

    stopPollingThread();

}

void SonicDeckAction::KeyUp(const nlohmann::json&) {

    if (isOpenSpotifyAction) {

        launchSpotify();

        return;
    }
    if (trackDisplayEnabled)
        return;
    if (SpotifyAuth::isSignInInProgress()) {

        SetTitle("Sign in to Spotify");

        return;

    }
    if (SpotifyClient::loadToken().empty()) {

        SetTitle("Sign in to Spotify");

        return;
    }
    queuePlaybackCommand(isTrackSkipAction);

}

void SonicDeckAction::launchSpotify() {

    std::lock_guard launchLock(spotifyLaunchMutex);

    SetTitle("Opening Spotify…");

    const HWND spotifyWindowHandle = findSpotifyWindow();

    if (spotifyWindowHandle) {

        bringSpotifyWindowToFront(spotifyWindowHandle);

        SetTitle("Open Spotify");

        return;
    }
    const auto currentTime = std::chrono::steady_clock::now();

    const bool launchRequestWasRecent =
        lastSpotifyLaunchRequestAt.time_since_epoch().count() > 0 &&
        currentTime - lastSpotifyLaunchRequestAt < std::chrono::seconds(5);

    if (!isSpotifyProcessRunning() && !launchRequestWasRecent) {

        const auto shellResult = ShellExecuteW(nullptr, L"open", L"spotify:", nullptr, nullptr,
                                               SW_SHOWNORMAL);

        if (reinterpret_cast<INT_PTR>(shellResult) <= 32) {

            SetTitle("Could not open Spotify");

            return;

        }

        lastSpotifyLaunchRequestAt = std::chrono::steady_clock::now();

    }

    for (int windowSearchAttempt = 0; windowSearchAttempt < 30; ++windowSearchAttempt) {

        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        const HWND launchedSpotifyWindowHandle = findSpotifyWindow();

        if (launchedSpotifyWindowHandle) {

            bringSpotifyWindowToFront(launchedSpotifyWindowHandle);

            SetTitle("Open Spotify");

            return;
        }

    }

    const bool launchRequestIsRecent =
        lastSpotifyLaunchRequestAt.time_since_epoch().count() > 0 &&
        std::chrono::steady_clock::now() - lastSpotifyLaunchRequestAt < std::chrono::seconds(5);

    SetTitle(isSpotifyProcessRunning() || launchRequestIsRecent ? "Spotify is starting…"
                                                               : "Spotify did not open");

}

void SonicDeckAction::skipToAdjacentTrack() {

    if (isActionBusy.exchange(true))
        return;
    shouldPreserveCommandError = false;
    SetTitle("Working…");

    std::lock_guard playbackRequestLock(playbackRequestMutex);

    const auto currentTime = std::chrono::steady_clock::now();

    if (lastTrackSkipAt.time_since_epoch().count() > 0 &&
        currentTime - lastTrackSkipAt < std::chrono::milliseconds(750)) {

        isActionBusy = false;

        SetTitle(getPrimaryCommandTitle());

        return;
    }
    lastTrackSkipAt = currentTime;

    try {

        const auto accessToken = SpotifyClient::getAccessToken(getSpotifyClientId());

        const auto trackChangeResponse = SpotifyHttp::sendRequest(
            L"api.spotify.com",
            isPreviousTrackAction ? L"/v1/me/player/previous" : L"/v1/me/player/next", L"POST",
            accessToken, {});

        SpotifyClient::invalidatePlaybackCache();

        if (trackChangeResponse.statusCode < 200 || trackChangeResponse.statusCode >= 300) {

            shouldPreserveCommandError = true;

            SetTitle(SpotifyHelpers::createSpotifyErrorLabel(trackChangeResponse.statusCode));

            HSDLogger::LogMessage("Spotify track change request failed.");

        } else {

            SetTitle(getPrimaryCommandTitle());

        }
    } catch (const std::exception& error) {

        shouldPreserveCommandError = true;

        SetTitle(SpotifyHelpers::createSpotifyExceptionLabel(error.what()));

        HSDLogger::LogMessage("Spotify track change request failed.");

    }
    isActionBusy = false;

}

void SonicDeckAction::setPlaybackDisplay(bool isPlaying) {

    // State 0 shows the play glyph (paused); state 1 shows pause bars (playing).
    const int nextPlaybackState = isPlaying ? 1 : 0;

    const int previousPlaybackState = lastDisplayedPlaybackState.exchange(nextPlaybackState);

    if (previousPlaybackState != nextPlaybackState)
        SetState(nextPlaybackState);

    if (!shouldPreserveCommandError)
        SetTitle(getPrimaryCommandTitle());

}

void SonicDeckAction::setNoPlaybackDisplay() {

    const int previousPlaybackState = lastDisplayedPlaybackState.exchange(0);

    if (previousPlaybackState != 0)
        SetState(0);

    if (!shouldPreserveCommandError)
        SetTitle(getPrimaryCommandTitle());

}

void SonicDeckAction::setTrackStatusDisplay(const std::string& statusMessage) {

    if (displayedTrackTitle == statusMessage && displayedArtistNames.empty()) {

        SetTitle(statusMessage);

        return;
    }
    displayedTrackTitle = statusMessage;

    displayedArtistNames.clear();

    SetState(0);

    SetTitle(statusMessage);

}

void SonicDeckAction::setTrackDisplay(const nlohmann::json& playbackSnapshot) {

    const auto trackItem = playbackSnapshot.value("item", nlohmann::json());

    if (trackItem.is_null() || !trackItem.is_object()) {

        setTrackStatusDisplay("No track playing");

        return;
    }
    const auto trackTitle = trackItem.value("name", std::string{});

    std::string artistNames;

    const auto trackArtistList = trackItem.value("artists", nlohmann::json::array());

    if (trackArtistList.is_array())
        for (const auto& artistObject : trackArtistList) {

            if (!artistObject.is_object())
                continue;

            const auto artistName = artistObject.value("name", std::string{});

            if (artistName.empty())
                continue;

            if (!artistNames.empty())
                artistNames += ", ";

            artistNames += artistName;

        }
    if (trackTitle.empty()) {

        setTrackStatusDisplay("No track playing");

        return;
    }
    setTrackTextDisplay(trackTitle, artistNames);

}

void SonicDeckAction::setTrackTextDisplay(const std::string& trackTitle,
                                          const std::string& artistNames) {

    if (displayedTrackTitle == trackTitle && displayedArtistNames == artistNames) {

        SetTitle(getPrimaryCommandTitle());

        return;
    }
    displayedTrackTitle = trackTitle;

    displayedArtistNames = artistNames;

    try {

        SetImage(TrackTextImageRenderer::createTrackTextImage(trackTitle, artistNames));

        SetTitle(getPrimaryCommandTitle());

    } catch (const std::exception&) {

        SetTitle(trackTitle + (artistNames.empty() ? std::string{} : "\n" + artistNames));

        HSDLogger::LogMessage("Could not render Spotify track information.");

    }

}

void SonicDeckAction::togglePlayback() {

    if (trackDisplayEnabled)
        return;
    const auto spotifyClientId = getSpotifyClientId();

    if (spotifyClientId.empty()) {

        SetTitle("Set Client ID");

        return;
    }
    if (isActionBusy.exchange(true))
        return;
    shouldPreserveCommandError = false;
    SetTitle("Working…");

    std::lock_guard playbackRequestLock(playbackRequestMutex);

    bool shouldPlaybackBeActive = false;

    std::string accessToken;

    auto resumeWithoutSnapshot = [this, &accessToken]() {

        // If Spotify has a remembered playback context, this resumes it even
        // when GET /me/player currently has no snapshot.
        const auto resumeResponse =
            SpotifyHttp::sendRequest(L"api.spotify.com", L"/v1/me/player/play", L"PUT", accessToken, {});

        SpotifyClient::invalidatePlaybackCache();

        if (resumeResponse.statusCode == 204)
            setPlaybackDisplay(true);

        else
            throw std::runtime_error("Spotify could not start playback (HTTP " +
                                     std::to_string(resumeResponse.statusCode) + ")");

    };

    try {

        accessToken = SpotifyClient::getAccessToken(spotifyClientId);

        const auto playbackResponse =
            SpotifyHttp::sendRequest(L"api.spotify.com", L"/v1/me/player", L"GET", accessToken, {});

        if (playbackResponse.statusCode == 204) {

            resumeWithoutSnapshot();

            isActionBusy = false;

            return;
        }
        if (playbackResponse.statusCode != 200) {

            throw std::runtime_error("Could not read Spotify playback (HTTP " +
                                     std::to_string(playbackResponse.statusCode) + ")");

        }

        const auto playbackSnapshot = nlohmann::json::parse(playbackResponse.responseBody);

        const bool isCurrentlyPlaying = playbackSnapshot.value("is_playing", false);

        const bool hasPlaybackContext =
            !playbackSnapshot.value("item", nlohmann::json()).is_null() ||
            !playbackSnapshot.value("context", nlohmann::json()).is_null();

        if (!isCurrentlyPlaying && !hasPlaybackContext) {

            resumeWithoutSnapshot();

            isActionBusy = false;

            return;
        }
        shouldPlaybackBeActive = !isCurrentlyPlaying;

        try {

            const auto playbackCommandResponse = SpotifyHttp::sendRequest(
                L"api.spotify.com",
                shouldPlaybackBeActive ? L"/v1/me/player/play" : L"/v1/me/player/pause", L"PUT",
                accessToken, {});

            SpotifyClient::invalidatePlaybackCache();

            if (playbackCommandResponse.statusCode != 204) {

                throw std::runtime_error("Spotify playback command returned HTTP " +
                                         std::to_string(playbackCommandResponse.statusCode));

            }
            setPlaybackDisplay(shouldPlaybackBeActive);

        } catch (const std::exception& commandError) {

            SpotifyClient::invalidatePlaybackCache();

            // A timeout can happen after Spotify has already applied the command.
            // Read state once before showing an error so a lost response does not
            // leave a false warning on a key whose playback actually changed.
            bool playbackMatchesRequestedState = false;

            for (int confirmationAttempt = 0;

                 confirmationAttempt < 3 && !playbackMatchesRequestedState; ++confirmationAttempt) {

                if (confirmationAttempt > 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));

                try {

                    const auto confirmedPlaybackResponse = SpotifyHttp::sendRequest(
                        L"api.spotify.com", L"/v1/me/player", L"GET", accessToken, {});

                    playbackMatchesRequestedState =
                        confirmedPlaybackResponse.statusCode == 200
                            ? nlohmann::json::parse(confirmedPlaybackResponse.responseBody)
                                      .value("is_playing", false) == shouldPlaybackBeActive
                            : confirmedPlaybackResponse.statusCode == 204 &&
                                  !shouldPlaybackBeActive;

                } catch (const std::exception&) {

                    // Preserve the original command error if confirmation also fails.

                }

            }
            if (playbackMatchesRequestedState)
                setPlaybackDisplay(shouldPlaybackBeActive);

            else
                throw std::runtime_error(commandError.what());

        }
    } catch (const std::exception& e) {

        const std::string errorMessage = e.what();

        const std::string playbackErrorTitle =
            SpotifyHelpers::createSpotifyExceptionLabel(errorMessage);

        shouldPreserveCommandError = true;

        SetTitle(playbackErrorTitle);

        // Never send exception text to the host logger; keep diagnostics
        // credential-free.
        HSDLogger::LogMessage("Spotify playback request failed.");

    }
    isActionBusy = false;

}
