#include "SpotifyHelpers.h"

#include <iomanip>
#include <exception>
#include <sstream>
#include <limits>

namespace SpotifyHelpers {

namespace {

int getHexDigit(char characterValue) {

    if (characterValue >= '0' && characterValue <= '9')
        return characterValue - '0';
    if (characterValue >= 'a' && characterValue <= 'f')
        return characterValue - 'a' + 10;
    if (characterValue >= 'A' && characterValue <= 'F')
        return characterValue - 'A' + 10;
    return -1;
}

} // namespace

std::string urlEncode(const std::string& textToEncode) {

    std::ostringstream encodedText;

    encodedText << std::uppercase << std::hex;

    for (unsigned char inputByte : textToEncode) {

        if ((inputByte >= 'a' && inputByte <= 'z') || (inputByte >= 'A' && inputByte <= 'Z') ||
            (inputByte >= '0' && inputByte <= '9') || inputByte == '-' || inputByte == '_' ||
            inputByte == '.' || inputByte == '~') {

            encodedText << inputByte;

        } else {

            encodedText << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(inputByte);

        }

    }
    return encodedText.str();
}

std::string urlDecode(const std::string& textToDecode) {

    std::string decodedText;

    for (std::size_t characterIndex = 0; characterIndex < textToDecode.size(); ++characterIndex) {

        if (textToDecode[characterIndex] == '%' && characterIndex + 2 < textToDecode.size()) {

            const int highNibble = getHexDigit(textToDecode[characterIndex + 1]);

            const int lowNibble = getHexDigit(textToDecode[characterIndex + 2]);

            if (highNibble >= 0 && lowNibble >= 0) {

                decodedText.push_back(static_cast<char>((highNibble << 4) | lowNibble));

                characterIndex += 2;

                continue;

            }

        }
        decodedText.push_back(textToDecode[characterIndex] == '+' ? ' '
                                                                  : textToDecode[characterIndex]);

    }
    return decodedText;
}

std::string extractQueryParameter(const std::string& requestUrl, const std::string& parameterName) {

    const auto queryStartPosition = requestUrl.find('?');

    if (queryStartPosition == std::string::npos)
        return {};
    std::istringstream queryStream(requestUrl.substr(queryStartPosition + 1));

    std::string parameterPair;

    while (std::getline(queryStream, parameterPair, '&')) {

        const auto equalsSignPosition = parameterPair.find('=');

        if (equalsSignPosition != std::string::npos &&
            parameterPair.substr(0, equalsSignPosition) == parameterName)
            return urlDecode(parameterPair.substr(equalsSignPosition + 1));
    }
    return {};
}

std::string htmlEscape(const std::string& textToEscape) {

    std::string escapedText;

    for (char inputCharacter : textToEscape) {

        switch (inputCharacter) {

        case '&':
            escapedText += "&amp;";

            break;

        case '<':
            escapedText += "&lt;";

            break;

        case '>':
            escapedText += "&gt;";

            break;

        case '"':
            escapedText += "&quot;";

            break;

        case '\'':
            escapedText += "&#39;";

            break;

        default:
            escapedText += inputCharacter;

            break;

        }

    }
    return escapedText;
}

std::string encodeBase64Url(const unsigned char* inputBytes, std::size_t inputByteCount) {

    static constexpr char BASE64_URL_ALPHABET[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

    std::string encodedText;

    encodedText.reserve((inputByteCount * 4 + 2) / 3);

    for (std::size_t byteIndex = 0; byteIndex < inputByteCount; byteIndex += 3) {

        const unsigned int firstByte = inputBytes[byteIndex];

        const unsigned int secondByte =
            byteIndex + 1 < inputByteCount ? inputBytes[byteIndex + 1] : 0;

        const unsigned int thirdByte =
            byteIndex + 2 < inputByteCount ? inputBytes[byteIndex + 2] : 0;

        encodedText.push_back(BASE64_URL_ALPHABET[firstByte >> 2]);

        encodedText.push_back(BASE64_URL_ALPHABET[((firstByte & 3) << 4) | (secondByte >> 4)]);

        if (byteIndex + 1 < inputByteCount)
            encodedText.push_back(BASE64_URL_ALPHABET[((secondByte & 15) << 2) | (thirdByte >> 6)]);

        if (byteIndex + 2 < inputByteCount)
            encodedText.push_back(BASE64_URL_ALPHABET[thirdByte & 63]);

    }
    return encodedText;
}

std::string createSpotifyErrorLabel(unsigned int httpStatusCode) {

    if (httpStatusCode == 0)
        return "Spotify offline";
    if (httpStatusCode == 401)
        return "Sign in";
    if (httpStatusCode == 403)
        return "Check access";
    if (httpStatusCode == 404)
        return "No device found";
    if (httpStatusCode == 429)
        return "Try again";
    if (httpStatusCode >= 500)
        return "Spotify offline";
    return "Request failed";
}

std::uint32_t parseRetryAfterSeconds(const std::string& headerValue,
                                    std::uint32_t fallbackSeconds) {

    if (headerValue.empty())
        return fallbackSeconds;

    std::uint64_t parsedSeconds = 0;

    for (const char digit : headerValue) {

        if (digit < '0' || digit > '9')
            return fallbackSeconds;

        const auto digitValue = static_cast<unsigned int>(digit - '0');

        if (parsedSeconds >
            (std::numeric_limits<std::uint32_t>::max() - digitValue) / 10)
            return fallbackSeconds;

        parsedSeconds = parsedSeconds * 10 + digitValue;

    }

    return static_cast<std::uint32_t>(parsedSeconds);
}

std::string createSpotifyExceptionLabel(const std::string& errorMessage) {

    if (errorMessage.find("Connect Spotify") != std::string::npos)
        return "Sign in";
    if (errorMessage.find("expired") != std::string::npos)
        return "Sign in";

    const auto statusStart = errorMessage.find("HTTP ");

    if (statusStart != std::string::npos) {

        try {

            const auto statusCode = static_cast<unsigned int>(
                std::stoul(errorMessage.substr(statusStart + 5)));

            return createSpotifyErrorLabel(statusCode);

        } catch (const std::exception&) {

        }

    }
    return "Spotify offline";
}

std::string createTrackChangeErrorLabel(unsigned int httpStatusCode) {

    return createSpotifyErrorLabel(httpStatusCode);
}

std::string createTrackChangeExceptionLabel(const std::string& errorMessage) {

    return createSpotifyExceptionLabel(errorMessage);
}

std::string createPlaybackErrorLabel(const std::string& errorMessage) {

    return createSpotifyExceptionLabel(errorMessage);
}

} // namespace SpotifyHelpers
