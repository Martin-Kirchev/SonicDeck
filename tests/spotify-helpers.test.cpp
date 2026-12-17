#include "SpotifyHelpers.h"
#include "TrackTextDisplayCache.h"

#include <iostream>
#include <stdexcept>

namespace {

void verifyCondition(bool isConditionSatisfied, const char* failureDescription) {

    if (!isConditionSatisfied)
        throw std::runtime_error(failureDescription);

}
} // namespace

int main() {

    using namespace SpotifyHelpers;

    verifyCondition(urlEncode("AZaz09-_.~ /&") == "AZaz09-_.~%20%2F%26", "URL encoding");

    verifyCondition(urlDecode("hello+world%21%2f%XZ%") == "hello world!/%XZ%", "URL decoding");

    verifyCondition(
        extractQueryParameter("http://localhost/callback?state=a%2Bb&code=x%3Dy", "code") == "x=y",
        "query extraction and decoding");

    verifyCondition(extractQueryParameter("http://localhost/callback", "code").empty(),
                    "missing query value");

    verifyCondition(htmlEscape("<&>\"'") == "&lt;&amp;&gt;&quot;&#39;", "HTML escaping");

    constexpr unsigned char BASE64_TEST_BYTES[] = {0xfb, 0xff};

    verifyCondition(encodeBase64Url(BASE64_TEST_BYTES, sizeof(BASE64_TEST_BYTES)) == "-_8",
                    "Base64URL encoding");

    verifyCondition(encodeBase64Url(nullptr, 0).empty(), "empty Base64URL encoding");

    verifyCondition(createSpotifyErrorLabel(401) == "Sign in", "401 label");

    verifyCondition(createSpotifyErrorLabel(403) == "Check access", "403 label");

    verifyCondition(createSpotifyErrorLabel(404) == "No device found", "404 label");

    verifyCondition(createSpotifyErrorLabel(429) == "Try again", "429 label");

    verifyCondition(createSpotifyErrorLabel(503) == "Spotify offline", "5xx label");

    verifyCondition(createSpotifyErrorLabel(0) == "Spotify offline",
                    "network failure label");

    verifyCondition(createSpotifyErrorLabel(400) == "Request failed",
                    "default HTTP label");

    verifyCondition(parseRetryAfterSeconds("12") == 12, "Retry-After seconds parsing");

    verifyCondition(parseRetryAfterSeconds("0") == 0, "zero Retry-After parsing");

    verifyCondition(parseRetryAfterSeconds("") == 1, "missing Retry-After fallback");

    verifyCondition(parseRetryAfterSeconds("invalid", 3) == 3,
                    "invalid Retry-After fallback");

    verifyCondition(parseRetryAfterSeconds("4294967296", 4) == 4,
                    "overflowing Retry-After fallback");

    verifyCondition(createSpotifyExceptionLabel("Connect Spotify in the key inspector") ==
                        "Sign in",
                    "not connected label");

    verifyCondition(createSpotifyExceptionLabel("Spotify sign-in expired") == "Sign in",
                    "expired sign-in label");

    verifyCondition(createSpotifyExceptionLabel("Spotify HTTPS request failed") ==
                        "Spotify offline",
                    "unreachable exception label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 404") ==
                        "No device found",
                    "playback 404 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 401") ==
                        "Sign in",
                    "playback 401 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 403") ==
                        "Check access",
                    "playback 403 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 429") ==
                        "Try again",
                    "playback 429 label");

    verifyCondition(createPlaybackErrorLabel("Connect Spotify first") == "Sign in",
                    "playback disconnected label");

    verifyCondition(createPlaybackErrorLabel("unexpected failure") == "Spotify offline",
                    "default playback label");

    TrackTextDisplayCache trackTextDisplayCache;

    trackTextDisplayCache.update("Current track", "Current artist");

    verifyCondition(trackTextDisplayCache.matches("Current track", "Current artist"),
                    "matching track display is cached");

    trackTextDisplayCache.clear();

    verifyCondition(!trackTextDisplayCache.matches("Current track", "Current artist"),
                    "track display cache invalidates when the action reappears");

    std::cout << "Spotify helper behavior passed.\n";

    return 0;
}
