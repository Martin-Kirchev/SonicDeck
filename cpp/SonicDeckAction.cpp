#include "SonicDeckAction.h"
#include "SpotifyAuth.h"
#include "SpotifyClient.h"
#include "SpotifyHttp.h"
#include "SpotifyHelpers.h"
#include "TrackTextImageRenderer.h"

#include "StreamDockCPPSDK/StreamDockSDK/HSDLogger.h"
#include <windows.h>
#include <atomic>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <shellapi.h>
#include <stdexcept>
#include <string>
#include <thread>
#include <tlhelp32.h>
#include <vector>

namespace {

constexpr LONG MIN_SPOTIFY_WINDOW_WIDTH = 220;

constexpr LONG MIN_SPOTIFY_WINDOW_HEIGHT = 160;

std::mutex spotifyLaunchMutex;

std::chrono::steady_clock::time_point lastSpotifyLaunchRequestAt{};

class PlaybackCommandExecutor {

  public:
    PlaybackCommandExecutor()
        : commandThread([this]() {

              try {

                  processCommands();

              } catch (...) {

                  try {

                      HSDLogger::LogMessage("Spotify command worker stopped unexpectedly.");

                  } catch (...) {

                  }

              }

          }) {

    }

    ~PlaybackCommandExecutor() {

        {
            std::lock_guard queueLock(queueMutex);

            shouldStop = true;

        }
        commandCondition.notify_one();

        if (commandThread.joinable())
            commandThread.join();

    }

    void submit(std::function<void()> command) {

        {
            std::lock_guard queueLock(queueMutex);

            commandQueue.push_back(std::move(command));

        }
        commandCondition.notify_one();

    }

  private:
    std::condition_variable commandCondition;

    std::deque<std::function<void()>> commandQueue;

    std::mutex queueMutex;

    bool shouldStop = false;

    std::thread commandThread;

    void processCommands() {

        while (true) {

            std::function<void()> command;

            {
                std::unique_lock queueLock(queueMutex);

                commandCondition.wait(queueLock, [this]() {

                    return shouldStop || !commandQueue.empty();

                });

                if (shouldStop && commandQueue.empty())
                    return;

                command = std::move(commandQueue.front());

                commandQueue.pop_front();

            }

            try {

                command();

            } catch (const std::exception&) {

                try {

                    HSDLogger::LogMessage("Queued Spotify command failed.");

                } catch (...) {

                }

            } catch (...) {

                try {

                    HSDLogger::LogMessage("Queued Spotify command failed.");

                } catch (...) {

                }

            }

        }

    }
};

PlaybackCommandExecutor& getPlaybackCommandExecutor() {

    static PlaybackCommandExecutor playbackCommandExecutor;

    return playbackCommandExecutor;

}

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

        int windowPriority = -1;

        long long largestWindowArea = 0;

    } spotifyWindowSearch;

    EnumWindows(
        [](HWND enumeratedWindow, LPARAM windowSearchContext) -> BOOL {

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
                                                    L"Spotify.exe") != 0)
                return TRUE;
            auto* windowSearchResult = reinterpret_cast<WindowSearch*>(windowSearchContext);

            const bool windowIsVisible = IsWindowVisible(enumeratedWindow) != FALSE;

            const bool windowIsOwned = GetWindow(enumeratedWindow, GW_OWNER) != nullptr;

            const int candidateWindowPriority = windowIsVisible ? (windowIsOwned ? 2 : 3)
                                                                 : (windowIsOwned ? 0 : 1);

            const long long windowArea = static_cast<long long>(windowWidth) * windowHeight;

            if (candidateWindowPriority < windowSearchResult->windowPriority ||
                (candidateWindowPriority == windowSearchResult->windowPriority &&
                 windowArea <= windowSearchResult->largestWindowArea))
                return TRUE;

            windowSearchResult->spotifyWindowHandle = enumeratedWindow;

            windowSearchResult->windowPriority = candidateWindowPriority;

            windowSearchResult->largestWindowArea = windowArea;

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&spotifyWindowSearch));

    return spotifyWindowSearch.spotifyWindowHandle;
}

std::vector<HWND> getSpotifyWindows() {

    std::vector<HWND> spotifyWindowHandles;

    EnumWindows(
        [](HWND enumeratedWindow, LPARAM windowHandlesContext) -> BOOL {

            RECT windowRectangle{};

            if (!GetWindowRect(enumeratedWindow, &windowRectangle))
                return TRUE;

            if (windowRectangle.right - windowRectangle.left < MIN_SPOTIFY_WINDOW_WIDTH ||
                windowRectangle.bottom - windowRectangle.top < MIN_SPOTIFY_WINDOW_HEIGHT)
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

            if (!spotifyExecutableFound)
                return TRUE;

            const wchar_t* executableName = wcsrchr(spotifyExecutablePath, L'\\');

            if (_wcsicmp(executableName ? executableName + 1 : spotifyExecutablePath,
                         L"Spotify.exe") != 0)
                return TRUE;

            auto* spotifyWindowHandles = reinterpret_cast<std::vector<HWND>*>(windowHandlesContext);

            spotifyWindowHandles->push_back(enumeratedWindow);

            return TRUE;
        },
        reinterpret_cast<LPARAM>(&spotifyWindowHandles));

    return spotifyWindowHandles;

}

void closeNewSpotifyWindows(const std::vector<HWND>& existingWindowHandles,
                            HWND windowToKeep) {

    for (const HWND spotifyWindowHandle : getSpotifyWindows()) {

        if (spotifyWindowHandle != windowToKeep &&
            std::find(existingWindowHandles.begin(), existingWindowHandles.end(),
                      spotifyWindowHandle) == existingWindowHandles.end())
            PostMessageW(spotifyWindowHandle, WM_CLOSE, 0, 0);

    }

}

bool bringSpotifyWindowToFront(HWND spotifyWindowHandle) {

    if (!spotifyWindowHandle)
        return false;

    const DWORD spotifyThreadId = GetWindowThreadProcessId(spotifyWindowHandle, nullptr);

    const DWORD currentThreadId = GetCurrentThreadId();

    const HWND currentForegroundWindow = GetForegroundWindow();

    const DWORD foregroundThreadId = currentForegroundWindow
                                         ? GetWindowThreadProcessId(currentForegroundWindow, nullptr)
                                         : 0;

    bool foregroundInputAttached = false;

    bool spotifyInputAttached = false;

    MSG threadMessage{};

    PeekMessageW(&threadMessage, nullptr, WM_USER, WM_USER, PM_NOREMOVE);

    if (foregroundThreadId != 0 && foregroundThreadId != currentThreadId &&
        foregroundThreadId != spotifyThreadId)
        foregroundInputAttached =
            AttachThreadInput(currentThreadId, foregroundThreadId, TRUE) != FALSE;

    if (spotifyThreadId != 0 && spotifyThreadId != currentThreadId)
        spotifyInputAttached = AttachThreadInput(currentThreadId, spotifyThreadId, TRUE) != FALSE;

    ShowWindow(spotifyWindowHandle, SW_RESTORE);

    BringWindowToTop(spotifyWindowHandle);

    const bool foregroundRequestSucceeded = SetForegroundWindow(spotifyWindowHandle) != FALSE;

    SetActiveWindow(spotifyWindowHandle);

    SetFocus(spotifyWindowHandle);

    if (spotifyInputAttached)
        AttachThreadInput(currentThreadId, spotifyThreadId, FALSE);

    if (foregroundInputAttached)
        AttachThreadInput(currentThreadId, foregroundThreadId, FALSE);

    return foregroundRequestSucceeded || GetForegroundWindow() == spotifyWindowHandle;

}

} // namespace

SonicDeckAction::SonicDeckAction(HSDConnectionManager* connectionManager,
                                 const std::string& actionId, const std::string& actionContext,
                                 bool shouldShowTrack, bool isTrackSkipAction,
                                 bool isPreviousTrackAction, bool shouldLaunchSpotify,
                                 bool isVolumeAction, bool shouldIncreaseVolume)
    : HSDAction(connectionManager, actionId, actionContext), trackDisplayEnabled(shouldShowTrack),
      isTrackSkipAction(isTrackSkipAction), isPreviousTrackAction(isPreviousTrackAction),
      isOpenSpotifyAction(shouldLaunchSpotify), isVolumeAction(isVolumeAction),
      shouldIncreaseVolume(shouldIncreaseVolume) {

}

SonicDeckAction::~SonicDeckAction() {

    stopPollingThread();

    stopSignInThread();

}

std::string SonicDeckAction::getSpotifyClientId() {

    return SpotifyAuth::clientId();
}

void SonicDeckAction::WillAppear(const nlohmann::json&) {

    try {

    lastDisplayedPlaybackState = -1;

    trackTextDisplayCache.clear();

    startPlaybackPolling();

    } catch (...) {

        try {

            setSpotifyOfflineDisplay();

        } catch (...) {

        }

        try {

            HSDLogger::LogMessage("Could not initialize Spotify playback action.");

        } catch (...) {

        }

    }

}

void SonicDeckAction::DidReceiveSettings(const nlohmann::json&) {

}

void SonicDeckAction::SendToPlugin(const nlohmann::json& actionPayload) {

    try {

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

    } catch (...) {

        try {

            HSDLogger::LogMessage("Spotify inspector event failed.");

        } catch (...) {

        }

        try {

            SendToPropertyInspector({{"status", "Spotify request failed. Please try again."}});

        } catch (...) {

        }

    }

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
    if (isVolumeAction)
        return shouldIncreaseVolume ? "Volume Up" : "Volume Down";
    return lastDisplayedPlaybackState.load() == 1 ? "Pause" : "Play";

}

void SonicDeckAction::stopPollingThread() {

    shouldStopPolling = true;

    if (playbackPollingThread.joinable())
        playbackPollingThread.join();

}

void SonicDeckAction::queuePlaybackCommand(bool isTrackCommand) {

    try {

        const auto action = shared_from_this();

        getPlaybackCommandExecutor().submit([action, isTrackCommand]() {

            if (isTrackCommand)
                action->skipToAdjacentTrack();

            else if (action->isVolumeAction)
                action->adjustSpotifyVolume();

            else
                action->togglePlayback();

        });

    } catch (...) {

        try {

            SetTitle("Request failed");

        } catch (...) {

        }

        try {

            HSDLogger::LogMessage("Could not queue Spotify playback command.");

        } catch (...) {

        }

    }

}

void SonicDeckAction::queueOpenSpotifyCommand() {

    try {

        const auto action = shared_from_this();

        getPlaybackCommandExecutor().submit([action]() {

            action->launchSpotify();

        });

    } catch (...) {

        try {

            SetTitle("Launch failed");

        } catch (...) {

        }

        try {

            HSDLogger::LogMessage("Could not queue Spotify launch command.");

        } catch (...) {

        }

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
            setTrackStatusDisplay("Sign in");

        else {

            SetState(0);

            SetTitle(getPrimaryCommandTitle());

        }

    }

    else if (isTrackSkipAction || isVolumeAction) {

        SetState(0);

        lastDisplayedPlaybackState = 0;

        SetTitle(SpotifyClient::loadToken().empty() ? "Sign in"
                                                   : getPrimaryCommandTitle());

    } else {

        SetState(0);

        lastDisplayedPlaybackState = 0;

        SetTitle(SpotifyClient::loadToken().empty() ? "Sign in"
                                                   : getPrimaryCommandTitle());

    }
    try {

    playbackPollingThread = std::thread([this]() {

        while (!shouldStopPolling) {

            try {

            if (!isActionBusy.load()) {

                std::unique_lock playbackRequestLock(playbackRequestMutex, std::try_to_lock);

                const auto spotifyClientId = getSpotifyClientId();

                if (playbackRequestLock.owns_lock() && !SpotifyClient::loadToken().empty() &&
                    !isActionBusy.load()) {

                    try {

                        const auto playbackResponse =
                            SpotifyClient::getCurrentPlayback(spotifyClientId);

                        if (!shouldStopPolling && !isActionBusy.load()) {

                            if (playbackResponse.statusCode == 200 ||
                                playbackResponse.statusCode == 204)
                                shouldPreserveCommandError = false;

                            if (playbackResponse.statusCode == 204) {

                                if (trackDisplayEnabled)
                                    setTrackStatusDisplay("No device found");

                                else {

                                    if (!isTrackSkipAction && !isVolumeAction)
                                        SetState(0);

                                    SetTitle("No device found");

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

                                else if (!isTrackSkipAction && !isVolumeAction) {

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

                                if (errorLabel == "Spotify offline")
                                    setSpotifyOfflineDisplay();

                                else if (trackDisplayEnabled)
                                    setTrackStatusDisplay(errorLabel);

                                else
                                    SetTitle(errorLabel);

                            }

                        }
                    } catch (const std::exception& error) {

                        if (!shouldStopPolling && !isActionBusy.load()) {

                            const auto errorLabel =
                                SpotifyHelpers::createSpotifyExceptionLabel(error.what());

                            if (errorLabel == "Spotify offline")
                                setSpotifyOfflineDisplay();

                            else if (trackDisplayEnabled)
                                setTrackStatusDisplay(errorLabel);

                            else
                                SetTitle(errorLabel);

                        }

                    }
                } else if (playbackRequestLock.owns_lock() && SpotifyClient::loadToken().empty() &&
                           !isActionBusy.load()) {

                    if (trackDisplayEnabled)
                        setTrackStatusDisplay("Sign in");

                    else
                        SetTitle("Sign in");

                }

            }
            } catch (const std::exception&) {

                try {

                    if (!shouldStopPolling)
                        setSpotifyOfflineDisplay();

                } catch (...) {

                }

                try {

                    HSDLogger::LogMessage("Spotify playback polling failed.");

                } catch (...) {

                }

            } catch (...) {

                try {

                    if (!shouldStopPolling)
                        setSpotifyOfflineDisplay();

                } catch (...) {

                }

                try {

                    HSDLogger::LogMessage("Spotify playback polling failed.");

                } catch (...) {

                }

            }
            for (int pollDelayIteration = 0; pollDelayIteration < 10 && !shouldStopPolling;

                 ++pollDelayIteration) {

                std::this_thread::sleep_for(std::chrono::milliseconds(100));

            }

        }
        });

    } catch (const std::exception&) {

        setSpotifyOfflineDisplay();

        try {

            HSDLogger::LogMessage("Could not start Spotify playback polling.");

        } catch (...) {

        }

    } catch (...) {

        setSpotifyOfflineDisplay();

        try {

            HSDLogger::LogMessage("Could not start Spotify playback polling.");

        } catch (...) {

        }

    }

}

void SonicDeckAction::WillDisAppear(const nlohmann::json&) {

    try {

        stopPollingThread();

    } catch (...) {

        try {

            HSDLogger::LogMessage("Could not stop Spotify playback polling cleanly.");

        } catch (...) {

        }

    }

}

void SonicDeckAction::KeyUp(const nlohmann::json&) {

    try {

    if (isOpenSpotifyAction) {

        SetTitle("Working…");

        queueOpenSpotifyCommand();

        return;
    }
    if (trackDisplayEnabled)
        return;
    if (SpotifyAuth::isSignInInProgress()) {

        SetTitle("Sign in");

        return;

    }
    if (SpotifyClient::loadToken().empty()) {

        SetTitle("Sign in");

        return;
    }
    queuePlaybackCommand(isTrackSkipAction);

    } catch (...) {

        try {

            SetTitle("Request failed");

        } catch (...) {

        }

        try {

            HSDLogger::LogMessage("Spotify key event failed.");

        } catch (...) {

        }

    }

}

void SonicDeckAction::launchSpotify() {

    std::lock_guard launchLock(spotifyLaunchMutex);

    SetTitle("Working…");

    const HWND spotifyWindowHandle = findSpotifyWindow();

    if (spotifyWindowHandle) {

        const bool spotifyWasActivated = bringSpotifyWindowToFront(spotifyWindowHandle);

        SetTitle(spotifyWasActivated ? "Open Spotify" : "Click Spotify");

        return;
    }
    const auto currentTime = std::chrono::steady_clock::now();

    const bool launchRequestWasRecent =
        lastSpotifyLaunchRequestAt.time_since_epoch().count() > 0 &&
        currentTime - lastSpotifyLaunchRequestAt < std::chrono::seconds(5);

    std::vector<HWND> existingSpotifyWindowHandles;

    bool spotifyWasLaunchedByThisRequest = false;

    if (!isSpotifyProcessRunning() && !launchRequestWasRecent) {

        existingSpotifyWindowHandles = getSpotifyWindows();

        wchar_t appDataPath[MAX_PATH]{};

        const DWORD appDataPathLength =
            GetEnvironmentVariableW(L"APPDATA", appDataPath, MAX_PATH);

        std::wstring spotifyExecutablePath;

        if (appDataPathLength > 0 && appDataPathLength < MAX_PATH) {

            spotifyExecutablePath = appDataPath;

            spotifyExecutablePath += L"\\Spotify\\Spotify.exe";

        }

        const bool installedSpotifyExecutableExists =
            !spotifyExecutablePath.empty() &&
            GetFileAttributesW(spotifyExecutablePath.c_str()) != INVALID_FILE_ATTRIBUTES;

        const auto shellResult = installedSpotifyExecutableExists
                                     ? ShellExecuteW(nullptr, L"open", spotifyExecutablePath.c_str(),
                                                     nullptr, nullptr, SW_SHOWNORMAL)
                                     : ShellExecuteW(nullptr, L"open", L"spotify:", nullptr,
                                                     nullptr, SW_SHOWNORMAL);

        if (reinterpret_cast<INT_PTR>(shellResult) <= 32) {

            SetTitle("Launch failed");

            return;

        }

        lastSpotifyLaunchRequestAt = std::chrono::steady_clock::now();

        spotifyWasLaunchedByThisRequest = true;

    }

    for (int windowSearchAttempt = 0; windowSearchAttempt < 30; ++windowSearchAttempt) {

        std::this_thread::sleep_for(std::chrono::milliseconds(100));

        const HWND launchedSpotifyWindowHandle = findSpotifyWindow();

        if (launchedSpotifyWindowHandle) {

            std::this_thread::sleep_for(std::chrono::milliseconds(500));

            const HWND stableSpotifyWindowHandle = findSpotifyWindow();

            const HWND windowToKeep = stableSpotifyWindowHandle
                                          ? stableSpotifyWindowHandle
                                          : launchedSpotifyWindowHandle;

            if (spotifyWasLaunchedByThisRequest)
                closeNewSpotifyWindows(existingSpotifyWindowHandles, windowToKeep);

            const bool spotifyWasActivated =
                bringSpotifyWindowToFront(windowToKeep);

            SetTitle(spotifyWasActivated ? "Open Spotify" : "Click Spotify");

            return;
        }

    }

    const bool launchRequestIsRecent =
        lastSpotifyLaunchRequestAt.time_since_epoch().count() > 0 &&
        std::chrono::steady_clock::now() - lastSpotifyLaunchRequestAt < std::chrono::seconds(5);

    SetTitle(isSpotifyProcessRunning() || launchRequestIsRecent ? "Starting…" : "Launch failed");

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

        const auto trackChangeResponse = SpotifyClient::sendApiRequest(
            getSpotifyClientId(),
            isPreviousTrackAction ? L"/v1/me/player/previous" : L"/v1/me/player/next", L"POST",
            {});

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

void SonicDeckAction::adjustSpotifyVolume() {

    if (isActionBusy.exchange(true))
        return;
    shouldPreserveCommandError = false;
    SetTitle("Working…");

    std::lock_guard playbackRequestLock(playbackRequestMutex);

    try {

        const auto clientId = getSpotifyClientId();
        const auto playbackResponse = SpotifyClient::getCurrentPlayback(clientId);

        if (playbackResponse.statusCode != 200) {

            shouldPreserveCommandError = true;
            SetTitle(playbackResponse.statusCode == 204 ? "No device found" :
                     SpotifyHelpers::createSpotifyErrorLabel(playbackResponse.statusCode));

        } else {

            const auto playback = nlohmann::json::parse(playbackResponse.responseBody);
            if (!playback.contains("device") || playback["device"].is_null() ||
                !playback["device"].contains("volume_percent") ||
                playback["device"]["volume_percent"].is_null()) {

                shouldPreserveCommandError = true;
                SetTitle("No device found");

            } else {

                const int currentVolume = playback["device"]["volume_percent"].get<int>();
                const int requestedVolume = std::clamp(currentVolume +
                    (shouldIncreaseVolume ? 5 : -5), 0, 100);
                const std::wstring requestPath = L"/v1/me/player/volume?volume_percent=" +
                                                 std::to_wstring(requestedVolume);
                const auto volumeResponse = SpotifyClient::sendApiRequest(
                    clientId, requestPath.c_str(), L"PUT", {});

                SpotifyClient::invalidatePlaybackCache();
                if (volumeResponse.statusCode < 200 || volumeResponse.statusCode >= 300) {

                    shouldPreserveCommandError = true;
                    SetTitle(SpotifyHelpers::createSpotifyErrorLabel(volumeResponse.statusCode));
                    HSDLogger::LogMessage("Spotify volume change request failed.");

                } else {

                    SetTitle(getPrimaryCommandTitle());

                }
            }
        }

    } catch (const std::exception& error) {

        shouldPreserveCommandError = true;
        SetTitle(SpotifyHelpers::createSpotifyExceptionLabel(error.what()));
        HSDLogger::LogMessage("Spotify volume change request failed.");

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

    if (trackTextDisplayCache.matches(statusMessage, {})) {

        SetTitle(statusMessage);

        return;
    }
    trackTextDisplayCache.update(statusMessage, {});

    SetState(0);

    try {

        SetImage(TrackTextImageRenderer::createTrackTextImage({}, {}));

    } catch (const std::exception&) {

        HSDLogger::LogMessage("Could not render Spotify status information.");

    }

    SetTitle(statusMessage);

}

void SonicDeckAction::setSpotifyOfflineDisplay() {

    shouldPreserveCommandError = false;

    if (trackDisplayEnabled) {

        setTrackStatusDisplay("Spotify offline");

        return;

    }
    if (!isTrackSkipAction) {

        lastDisplayedPlaybackState = 0;

        SetState(0);

    }

    SetTitle("Spotify offline");

}

void SonicDeckAction::setTrackDisplay(const nlohmann::json& playbackSnapshot) {

    const auto trackItem = playbackSnapshot.value("item", nlohmann::json());

    if (trackItem.is_null() || !trackItem.is_object()) {

        setTrackStatusDisplay("Nothing playing");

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

        setTrackStatusDisplay("Nothing playing");

        return;
    }
    setTrackTextDisplay(trackTitle, artistNames);

}

void SonicDeckAction::setTrackTextDisplay(const std::string& trackTitle,
                                          const std::string& artistNames) {

    if (trackTextDisplayCache.matches(trackTitle, artistNames)) {

        SetTitle(getPrimaryCommandTitle());

        return;
    }
    trackTextDisplayCache.update(trackTitle, artistNames);

    try {

        SetImage(TrackTextImageRenderer::createTrackTextImage(trackTitle, artistNames));

        SetTitle(getPrimaryCommandTitle());

    } catch (const std::exception&) {

        SetTitle("Now Playing");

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

    auto resumeWithoutSnapshot = [this, &spotifyClientId]() {

        // If Spotify has a remembered playback context, this resumes it even
        // when GET /me/player currently has no snapshot.
        const auto resumeResponse = SpotifyClient::sendApiRequest(
            spotifyClientId, L"/v1/me/player/play", L"PUT", {});

        SpotifyClient::invalidatePlaybackCache();

        if (resumeResponse.statusCode == 204)
            setPlaybackDisplay(true);

        else
            throw std::runtime_error("Spotify could not start playback (HTTP " +
                                     std::to_string(resumeResponse.statusCode) + ")");

    };

    try {

        const auto playbackResponse = SpotifyClient::sendApiRequest(
            spotifyClientId, L"/v1/me/player", L"GET", {});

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

            const auto playbackCommandResponse = SpotifyClient::sendApiRequest(
                spotifyClientId,
                shouldPlaybackBeActive ? L"/v1/me/player/play" : L"/v1/me/player/pause", L"PUT",
                {});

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

                    const auto confirmedPlaybackResponse = SpotifyClient::sendApiRequest(
                        spotifyClientId, L"/v1/me/player", L"GET", {});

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
