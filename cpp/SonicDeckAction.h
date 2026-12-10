#pragma once

#include "StreamDockCPPSDK/StreamDockSDK/HSDAction.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

class SonicDeckAction : public HSDAction {

  public:
    SonicDeckAction(HSDConnectionManager* connectionManager, const std::string& actionId,
                    const std::string& actionContext, bool shouldShowTrack = false,
                    bool isTrackSkipAction = false, bool isPreviousTrackAction = false,
                    bool shouldLaunchSpotify = false);

    ~SonicDeckAction() override;

    // These callbacks retain the exact names required by the MiraBox SDK.
    void KeyUp(const nlohmann::json& actionPayload) override;

    void WillAppear(const nlohmann::json& actionPayload) override;

    void WillDisAppear(const nlohmann::json& actionPayload) override;

    void DidReceiveSettings(const nlohmann::json& actionPayload) override;

    void SendToPlugin(const nlohmann::json& actionPayload) override;

  private:
    void togglePlayback();

    void skipToAdjacentTrack();

    void launchSpotify();

    void connectSpotify();

    void setSpotifyAuthStatus(const std::string& statusMessage);

    std::string getSpotifyAuthStatus();

    std::string getPrimaryCommandTitle() const;

    void setPlaybackDisplay(bool isPlaying);

    void setNoPlaybackDisplay();

    void setTrackDisplay(const nlohmann::json& playback);

    void setTrackTextDisplay(const std::string& trackTitle, const std::string& artistNames);

    void setTrackStatusDisplay(const std::string& statusMessage);

    std::string displayedTrackTitle;

    std::string displayedArtistNames;

    bool trackDisplayEnabled;

    bool isTrackSkipAction;

    bool isPreviousTrackAction;

    bool isOpenSpotifyAction;

    std::atomic<bool> isActionBusy{false};

    std::atomic<bool> shouldStopPolling{false};

    std::atomic<bool> shouldPreserveCommandError{false};

    std::atomic<int> lastDisplayedPlaybackState{-1};

    std::mutex playbackRequestMutex;

    std::chrono::steady_clock::time_point lastTrackSkipAt{};

    std::thread playbackPollingThread;

    std::condition_variable commandCondition;

    std::mutex commandMutex;

    bool commandWorkerStopping = false;

    bool playbackCommandPending = false;

    bool trackCommandPending = false;

    std::thread commandWorkerThread;

    std::string getSpotifyClientId();

    void startPlaybackPolling();

    void stopPollingThread();

    void startCommandWorker();

    void stopCommandWorker();

    void queuePlaybackCommand(bool isTrackCommand);

    void processPlaybackCommands();

};
