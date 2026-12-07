#pragma once

#include "StreamDockCPPSDK/StreamDockSDK/HSDPlugin.h"

#include <map>
#include <memory>
#include <string>

class SonicDeckPlugin : public HSDPlugin {

  public:
    // These action lookup methods retain the exact names required by the SDK.
    std::shared_ptr<HSDAction> GetOrCreateAction(const std::string& actionId,
                                                 const std::string& actionContext) override;

    std::shared_ptr<HSDAction> FindAction(const std::string& actionId,
                                          const std::string& actionContext) override;

    bool RemoveAction(const std::string& actionId, const std::string& actionContext) override;

  private:
    std::map<std::string, std::shared_ptr<HSDAction>> actionsByContext;

};
