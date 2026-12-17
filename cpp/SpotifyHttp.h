#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace SpotifyHttp {

struct Response {

    std::uint32_t statusCode = 0;

    std::optional<std::uint32_t> retryAfterSeconds;

    std::string responseBody;

};

Response sendRequest(const wchar_t* hostName, const wchar_t* requestPath,
                     const wchar_t* httpMethod, const std::string& accessToken,
                     const std::string& requestBody, const wchar_t* additionalHeaders = nullptr,
                     std::uint32_t timeoutMilliseconds = 15000);

} // namespace SpotifyHttp
