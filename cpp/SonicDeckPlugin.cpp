#include "SonicDeckPlugin.h"

#include "SonicDeckAction.h"
#include "StreamDockCPPSDK/StreamDockSDK/HSDLogger.h"

namespace {

constexpr char HELLO_ACTION_ID[] = "com.sonicdeck.streamdock.hello.hello";

constexpr char NOW_PLAYING_ACTION_ID[] = "com.sonicdeck.streamdock.hello.nowplaying";

constexpr char PREVIOUS_TRACK_ACTION_ID[] = "com.sonicdeck.streamdock.hello.previous";

constexpr char NEXT_TRACK_ACTION_ID[] = "com.sonicdeck.streamdock.hello.next";

constexpr char OPEN_SPOTIFY_ACTION_ID[] = "com.sonicdeck.streamdock.hello.openspotify";

} // namespace

std::shared_ptr<HSDAction> SonicDeckPlugin::GetOrCreateAction(const std::string& actionId,
                                                              const std::string& actionContext) {

    const auto existingAction = actionsByContext.find(actionContext);

    if (existingAction != actionsByContext.end()) {

        return existingAction->second;

    }

    if (actionId != HELLO_ACTION_ID && actionId != NOW_PLAYING_ACTION_ID &&
        actionId != PREVIOUS_TRACK_ACTION_ID && actionId != NEXT_TRACK_ACTION_ID &&
        actionId != OPEN_SPOTIFY_ACTION_ID) {

        HSDLogger::LogMessage("Unknown action requested.");

        return nullptr;

    }

    auto actionInstance = std::make_shared<SonicDeckAction>(
        mConnectionManager, actionId, actionContext, actionId == NOW_PLAYING_ACTION_ID,
        actionId == PREVIOUS_TRACK_ACTION_ID || actionId == NEXT_TRACK_ACTION_ID,
        actionId == PREVIOUS_TRACK_ACTION_ID, actionId == OPEN_SPOTIFY_ACTION_ID);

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
