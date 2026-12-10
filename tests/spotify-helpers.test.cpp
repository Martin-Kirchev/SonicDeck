#include "SpotifyHelpers.h"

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

    verifyCondition(createSpotifyErrorLabel(401) == "Sign in to Spotify", "401 label");

    verifyCondition(createSpotifyErrorLabel(403) == "Check Spotify access", "403 label");

    verifyCondition(createSpotifyErrorLabel(404) == "No active device", "404 label");

    verifyCondition(createSpotifyErrorLabel(429) == "Try again soon", "429 label");

    verifyCondition(createSpotifyErrorLabel(503) == "Spotify unreachable", "5xx label");

    verifyCondition(createSpotifyErrorLabel(400) == "Spotify request failed",
                    "default HTTP label");

    verifyCondition(createSpotifyExceptionLabel("Connect Spotify in the key inspector") ==
                        "Sign in to Spotify",
                    "not connected label");

    verifyCondition(createSpotifyExceptionLabel("Spotify sign-in expired") == "Sign in to Spotify",
                    "expired sign-in label");

    verifyCondition(createSpotifyExceptionLabel("Spotify HTTPS request failed") ==
                        "Spotify unreachable",
                    "unreachable exception label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 404") ==
                        "No active device",
                    "playback 404 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 401") ==
                        "Sign in to Spotify",
                    "playback 401 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 403") ==
                        "Check Spotify access",
                    "playback 403 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 429") ==
                        "Try again soon",
                    "playback 429 label");

    verifyCondition(createPlaybackErrorLabel("Connect Spotify first") == "Sign in to Spotify",
                    "playback disconnected label");

    verifyCondition(createPlaybackErrorLabel("unexpected failure") == "Spotify unreachable",
                    "default playback label");

    std::cout << "Spotify helper behavior passed.\n";

    return 0;
}
