#include "SonicDeckAction.h"

#include "SpotifyAuth.h"
#include "SpotifyClient.h"
#include "SpotifyHelpers.h"

#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <string>
#include <thread>

namespace {

class WinsockSession {

  public:
    WinsockSession() {

        if (WSAStartup(MAKEWORD(2, 2), &startupData) != 0)
            throw std::runtime_error("Could not start local sign-in callback.");

        isStarted = true;

    }

    ~WinsockSession() {

        if (isStarted)
            WSACleanup();

    }

  private:
    WSADATA startupData{};

    bool isStarted = false;
};

class ScopedSocket {

  public:
    explicit ScopedSocket(SOCKET socketHandle = INVALID_SOCKET) : socketValue(socketHandle) {

    }

    ~ScopedSocket() {

        reset();

    }

    SOCKET get() const {

        return socketValue;

    }

    void reset(SOCKET replacementSocket = INVALID_SOCKET) {

        if (socketValue != INVALID_SOCKET)
            closesocket(socketValue);

        socketValue = replacementSocket;

    }

  private:
    SOCKET socketValue;
};

void setAuthStatusSafely(const char* statusMessage) noexcept {

    try {

        SpotifyAuth::setStatus(statusMessage);

    } catch (...) {

    }

}

} // namespace

void SonicDeckAction::stopSignInThread() {

    std::lock_guard signInLock(signInThreadMutex);

    if (signInThread.joinable()) {

        SpotifyAuth::cancelSignIn();

        signInThread.join();

    }

}

void SonicDeckAction::connectSpotify() {

    const auto spotifyClientId = getSpotifyClientId();

    std::lock_guard signInLock(signInThreadMutex);

    if (SpotifyAuth::isSignInInProgress())
        return;

    if (signInThread.joinable())
        signInThread.join();

    if (!SpotifyAuth::tryBeginSignIn())
        return;
    const auto signInGeneration = SpotifyAuth::generation();

    try {

        setSpotifyAuthStatus("Opening Spotify sign-in in your browser…");

        signInThread = std::thread([spotifyClientId, signInGeneration]() {

        struct SignInCompletion {

            ~SignInCompletion() {

                SpotifyAuth::finishSignIn();

            }

        } signInCompletion;

        const auto reportConnectionStatus = [](const char* statusMessage) {

            setAuthStatusSafely(statusMessage);

        };

        try {

            WinsockSession winsockSession;

            ScopedSocket callbackServerSocket(socket(AF_INET, SOCK_STREAM, IPPROTO_TCP));

            if (callbackServerSocket.get() == INVALID_SOCKET)
                throw std::runtime_error("Could not open local sign-in callback.");

            BOOL shouldReuseSocketAddress = TRUE;

            setsockopt(callbackServerSocket.get(), SOL_SOCKET, SO_REUSEADDR,
                       (const char*)&shouldReuseSocketAddress, sizeof(shouldReuseSocketAddress));

            sockaddr_in callbackServerAddress{};

            callbackServerAddress.sin_family = AF_INET;

            callbackServerAddress.sin_port = htons(43821);

            inet_pton(AF_INET, "127.0.0.1", &callbackServerAddress.sin_addr);

            if (bind(callbackServerSocket.get(), (sockaddr*)&callbackServerAddress,
                     sizeof(callbackServerAddress)) == SOCKET_ERROR ||
                listen(callbackServerSocket.get(), 1) == SOCKET_ERROR) {

                throw std::runtime_error("Port 43821 is busy; close the other app and try again.");

            }
            const auto pkceVerifier = SpotifyAuth::generateRandomString(64);

            const auto oauthState = SpotifyAuth::generateRandomString(32);

            const auto pkceChallenge = SpotifyAuth::createPkceChallenge(pkceVerifier);

            const std::string authorizationUrl =
                "https://accounts.spotify.com/authorize?client_id=" +
                SpotifyHelpers::urlEncode(spotifyClientId) +
                "&response_type=code&redirect_uri=" + SpotifyHelpers::urlEncode(SpotifyAuth::REDIRECT_URI) +
                "&scope=" + SpotifyHelpers::urlEncode(SpotifyAuth::SPOTIFY_SCOPES) + "&state=" + oauthState +
                "&code_challenge_method=S256&code_challenge=" + pkceChallenge;

            ShellExecuteW(nullptr, L"open", SpotifyAuth::toWideString(authorizationUrl).c_str(), nullptr,
                          nullptr, SW_SHOWNORMAL);

            const auto signInDeadline = std::chrono::steady_clock::now() + std::chrono::minutes(3);

            ScopedSocket callbackClientSocket;

            std::string authorizationCode;

            std::string callbackState;

            std::string callbackError;

            while (true) {

                if (SpotifyAuth::generation() != signInGeneration) {

                    throw std::runtime_error("Spotify sign-in was cancelled.");

                }
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                    signInDeadline - std::chrono::steady_clock::now());

                if (remaining.count() <= 0) {

                    throw std::runtime_error("Spotify sign-in timed out.");

                }
                fd_set readableSocketSet;

                FD_ZERO(&readableSocketSet);

                FD_SET(callbackServerSocket.get(), &readableSocketSet);

                const auto waitDurationMilliseconds = std::min<long long>(remaining.count(), 250);

                timeval selectTimeout{static_cast<long>(waitDurationMilliseconds / 1000),
                                      static_cast<long>((waitDurationMilliseconds % 1000) * 1000)};

                const int readableSocketCount =
                    select(0, &readableSocketSet, nullptr, nullptr, &selectTimeout);

                if (readableSocketCount == 0)
                    continue;

                if (readableSocketCount < 0) {

                    throw std::runtime_error("Spotify sign-in callback failed.");

                }
                callbackClientSocket.reset(accept(callbackServerSocket.get(), nullptr, nullptr));

                if (callbackClientSocket.get() == INVALID_SOCKET) {

                    throw std::runtime_error("Spotify sign-in callback failed.");

                }
                char callbackRequestBuffer[8192]{};

                const int callbackRequestByteCount =
                    recv(callbackClientSocket.get(), callbackRequestBuffer,
                         sizeof(callbackRequestBuffer) - 1, 0);

                if (callbackRequestByteCount <= 0) {

                    callbackClientSocket.reset();

                    continue;

                }
                const std::string callbackRequestText(callbackRequestBuffer,
                                                      callbackRequestByteCount);

                const auto requestLineFirstSpace = callbackRequestText.find(' ');

                const auto requestLineSecondSpace = callbackRequestText.find(
                    ' ', requestLineFirstSpace == std::string::npos ? requestLineFirstSpace
                                                                    : requestLineFirstSpace + 1);

                if (requestLineFirstSpace == std::string::npos ||
                    requestLineSecondSpace == std::string::npos) {

                    SpotifyAuth::replyToBrowser(callbackClientSocket.get(),
                                   "Invalid Spotify sign-in callback. You can close this tab.");

                    callbackClientSocket.reset();

                    continue;

                }
                const auto callbackTarget = callbackRequestText.substr(
                    requestLineFirstSpace + 1, requestLineSecondSpace - requestLineFirstSpace - 1);

                authorizationCode = SpotifyHelpers::extractQueryParameter(callbackTarget, "code");

                callbackState = SpotifyHelpers::extractQueryParameter(callbackTarget, "state");

                callbackError = SpotifyHelpers::extractQueryParameter(callbackTarget, "error");

                if (callbackState != oauthState) {

                    SpotifyAuth::replyToBrowser(callbackClientSocket.get(),
                                   "This callback does not match the current sign-in. "
                                   "Please finish the newest Spotify sign-in tab.");

                    callbackClientSocket.reset();

                    continue;

                }
                break;

            }
            callbackServerSocket.reset();

            try {

                if (callbackState != oauthState)
                    throw std::runtime_error("Spotify sign-in state check failed.");

                if (!callbackError.empty())
                    throw std::runtime_error("Spotify sign-in was cancelled.");

                if (authorizationCode.empty())
                    throw std::runtime_error("Spotify did not return an authorization code.");

                const auto refreshToken =
                    SpotifyClient::exchangeAuthorizationCode(spotifyClientId, authorizationCode, pkceVerifier);

                if (refreshToken.empty())
                    throw std::runtime_error("Spotify did not return a refresh token.");

                if (SpotifyAuth::generation() != signInGeneration)
                    throw std::runtime_error("Spotify sign-in was cancelled.");

                SpotifyClient::saveToken(refreshToken);

                SpotifyClient::invalidatePlaybackCache();

                SpotifyAuth::replyToBrowser(callbackClientSocket.get(), "Spotify connected successfully.");

                reportConnectionStatus("Spotify connected successfully.");

            } catch (const std::exception&) {

                const bool isSignInCanceled = SpotifyAuth::generation() != signInGeneration;

                SpotifyAuth::replyToBrowser(callbackClientSocket.get(), isSignInCanceled
                                                         ? "Spotify sign-in canceled."
                                                         : "Spotify sign-in failed. Return to "
                                                           "Stream Dock and try again.");

                reportConnectionStatus(isSignInCanceled
                                           ? "Spotify sign-in canceled."
                                           : "Spotify sign-in failed. Return to Stream Dock and "
                                             "try again.");

            }
            callbackClientSocket.reset();

        } catch (const std::exception&) {

            reportConnectionStatus(
                SpotifyAuth::generation() != signInGeneration
                    ? "Spotify sign-in canceled."
                    : "Spotify sign-in failed. Return to Stream Dock and try again.");

        }
        catch (...) {

            reportConnectionStatus("Spotify sign-in failed. Return to Stream Dock and try again.");

        }

        });

    } catch (const std::exception&) {

        SpotifyAuth::finishSignIn();

        setAuthStatusSafely("Spotify sign-in failed. Return to Stream Dock and try again.");

        return;

    } catch (...) {

        SpotifyAuth::finishSignIn();

        setAuthStatusSafely("Spotify sign-in failed. Return to Stream Dock and try again.");

        return;

    }

    try {

        SendToPropertyInspector({{"status", "Opening Spotify sign-in in your browser…"},
                                 {"connected", !SpotifyClient::loadToken().empty()},
                                 {"connecting", true}});

    } catch (...) {

        setAuthStatusSafely("Spotify sign-in is in progress.");

    }

}

