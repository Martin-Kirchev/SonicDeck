#pragma once

#include <winsock2.h>

#include <atomic>
#include <cstdint>
#include <string>

namespace SpotifyAuth {

inline constexpr char REDIRECT_URI[] = "http://127.0.0.1:43821/callback";

inline constexpr char SPOTIFY_SCOPES[] = "user-modify-playback-state user-read-playback-state";

const std::string& clientId();

bool tryBeginSignIn();

void finishSignIn();

bool isSignInInProgress();

std::uint64_t generation();

void cancelSignIn();

void setStatus(const std::string& statusMessage);

std::string getStatus();

std::wstring toWideString(const std::string& utf8Text);

std::string generateRandomString(std::size_t characterCount);

std::string createPkceChallenge(const std::string& pkceVerifier);

void replyToBrowser(SOCKET clientSocket, const std::string& browserMessage);

} // namespace SpotifyAuth
