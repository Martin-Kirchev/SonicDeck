---
name: update-plugin-locally
description: Build and install the Sonic Deck Stream Dock plugin locally on Windows. Use when updating the plugin locally.
---

Run the entire command block from the project root using 'Developer PowerShell for VS' :

```
Get-Process -Name StreamDock -ErrorAction SilentlyContinue | Stop-Process -Force

cmake -S cpp -B cpp/build -A x64
cmake --build cpp/build --config Release

Copy-Item cpp/build/Release/sonicDeckStreamDockHello.exe com.sonicdeck.streamdock.hello.sdPlugin/ -Force
Copy-Item -Recurse -Force com.sonicdeck.streamdock.hello.sdPlugin "$env:APPDATA/Hotspot/StreamDock/plugins/"

Start-Process -FilePath 'D:\Steam Deck\StreamDock.exe' -WorkingDirectory 'D:\Steam Deck' -PassThru
```