cmake_minimum_required(VERSION 3.25)

project(sonicdeck_streamdock VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
  add_definitions("/Zc:__cplusplus" -DUNICODE=1)
endif()

include_directories("${CMAKE_SOURCE_DIR}")

add_subdirectory(StreamDockCPPSDK/Vendor)
add_subdirectory(StreamDockCPPSDK/StreamDockSDK)

add_executable(SonicDeck
  main.cpp
  SonicDeckAction.cpp
  SonicDeckOAuthAction.cpp
  SpotifyAuth.cpp
  SpotifyClient.cpp
  SpotifyHttp.cpp
  SpotifyHelpers.cpp
  SpotifyTokenStore.cpp
  TrackTextImageRenderer.cpp
  SonicDeckPlugin.cpp
)

target_link_libraries(SonicDeck PRIVATE
  StreamDockSDK
  bcrypt
  crypt32
  gdiplus
  ole32
  shell32
  winhttp
  ws2_32
)

include(CTest)
if(BUILD_TESTING)
  add_executable(spotify_helpers_test
    ../tests/spotify-helpers.test.cpp
    SpotifyHelpers.cpp
  )
  target_include_directories(spotify_helpers_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME spotify_helpers COMMAND spotify_helpers_test)
endif()
