---
name: update-plugin-locally
description: Build and install the Sonic Deck Stream Dock plugin locally on Windows. Use when updating the plugin locally.
---

Use this workflow when you’ve changed Sonic Deck’s C++ code and want to rebuild and install the updated plugin for local testing in StreamDock.

1. Close StreamDock if it is open. The first command must also force-stop any remaining StreamDock process.
2. Open Developer PowerShell for VS in the SonicDeck project folder: D:\Code Files\SonicDeck\SonicDeck and run all commands there.
3. Configure the 64-bit build: ```cmake -S cpp -B cpp/build -A x64```.
4. Build the Release executable: ```cmake --build cpp/build --config Release```. Continue only if the build succeeds and cpp/build/Release/SonicDeck.exe exists.
5. Copy the executable into the plugin package: ```Copy-Item cpp/build/Release/SonicDeck.exe com.sonicdeck.streamdock.sonicdeck.sdPlugin/ -Force```.
6. Install the plugin package into StreamDock’s plugins folder: ```Copy-Item -Recurse -Force com.sonicdeck.streamdock.sonicdeck.sdPlugin "$env:APPDATA/Hotspot/StreamDock/plugins/"```.
7. After copying the plugin, verify that this folder exists: %APPDATA%\Hotspot\StreamDock\plugins\com.sonicdeck.streamdock.sonicdeck.sdPlugin
7. Launch StreamDock elevated so it opens reliably: ```Start-Process -FilePath 'D:\Steam Deck\StreamDock.exe' -WorkingDirectory 'D:\Steam Deck' -Verb RunAs -PassThru```.
8. Ask the user to re-add the updated shortcuts to the Stream Dock with bold text.