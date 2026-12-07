#include "SpotifyHelpers.h"

#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    using namespace SpotifyHelpers;
    check(urlEncode("AZaz09-_.~ /&") == "AZaz09-_.~%20%2F%26", "URL encoding");
    check(urlDecode("hello+world%21%2f%XZ%") == "hello world!/%XZ%", "URL decoding");
    check(queryValue("http://localhost/callback?state=a%2Bb&code=x%3Dy", "code") == "x=y", "query extraction and decoding");
    check(queryValue("http://localhost/callback", "code").empty(), "missing query value");
    check(htmlEscape("<&>\"'") == "&lt;&amp;&gt;&quot;&#39;", "HTML escaping");
    const unsigned char bytes[] = {0xfb, 0xff};
    check(base64Url(bytes, sizeof(bytes)) == "-_8", "Base64URL encoding");
    check(base64Url(nullptr, 0).empty(), "empty Base64URL encoding");
    check(trackChangeErrorLabel(401) == "Sign in again", "401 label");
    check(trackChangeErrorLabel(403) == "Premium required", "403 label");
    check(trackChangeErrorLabel(404) == "Start Spotify first", "404 label");
    check(trackChangeErrorLabel(429) == "Spotify busy. Try again", "429 label");
    check(trackChangeErrorLabel(503) == "Spotify unavailable", "5xx label");
    check(trackChangeErrorLabel(400) == "Track change failed", "default HTTP label");
    check(trackChangeExceptionLabel("Connect Spotify in the key inspector") == "Connect Spotify", "not connected label");
    check(trackChangeExceptionLabel("Spotify sign-in expired") == "Sign in again", "expired sign-in label");
    check(trackChangeExceptionLabel("unexpected failure") == "Track change failed", "default exception label");
    check(playbackErrorLabel("Spotify playback command returned HTTP 404") == "Open Spotify", "playback 404 label");
    check(playbackErrorLabel("Spotify playback command returned HTTP 401") == "Sign in again", "playback 401 label");
    check(playbackErrorLabel("Spotify playback command returned HTTP 403") == "Check account", "playback 403 label");
    check(playbackErrorLabel("Spotify playback command returned HTTP 429") == "Try again", "playback 429 label");
    check(playbackErrorLabel("Connect Spotify first") == "Connect Spotify", "playback disconnected label");
    check(playbackErrorLabel("unexpected failure") == "Check Spotify", "default playback label");
    std::cout << "Spotify helper behavior passed.\n";
    return 0;
}
