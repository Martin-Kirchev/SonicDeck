#pragma once

#include <cstddef>
#include <string>

namespace SpotifyHelpers {

std::string urlEncode(const std::string& value);
std::string urlDecode(const std::string& value);
std::string queryValue(const std::string& url, const std::string& key);
std::string htmlEscape(const std::string& value);
std::string base64Url(const unsigned char* bytes, std::size_t length);
std::string trackChangeErrorLabel(unsigned int status);
std::string trackChangeExceptionLabel(const std::string& message);
std::string playbackErrorLabel(const std::string& message);

}
