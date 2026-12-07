#include "SonicDeckPlugin.h"
#include "StreamDockCPPSDK/StreamDockSDK/HSDMain.h"

int main(int argumentCount, const char** argumentValues) {

    auto sonicDeckPlugin = std::make_shared<SonicDeckPlugin>();

    return esd_main(argumentCount, argumentValues, sonicDeckPlugin);

}
