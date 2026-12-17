#pragma once

#include "StreamDockCPPSDK/StreamDockSDK/HSDAction.h"
#include "TrackTextDisplayCache.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

class SonicDeckAction : public HSDAction, public std::enable_shared_from_this<SonicDeckAction> {

  public:
    SonicDeckAction(HSDConnectionManager* connectionManager, const std::string& actionId,
                    const std::string& actionContext, bool shouldShowTrack = false,
                    bool isTrackSkipAction = false, bool isPreviousTrackAction = false,
                    bool shouldLaunchSpotify = false, bool isVolumeAction = false,
                    bool shouldIncreaseVolume = false);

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

    void adjustSpotifyVolume();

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

    void setSpotifyOfflineDisplay();

    TrackTextDisplayCache trackTextDisplayCache;

    bool trackDisplayEnabled;

    bool isTrackSkipAction;

    bool isPreviousTrackAction;

    bool isOpenSpotifyAction;

    bool isVolumeAction;

    bool shouldIncreaseVolume;

    std::atomic<bool> isActionBusy{false};

    std::atomic<bool> shouldStopPolling{false};

    std::atomic<bool> shouldPreserveCommandError{false};

    std::atomic<int> lastDisplayedPlaybackState{-1};

    std::mutex playbackRequestMutex;

    std::chrono::steady_clock::time_point lastTrackSkipAt{};

    std::thread playbackPollingThread;

    std::mutex signInThreadMutex;

    std::thread signInThread;

    std::string getSpotifyClientId();

    void startPlaybackPolling();

    void stopPollingThread();

    void stopSignInThread();

    void queuePlaybackCommand(bool isTrackCommand);

    void queueOpenSpotifyCommand();

};
