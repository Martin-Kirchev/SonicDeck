#pragma once

#include <cstddef>
#include <string>

namespace SpotifyHelpers {

std::string urlEncode(const std::string& textToEncode);

std::string urlDecode(const std::string& textToDecode);

std::string extractQueryParameter(const std::string& requestUrl, const std::string& parameterName);

std::string htmlEscape(const std::string& textToEscape);

std::string encodeBase64Url(const unsigned char* inputBytes, std::size_t inputByteCount);

std::string createSpotifyErrorLabel(unsigned int httpStatusCode);

std::uint32_t parseRetryAfterSeconds(const std::string& headerValue,
                                    std::uint32_t fallbackSeconds = 1);

std::string createSpotifyExceptionLabel(const std::string& errorMessage);

std::string createTrackChangeErrorLabel(unsigned int httpStatusCode);

std::string createTrackChangeExceptionLabel(const std::string& errorMessage);

std::string createPlaybackErrorLabel(const std::string& errorMessage);

} // namespace SpotifyHelpers
