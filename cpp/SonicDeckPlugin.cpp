#include "SonicDeckPlugin.h"

#include "SonicDeckAction.h"
#include "StreamDockCPPSDK/StreamDockSDK/HSDLogger.h"

namespace {

constexpr char PLAY_PAUSE_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.playpause";

constexpr char NOW_PLAYING_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.nowplaying";

constexpr char PREVIOUS_TRACK_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.previous";

constexpr char NEXT_TRACK_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.next";

constexpr char OPEN_SPOTIFY_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.openspotify";

constexpr char VOLUME_UP_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.volumeup";

constexpr char VOLUME_DOWN_ACTION_ID[] = "com.sonicdeck.streamdock.sonicdeck.volumedown";

} // namespace

std::shared_ptr<HSDAction> SonicDeckPlugin::GetOrCreateAction(const std::string& actionId,
                                                              const std::string& actionContext) {

    const auto existingAction = actionsByContext.find(actionContext);

    if (existingAction != actionsByContext.end()) {

        if (existingAction->second->GetAction() == actionId)
            return existingAction->second;

        existingAction->second->WillDisAppear(nlohmann::json::object());

        actionsByContext.erase(existingAction);

    }

    if (actionId != PLAY_PAUSE_ACTION_ID && actionId != NOW_PLAYING_ACTION_ID &&
        actionId != PREVIOUS_TRACK_ACTION_ID && actionId != NEXT_TRACK_ACTION_ID &&
        actionId != OPEN_SPOTIFY_ACTION_ID && actionId != VOLUME_UP_ACTION_ID &&
        actionId != VOLUME_DOWN_ACTION_ID) {

        HSDLogger::LogMessage("Unknown action requested.");

        return nullptr;
    }

    auto actionInstance = std::make_shared<SonicDeckAction>(
        mConnectionManager, actionId, actionContext, actionId == NOW_PLAYING_ACTION_ID,
        actionId == PREVIOUS_TRACK_ACTION_ID || actionId == NEXT_TRACK_ACTION_ID,
        actionId == PREVIOUS_TRACK_ACTION_ID, actionId == OPEN_SPOTIFY_ACTION_ID,
        actionId == VOLUME_UP_ACTION_ID || actionId == VOLUME_DOWN_ACTION_ID,
        actionId == VOLUME_UP_ACTION_ID);

    actionsByContext.emplace(actionContext, actionInstance);

    return actionInstance;
}

std::shared_ptr<HSDAction> SonicDeckPlugin::FindAction(const std::string& actionId,
                                                       const std::string& actionContext) {

    const auto existingAction = actionsByContext.find(actionContext);

    if (existingAction == actionsByContext.end() ||
        existingAction->second->GetAction() != actionId) {

        return nullptr;
    }
    return existingAction->second;
}

bool SonicDeckPlugin::RemoveAction(const std::string& actionId, const std::string& actionContext) {

    if (!FindAction(actionId, actionContext)) {

        return false;
    }
    return actionsByContext.erase(actionContext) != 0;
}
