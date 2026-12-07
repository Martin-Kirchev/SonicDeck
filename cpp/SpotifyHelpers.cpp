#include "SpotifyHelpers.h"

#include <iomanip>
#include <sstream>

namespace SpotifyHelpers {
namespace {

int hexDigit(char value) {
    if (value >= '0' && value <= '9') return value - '0';
    if (value >= 'a' && value <= 'f') return value - 'a' + 10;
    if (value >= 'A' && value <= 'F') return value - 'A' + 10;
    return -1;
}

}

std::string urlEncode(const std::string& value) {
    std::ostringstream output;
    output << std::uppercase << std::hex;
    for (unsigned char byte : value) {
        if ((byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') ||
            (byte >= '0' && byte <= '9') || byte == '-' || byte == '_' || byte == '.' || byte == '~') {
            output << byte;
        } else {
            output << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(byte);
        }
    }
    return output.str();
}

std::string urlDecode(const std::string& value) {
    std::string decoded;
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] == '%' && index + 2 < value.size()) {
            const int high = hexDigit(value[index + 1]);
            const int low = hexDigit(value[index + 2]);
            if (high >= 0 && low >= 0) {
                decoded.push_back(static_cast<char>((high << 4) | low));
                index += 2;
                continue;
            }
        }
        decoded.push_back(value[index] == '+' ? ' ' : value[index]);
    }
    return decoded;
}

std::string queryValue(const std::string& url, const std::string& key) {
    const auto queryStart = url.find('?');
    if (queryStart == std::string::npos) return {};
    std::istringstream query(url.substr(queryStart + 1));
    std::string pair;
    while (std::getline(query, pair, '&')) {
        const auto separator = pair.find('=');
        if (separator != std::string::npos && pair.substr(0, separator) == key)
            return urlDecode(pair.substr(separator + 1));
    }
    return {};
}

std::string htmlEscape(const std::string& value) {
    std::string escaped;
    for (char character : value) {
        switch (character) {
        case '&': escaped += "&amp;"; break;
        case '<': escaped += "&lt;"; break;
        case '>': escaped += "&gt;"; break;
        case '"': escaped += "&quot;"; break;
        case '\'': escaped += "&#39;"; break;
        default: escaped += character; break;
        }
    }
    return escaped;
}

std::string base64Url(const unsigned char* bytes, std::size_t length) {
    static constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string encoded;
    encoded.reserve((length * 4 + 2) / 3);
    for (std::size_t index = 0; index < length; index += 3) {
        const unsigned int first = bytes[index];
        const unsigned int second = index + 1 < length ? bytes[index + 1] : 0;
        const unsigned int third = index + 2 < length ? bytes[index + 2] : 0;
        encoded.push_back(alphabet[first >> 2]);
        encoded.push_back(alphabet[((first & 3) << 4) | (second >> 4)]);
        if (index + 1 < length) encoded.push_back(alphabet[((second & 15) << 2) | (third >> 6)]);
        if (index + 2 < length) encoded.push_back(alphabet[third & 63]);
    }
    return encoded;
}

std::string trackChangeErrorLabel(unsigned int status) {
    if (status == 401) return "Sign in again";
    if (status == 403) return "Premium required";
    if (status == 404) return "Start Spotify first";
    if (status == 429) return "Spotify busy. Try again";
    if (status >= 500) return "Spotify unavailable";
    return "Track change failed";
}

std::string trackChangeExceptionLabel(const std::string& message) {
    if (message.find("Connect Spotify") != std::string::npos) return "Connect Spotify";
    if (message.find("expired") != std::string::npos) return "Sign in again";
    return "Track change failed";
}

std::string playbackErrorLabel(const std::string& message) {
    if (message.find("HTTP 404") != std::string::npos) return "Open Spotify";
    if (message.find("HTTP 401") != std::string::npos || message.find("expired") != std::string::npos) return "Sign in again";
    if (message.find("HTTP 403") != std::string::npos) return "Check account";
    if (message.find("HTTP 429") != std::string::npos) return "Try again";
    if (message.find("Connect Spotify") != std::string::npos) return "Connect Spotify";
    return "Check Spotify";
}

}
