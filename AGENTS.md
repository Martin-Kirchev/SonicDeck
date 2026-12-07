# AGENTS.md

## Project Overview

- Sonic Deck is a plugin for MiraBox Stream Dock, a program for customizing Stream Dock keys.
- Sonic Deck's main purpose is to control the Spotify app on your machine with a set of buttons, that can be accessed directly from the Stream Deck as a shortcut.

## Project Features

- Sonic Deck provides Spotify Play / Pause action.
- Sonic Deck provides Spotify Now Playing action.
- Sonic Deck provides Spotify Next / Previous action.
- Sonic Deck provides open Spotify action.

## Environment

- **Primary language:** C++ 20
- **Platform:** Windows 10 or newer
- **Plugin host:** MiraBox Stream Dock software 2.9 or newer
- **Plugin SDK:** MiraBox StreamDock Plugin SDK, SDK version 3
- **Build system:** CMake 3.25 or newer
- **Compiler:** Visual Studio 2022 or newer with the C++ desktop workload, MSVC, and a Windows SDK
- **Test tooling:** Node.js for the JavaScript tests

## Project Structure

├───.codex
│   └───skills
│       └───install-and-load
├───com.sonicdeck.streamdock.hello.sdPlugin
│   └───images
│       ├───actions
│       └───icons
├───cpp
│   ├───build
│   │   ├───ALL_BUILD.dir
│   │   ├───CMakeFiles
│   │   ├───INSTALL.dir
│   │   ├───Release
│   │   ├───sonicDeckStreamDockHello.dir
│   │   ├───StreamDockCPPSDK
│   │   ├───x64
│   │   └───ZERO_CHECK.dir
│   └───StreamDockCPPSDK
│       ├───StreamDockSDK
│       └───Vendor
└───tests

## Important paths:

- **Developer PowerShell for VS path:** D:\VS\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe

## Important:

- Always check for a relevant skill before executing a prompt on your own.
- After each change change to the plugin code, run tests.
- After a medium or a major change to the code, prompt the user to create a git commit.

## Code Conventions

- Treat `cpp/StreamDockCPPSDK` as vendored third-party code. Do not edit, reformat, rename, or remove files there during normal project work. If an SDK change is essential, keep it narrowly scoped and document the reason and affected files.

- Always use camel case as a naming convention for creating functions

- Always write code that will be easy to read, review and debug.

## Code Style

Bad Example:

```C++
public static String my_function(String some_parameter) {
    if ("value".equals(some_parameter)) {
        System.out.println(some_parameter);
        return some_parameter;
    }
    return null;
}
```


Corrected Example:

```C++
public static String myFunction(String someParameter) {

    if ("value".equals(someParameter)) {

        System.out.println(someParameter);

        return someParameter;
    }

    return null;
}
```

## Security

- Never log, print, or persist Spotify access tokens, refresh tokens, authorization codes, client secrets, or authorization headers. This applies to console output, files, telemetry, test snapshots, and error messages. Log only safe details such as the operation, status code, and a redacted error message.
