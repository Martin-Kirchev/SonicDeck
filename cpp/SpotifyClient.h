#pragma once

#include "SpotifyHttp.h"

#include <cstdint>
#include <string>

namespace SpotifyClient {

void saveToken(const std::string& refreshToken);

std::string loadToken();

void deleteToken();

std::string exchangeAuthorizationCode(const std::string& clientId,
                                     const std::string& authorizationCode,
                                     const std::string& pkceVerifier);

std::string getAccessToken(const std::string& clientId,
                           std::uint32_t timeoutMilliseconds = 15000);

SpotifyHttp::Response getCurrentPlayback(const std::string& clientId);

void invalidatePlaybackCache();

} // namespace SpotifyClient
