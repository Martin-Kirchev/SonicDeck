#pragma once

#include "StreamDockCPPSDK/StreamDockSDK/HSDAction.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

class SonicDeckAction : public HSDAction {
public:
    SonicDeckAction(HSDConnectionManager* connection, const std::string& action, const std::string& context, bool trackDisplay = false);
    ~SonicDeckAction() override;

    void KeyUp(const nlohmann::json& payload) override;
    void WillAppear(const nlohmann::json& payload) override;
    void WillDisAppear(const nlohmann::json& payload) override;
    void DidReceiveSettings(const nlohmann::json& payload) override;
    void SendToPlugin(const nlohmann::json& payload) override;

private:
    void TogglePlayback();
    void ConnectSpotify();
    void SetAuthStatus(const std::string& message);
    std::string GetAuthStatus();
    void SetPlaybackDisplay(bool playing, bool updateTitle = true);
    void SetNoPlaybackDisplay();
    void SetTrackDisplay(const nlohmann::json& playback);
    void SetTrackTextDisplay(const std::string& title, const std::string& artist);
    std::string displayedTrackTitle;
    std::string displayedTrackArtist;
    bool trackDisplay;
    std::atomic<bool> busy{false};
    std::atomic<bool> stopPolling{false};
    std::atomic<int> displayedState{-1};
    std::mutex playbackMutex;
    std::thread pollThread;
    std::string GetClientId();
    void StartPolling();
    void StopPolling();
};
