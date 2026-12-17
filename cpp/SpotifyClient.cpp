#include "SpotifyClient.h"

#include "SpotifyHelpers.h"
#include "SpotifyTokenStore.h"

#include <nlohmann/json.hpp>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stdexcept>

namespace SpotifyClient {

namespace {

std::mutex accessTokenMutex;

std::string cachedClientId;

std::string cachedAccessToken;

std::chrono::steady_clock::time_point cachedAccessTokenExpiry{};

std::mutex rateLimitMutex;

std::condition_variable rateLimitCondition;

std::chrono::steady_clock::time_point rateLimitUntil{};

void waitForRateLimitCooldown() {

    std::unique_lock rateLimitLock(rateLimitMutex);

    while (std::chrono::steady_clock::now() < rateLimitUntil)
        rateLimitCondition.wait_until(rateLimitLock, rateLimitUntil);

}

void applyRateLimitCooldown(const SpotifyHttp::Response& response) {

    if (response.statusCode != 429)
        return;

    const auto retryAfterSeconds = response.retryAfterSeconds.value_or(1);

    std::lock_guard rateLimitLock(rateLimitMutex);

    const auto requestedDeadline = std::chrono::steady_clock::now() +
                                   std::chrono::seconds(retryAfterSeconds);

    if (requestedDeadline > rateLimitUntil)
        rateLimitUntil = requestedDeadline;

}

struct PlaybackCache {

    std::mutex mutex;

    std::string clientId;

    SpotifyHttp::Response response;

    std::chrono::steady_clock::time_point updated{};

    bool valid = false;

};

PlaybackCache& getSharedPlaybackCache() {

    static PlaybackCache sharedPlaybackCacheInstance;

    return sharedPlaybackCacheInstance;
}

} // namespace

void saveToken(const std::string& refreshToken) {

    std::lock_guard accessTokenCacheLock(accessTokenMutex);

    SpotifyTokenStore::save(refreshToken);

    cachedClientId.clear();

    cachedAccessToken.clear();

    cachedAccessTokenExpiry = {};

}

std::string loadToken() {

    return SpotifyTokenStore::load();
}

void deleteToken() {

    std::lock_guard accessTokenCacheLock(accessTokenMutex);

    SpotifyTokenStore::remove();

    cachedClientId.clear();

    cachedAccessToken.clear();

    cachedAccessTokenExpiry = {};

}

std::string exchangeAuthorizationCode(const std::string& clientId,
                                     const std::string& authorizationCode,
                                     const std::string& pkceVerifier) {

    constexpr char REDIRECT_URI[] = "http://127.0.0.1:43821/callback";

    const std::string tokenRequestBody =
        "client_id=" + SpotifyHelpers::urlEncode(clientId) +
        "&grant_type=authorization_code&code=" + SpotifyHelpers::urlEncode(authorizationCode) +
        "&redirect_uri=" + SpotifyHelpers::urlEncode(REDIRECT_URI) +
        "&code_verifier=" + SpotifyHelpers::urlEncode(pkceVerifier);

    const auto tokenResponse = SpotifyHttp::sendRequest(
        L"accounts.spotify.com", L"/api/token", L"POST", {}, tokenRequestBody,
        L"Content-Type: application/x-www-form-urlencoded\r\n");

    if (tokenResponse.statusCode != 200)
        throw std::runtime_error("Spotify token exchange was rejected (HTTP " +
                                 std::to_string(tokenResponse.statusCode) + ")");

    const auto tokenResponseJson = nlohmann::json::parse(tokenResponse.responseBody);

    return tokenResponseJson.value("refresh_token", std::string{});
}

std::string getAccessToken(const std::string& clientId, std::uint32_t timeoutMilliseconds) {

    std::lock_guard accessTokenCacheLock(accessTokenMutex);

    const auto currentTime = std::chrono::steady_clock::now();

    if (cachedClientId == clientId && !cachedAccessToken.empty() &&
        currentTime + std::chrono::seconds(60) < cachedAccessTokenExpiry)
        return cachedAccessToken;
    const std::string refreshToken = loadToken();

    if (refreshToken.empty())
        throw std::runtime_error("Connect Spotify in the key inspector first");

    const std::string refreshRequestBody =
        "client_id=" + SpotifyHelpers::urlEncode(clientId) +
        "&grant_type=refresh_token&refresh_token=" + SpotifyHelpers::urlEncode(refreshToken);

    const auto tokenResponse = SpotifyHttp::sendRequest(
        L"accounts.spotify.com", L"/api/token", L"POST", {}, refreshRequestBody,
        L"Content-Type: application/x-www-form-urlencoded\r\n", timeoutMilliseconds);

    if (tokenResponse.statusCode != 200)
        throw std::runtime_error("Spotify sign-in expired. Connect again in the key inspector.");

    const auto tokenResponseJson = nlohmann::json::parse(tokenResponse.responseBody);

    if (tokenResponseJson.contains("refresh_token"))
        SpotifyTokenStore::save(tokenResponseJson["refresh_token"].get<std::string>());

    cachedClientId = clientId;

    cachedAccessToken = tokenResponseJson.at("access_token").get<std::string>();

    cachedAccessTokenExpiry =
        currentTime + std::chrono::seconds(tokenResponseJson.value("expires_in", 3600));

    return cachedAccessToken;
}

SpotifyHttp::Response sendApiRequest(const std::string& clientId,
                                     const wchar_t* requestPath,
                                     const wchar_t* httpMethod,
                                     const std::string& requestBody,
                                     const wchar_t* additionalHeaders,
                                     std::uint32_t timeoutMilliseconds) {

    waitForRateLimitCooldown();

    auto accessToken = getAccessToken(clientId, timeoutMilliseconds);

    auto response = SpotifyHttp::sendRequest(L"api.spotify.com", requestPath, httpMethod,
                                             accessToken, requestBody, additionalHeaders,
                                             timeoutMilliseconds);

    if (response.statusCode != 401) {

        applyRateLimitCooldown(response);

        return response;

    }

    {
        std::lock_guard accessTokenCacheLock(accessTokenMutex);

        if (cachedClientId == clientId && cachedAccessToken == accessToken) {

            cachedClientId.clear();

            cachedAccessToken.clear();

            cachedAccessTokenExpiry = {};

        }
    }

    accessToken = getAccessToken(clientId, timeoutMilliseconds);

    waitForRateLimitCooldown();

    response = SpotifyHttp::sendRequest(L"api.spotify.com", requestPath, httpMethod,
                                         accessToken, requestBody, additionalHeaders,
                                         timeoutMilliseconds);

    applyRateLimitCooldown(response);

    return response;
}

SpotifyHttp::Response getCurrentPlayback(const std::string& clientId) {

    auto& playbackCache = getSharedPlaybackCache();

    std::lock_guard cacheLock(playbackCache.mutex);

    if (playbackCache.valid && playbackCache.clientId == clientId &&
        std::chrono::steady_clock::now() - playbackCache.updated < std::chrono::milliseconds(900))
        return playbackCache.response;
    SpotifyHttp::Response playbackResponse;

    try {

        playbackResponse = sendApiRequest(clientId, L"/v1/me/player", L"GET", {}, nullptr,
                                          3000);

    } catch (const std::exception& error) {

        if (SpotifyHelpers::createSpotifyExceptionLabel(error.what()) != "Spotify offline")
            throw;

        playbackResponse.statusCode = 0;

    }

    playbackCache.clientId = clientId;

    playbackCache.response = playbackResponse;

    playbackCache.updated = std::chrono::steady_clock::now();

    playbackCache.valid = true;

    return playbackResponse;
}

void invalidatePlaybackCache() {

    auto& playbackCache = getSharedPlaybackCache();

    std::lock_guard cacheLock(playbackCache.mutex);

    playbackCache.valid = false;

}

} // namespace SpotifyClient
