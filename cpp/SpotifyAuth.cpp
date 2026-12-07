#include "SpotifyAuth.h"

#include "SpotifyHelpers.h"

#include <windows.h>
#include <bcrypt.h>

#include <mutex>
#include <stdexcept>
#include <vector>

namespace SpotifyAuth {

namespace {

constexpr char SPOTIFY_CLIENT_ID[] = "6522f30ace80424c826eb949b9a6cdbe";

std::atomic<bool> signInInProgress{false};

std::atomic<std::uint64_t> authGeneration{0};

std::mutex sharedAuthStatusMutex;

std::string sharedAuthStatusMessage = "Spotify is disconnected.";

} // namespace

const std::string& clientId() {

    static const std::string spotifyClientId = SPOTIFY_CLIENT_ID;

    return spotifyClientId;

}

bool tryBeginSignIn() {

    return !signInInProgress.exchange(true);

}

void finishSignIn() {

    signInInProgress = false;

}

bool isSignInInProgress() {

    return signInInProgress.load();

}

std::uint64_t generation() {

    return authGeneration.load();

}

void cancelSignIn() {

    ++authGeneration;

}

void setStatus(const std::string& statusMessage) {

    std::lock_guard sharedStatusLock(sharedAuthStatusMutex);

    sharedAuthStatusMessage = statusMessage;

}

std::string getStatus() {

    std::lock_guard sharedStatusLock(sharedAuthStatusMutex);

    return sharedAuthStatusMessage;

}

std::wstring toWideString(const std::string& utf8Text) {

    if (utf8Text.empty())
        return {};

    const int wideCharacterCount = MultiByteToWideChar(
        CP_UTF8, 0, utf8Text.data(), static_cast<int>(utf8Text.size()), nullptr, 0);

    std::wstring wideString(wideCharacterCount, L'\0');

    MultiByteToWideChar(CP_UTF8, 0, utf8Text.data(), static_cast<int>(utf8Text.size()),
                        wideString.data(), wideCharacterCount);

    return wideString;

}

std::string generateRandomString(std::size_t characterCount) {

    std::string randomCharacters(characterCount, '\0');

    if (BCryptGenRandom(nullptr, reinterpret_cast<PUCHAR>(randomCharacters.data()),
                        static_cast<ULONG>(characterCount), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
        throw std::runtime_error("Secure random generation failed");

    constexpr char PKCE_VERIFIER_ALPHABET[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~";

    for (char& randomCharacter : randomCharacters)
        randomCharacter = PKCE_VERIFIER_ALPHABET[static_cast<unsigned char>(randomCharacter) %
                                                 (sizeof(PKCE_VERIFIER_ALPHABET) - 1)];

    return randomCharacters;

}

std::string createPkceChallenge(const std::string& pkceVerifier) {

    BCRYPT_ALG_HANDLE hashAlgorithm = nullptr;

    BCRYPT_HASH_HANDLE challengeHashHandle = nullptr;

    DWORD hashObjectSize = 0;

    DWORD propertyValueSize = 0;

    std::vector<unsigned char> hashObjectBuffer;

    std::vector<unsigned char> challengeDigest(32);

    if (BCryptOpenAlgorithmProvider(&hashAlgorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) ||
        BCryptGetProperty(hashAlgorithm, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&hashObjectSize),
                          sizeof(hashObjectSize), &propertyValueSize, 0))
        throw std::runtime_error("SHA-256 unavailable");

    hashObjectBuffer.resize(hashObjectSize);

    if (BCryptCreateHash(hashAlgorithm, &challengeHashHandle, hashObjectBuffer.data(),
                         hashObjectSize, nullptr, 0, 0) ||
        BCryptHashData(challengeHashHandle, reinterpret_cast<PUCHAR>(
                                               const_cast<char*>(pkceVerifier.data())),
                       static_cast<ULONG>(pkceVerifier.size()), 0) ||
        BCryptFinishHash(challengeHashHandle, challengeDigest.data(),
                         static_cast<ULONG>(challengeDigest.size()), 0))
        throw std::runtime_error("PKCE challenge generation failed");

    BCryptDestroyHash(challengeHashHandle);

    BCryptCloseAlgorithmProvider(hashAlgorithm, 0);

    return SpotifyHelpers::encodeBase64Url(challengeDigest.data(), challengeDigest.size());

}

void replyToBrowser(SOCKET clientSocket, const std::string& browserMessage) {

    std::string responseBody =
        "<!doctype html><meta charset=\"utf-8\"><title>Sonic Deck</title><p>" +
        SpotifyHelpers::htmlEscape(browserMessage) +
        "</p><p>You can close this tab and return to Stream Dock.</p>";

    std::string httpResponse = "HTTP/1.1 200 OK\r\nContent-Type: text/html; "
                               "charset=utf-8\r\nConnection: close\r\nContent-Length: " +
                               std::to_string(responseBody.size()) + "\r\n\r\n" + responseBody;

    std::size_t bytesSent = 0;

    while (bytesSent < httpResponse.size()) {

        const int sendResult = send(clientSocket, httpResponse.data() + bytesSent,
                                    static_cast<int>(httpResponse.size() - bytesSent), 0);

        if (sendResult <= 0)
            break;

        bytesSent += static_cast<std::size_t>(sendResult);

    }

}

} // namespace SpotifyAuth
