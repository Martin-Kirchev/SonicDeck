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

    verifyCondition(createTrackChangeErrorLabel(401) == "Sign in again", "401 label");

    verifyCondition(createTrackChangeErrorLabel(403) == "Premium required", "403 label");

    verifyCondition(createTrackChangeErrorLabel(404) == "Start Spotify first", "404 label");

    verifyCondition(createTrackChangeErrorLabel(429) == "Spotify busy. Try again", "429 label");

    verifyCondition(createTrackChangeErrorLabel(503) == "Spotify unavailable", "5xx label");

    verifyCondition(createTrackChangeErrorLabel(400) == "Track change failed",
                    "default HTTP label");

    verifyCondition(createTrackChangeExceptionLabel("Connect Spotify in the key inspector") ==
                        "Connect Spotify",
                    "not connected label");

    verifyCondition(createTrackChangeExceptionLabel("Spotify sign-in expired") == "Sign in again",
                    "expired sign-in label");

    verifyCondition(createTrackChangeExceptionLabel("unexpected failure") == "Track change failed",
                    "default exception label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 404") ==
                        "Open Spotify",
                    "playback 404 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 401") ==
                        "Sign in again",
                    "playback 401 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 403") ==
                        "Check account",
                    "playback 403 label");

    verifyCondition(createPlaybackErrorLabel("Spotify playback command returned HTTP 429") ==
                        "Try again",
                    "playback 429 label");

    verifyCondition(createPlaybackErrorLabel("Connect Spotify first") == "Connect Spotify",
                    "playback disconnected label");

    verifyCondition(createPlaybackErrorLabel("unexpected failure") == "Check Spotify",
                    "default playback label");

    std::cout << "Spotify helper behavior passed.\n";

    return 0;

}
