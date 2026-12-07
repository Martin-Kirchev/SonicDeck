#include "SonicDeckAction.h"
#include "SpotifyHelpers.h"

#include "StreamDockCPPSDK/StreamDockSDK/HSDLogger.h"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#include <dpapi.h>
#include <gdiplus.h>
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <fstream>
#include <mutex>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <vector>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "gdiplus.lib")

namespace {
constexpr char REDIRECT_URI[] = "http://127.0.0.1:43821/callback";
constexpr char SPOTIFY_CLIENT_ID[] = "6522f30ace80424c826eb949b9a6cdbe";
constexpr wchar_t TOKEN_PATH[] = L"\\SonicDeck\\spotify-token.bin";
constexpr char SPOTIFY_SCOPES[] = "user-modify-playback-state user-read-playback-state";
std::mutex tokenFileMutex;
std::atomic<bool> spotifySignInInProgress{false};
std::atomic<unsigned long long> authGeneration{0};
std::mutex sharedAuthStatusMutex;
std::string sharedAuthStatusMessage = "Spotify is disconnected.";
std::mutex accessTokenMutex;
std::string cachedClientId;
std::string cachedAccessToken;
std::chrono::steady_clock::time_point cachedAccessTokenExpiry{};

void setSharedAuthStatus(const std::string& statusMessage) {
    std::lock_guard sharedStatusLock(sharedAuthStatusMutex);
    sharedAuthStatusMessage = statusMessage;
}

std::string getSharedAuthStatus() {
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

std::string createTrackTextImage(const std::string& trackTitle, const std::string& artistNames) {
    using namespace Gdiplus;
    static std::once_flag gdiplusStartupOnce;
    static ULONG_PTR gdiplusStartupToken = 0;
    static Status startupStatus = GenericError;
    std::call_once(gdiplusStartupOnce, [&]() {
        GdiplusStartupInput gdiplusStartupOptions;
        startupStatus = GdiplusStartup(&gdiplusStartupToken, &gdiplusStartupOptions, nullptr);
    });
    if (startupStatus != Ok)
        throw std::runtime_error("Could not initialize track text rendering.");

    Bitmap bitmap(144, 144, PixelFormat32bppARGB);
    Graphics graphics(&bitmap);
    graphics.SetSmoothingMode(SmoothingModeAntiAlias);
    graphics.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    graphics.Clear(Color(255, 20, 24, 31));
    FontFamily fontFamily(L"Segoe UI");
    SolidBrush brush(Color(255, 244, 246, 250));
    const auto drawTrackTextLine = [&](const std::string& lineText, int topPixel,
                                       int textBoxHeightPixels, int maximumFontSize,
                                       INT fontStyle) {
        if (lineText.empty())
            return;
        const auto wideLineText = toWideString(lineText);
        RectF textBounds(8.0f, static_cast<REAL>(topPixel), 128.0f,
                         static_cast<REAL>(textBoxHeightPixels));
        StringFormat textFormat;
        textFormat.SetFormatFlags(StringFormatFlagsNoWrap);
        textFormat.SetTrimming(StringTrimmingEllipsisCharacter);
        textFormat.SetAlignment(StringAlignmentCenter);
        textFormat.SetLineAlignment(StringAlignmentCenter);
        int selectedFontSize = 9;
        for (int fontSize = maximumFontSize; fontSize >= 9; --fontSize) {
            Font candidateFont(&fontFamily, static_cast<REAL>(fontSize), fontStyle, UnitPixel);
            RectF measured{};
            graphics.MeasureString(
                wideLineText.c_str(), static_cast<INT>(wideLineText.size()), &candidateFont,
                RectF(0, 0, 1024, static_cast<REAL>(textBoxHeightPixels)), &textFormat, &measured);
            if (measured.Width <= textBounds.Width) {
                selectedFontSize = fontSize;
                break;
            }
        }
        Font selectedFont(&fontFamily, static_cast<REAL>(selectedFontSize), fontStyle, UnitPixel);
        graphics.DrawString(wideLineText.c_str(), static_cast<INT>(wideLineText.size()),
                            &selectedFont, textBounds, &textFormat, &brush);
    };
    drawTrackTextLine(trackTitle, 24, 42, 23, FontStyleBold);
    drawTrackTextLine(artistNames, 76, 38, 17, FontStyleRegular);

    IStream* imageMemoryStream = nullptr;
    if (FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &imageMemoryStream)))
        throw std::runtime_error("Could not encode track text image.");
    constexpr CLSID PNG_ENCODER_CLSID{
        0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    if (bitmap.Save(imageMemoryStream, &PNG_ENCODER_CLSID, nullptr) != Ok) {
        imageMemoryStream->Release();
        throw std::runtime_error("Could not encode track text image.");
    }
    STATSTG imageStreamStatistics{};
    if (FAILED(imageMemoryStream->Stat(&imageStreamStatistics, STATFLAG_NONAME)) ||
        imageStreamStatistics.cbSize.HighPart != 0) {
        imageMemoryStream->Release();
        throw std::runtime_error("Could not read track text image.");
    }
    LARGE_INTEGER streamStartPosition{};
    if (FAILED(imageMemoryStream->Seek(streamStartPosition, STREAM_SEEK_SET, nullptr))) {
        imageMemoryStream->Release();
        throw std::runtime_error("Could not read track text image.");
    }
    std::vector<unsigned char> pngBytes(static_cast<size_t>(imageStreamStatistics.cbSize.LowPart));
    ULONG bytesRead = 0;
    const HRESULT readResult =
        imageMemoryStream->Read(pngBytes.data(), static_cast<ULONG>(pngBytes.size()), &bytesRead);
    imageMemoryStream->Release();
    if (FAILED(readResult) || bytesRead != pngBytes.size())
        throw std::runtime_error("Could not read track text image.");
    DWORD encodedBufferSize = 0;
    if (!CryptBinaryToStringA(pngBytes.data(), static_cast<DWORD>(pngBytes.size()),
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr,
                              &encodedBufferSize))
        throw std::runtime_error("Could not encode track text image.");
    std::string encodedImage(encodedBufferSize, '\0');
    if (!CryptBinaryToStringA(pngBytes.data(), static_cast<DWORD>(pngBytes.size()),
                              CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, encodedImage.data(),
                              &encodedBufferSize))
        throw std::runtime_error("Could not encode track text image.");
    while (!encodedImage.empty() && encodedImage.back() == '\0')
        encodedImage.pop_back();
    return "data:image/png;base64," + encodedImage;
}

std::string generateRandomString(size_t characterCount) {
    std::string randomCharacters(characterCount, '\0');
    if (BCryptGenRandom(nullptr, (PUCHAR)randomCharacters.data(), (ULONG)characterCount,
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0)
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
        BCryptGetProperty(hashAlgorithm, BCRYPT_OBJECT_LENGTH, (PUCHAR)&hashObjectSize,
                          sizeof(hashObjectSize), &propertyValueSize, 0))
        throw std::runtime_error("SHA-256 unavailable");
    hashObjectBuffer.resize(hashObjectSize);
    if (BCryptCreateHash(hashAlgorithm, &challengeHashHandle, hashObjectBuffer.data(),
                         hashObjectSize, nullptr, 0, 0) ||
        BCryptHashData(challengeHashHandle, (PUCHAR)pkceVerifier.data(), (ULONG)pkceVerifier.size(),
                       0) ||
        BCryptFinishHash(challengeHashHandle, challengeDigest.data(), (ULONG)challengeDigest.size(),
                         0))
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
    size_t bytesSent = 0;
    while (bytesSent < httpResponse.size()) {
        const int sendResult = send(clientSocket, httpResponse.data() + bytesSent,
                                    (int)(httpResponse.size() - bytesSent), 0);
        if (sendResult <= 0)
            break;
        bytesSent += (size_t)sendResult;
    }
}

std::wstring getTokenFilePath() {
    wchar_t* appDataPathPointer = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appDataPathPointer) != S_OK)
        return {};
    const std::wstring tokenFilePath = std::wstring(appDataPathPointer) + TOKEN_PATH;
    CoTaskMemFree(appDataPathPointer);
    const std::wstring tokenDirectoryPath =
        tokenFilePath.substr(0, tokenFilePath.find_last_of(L'\\'));
    CreateDirectoryW(tokenDirectoryPath.c_str(), nullptr);
    return tokenFilePath;
}

void saveTokenUnlocked(const std::string& refreshToken) {
    DATA_BLOB plaintextTokenBlob{(DWORD)refreshToken.size(), (BYTE*)refreshToken.data()};
    DATA_BLOB encryptedTokenBlob{};
    if (!CryptProtectData(&plaintextTokenBlob, L"SonicDeck Spotify refresh token", nullptr, nullptr,
                          nullptr, CRYPTPROTECT_UI_FORBIDDEN, &encryptedTokenBlob))
        throw std::runtime_error("Could not protect Spotify token");
    std::ofstream tokenFile(getTokenFilePath(), std::ios::binary | std::ios::trunc);
    if (!tokenFile) {
        LocalFree(encryptedTokenBlob.pbData);
        throw std::runtime_error("Could not save Spotify sign-in token.");
    }
    tokenFile.write((char*)encryptedTokenBlob.pbData, encryptedTokenBlob.cbData);
    const bool tokenWasSaved = tokenFile.good();
    LocalFree(encryptedTokenBlob.pbData);
    if (!tokenWasSaved)
        throw std::runtime_error("Could not save Spotify sign-in token.");
}

std::string loadTokenUnlocked() {
    std::ifstream tokenFile(getTokenFilePath(), std::ios::binary);
    if (!tokenFile)
        return {};
    std::vector<char> encryptedTokenBytes((std::istreambuf_iterator<char>(tokenFile)), {});
    DATA_BLOB encryptedTokenBlob{(DWORD)encryptedTokenBytes.size(),
                                 (BYTE*)encryptedTokenBytes.data()};
    DATA_BLOB plaintextTokenBlob{};
    if (!CryptUnprotectData(&encryptedTokenBlob, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &plaintextTokenBlob))
        return {};
    std::string refreshToken((char*)plaintextTokenBlob.pbData, plaintextTokenBlob.cbData);
    LocalFree(plaintextTokenBlob.pbData);
    return refreshToken;
}

void saveToken(const std::string& refreshToken) {
    std::lock_guard accessTokenCacheLock(accessTokenMutex);
    {
        std::lock_guard refreshTokenFileLock(tokenFileMutex);
        saveTokenUnlocked(refreshToken);
    }
    cachedClientId.clear();
    cachedAccessToken.clear();
    cachedAccessTokenExpiry = {};
}

std::string loadToken() {
    std::lock_guard tokenFileLock(tokenFileMutex);
    return loadTokenUnlocked();
}

void deleteToken() {
    std::lock_guard accessTokenCacheLock(accessTokenMutex);
    cachedClientId.clear();
    cachedAccessToken.clear();
    cachedAccessTokenExpiry = {};
    {
        std::lock_guard refreshTokenFileLock(tokenFileMutex);
        const auto tokenFilePath = getTokenFilePath();
        if (tokenFilePath.empty())
            throw std::runtime_error("Could not locate Spotify token storage.");
        if (!DeleteFileW(tokenFilePath.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
            throw std::runtime_error("Could not remove Spotify sign-in token.");
    }
}

struct HttpResponse {
    DWORD statusCode = 0;
    std::string responseBody;
};

struct PlaybackCache {
    std::mutex mutex;
    std::string clientId;
    HttpResponse playbackResponse;
    std::chrono::steady_clock::time_point updated{};
    bool valid = false;
};

PlaybackCache& getSharedPlaybackCache() {
    static PlaybackCache sharedPlaybackCacheInstance;
    return sharedPlaybackCacheInstance;
}

HttpResponse sendHttpRequest(const wchar_t* hostName, const wchar_t* requestPath,
                             const wchar_t* httpMethod, const std::string& accessToken,
                             const std::string& requestBody,
                             const wchar_t* additionalHeaders = nullptr,
                             DWORD timeoutMilliseconds = 15000) {
    HINTERNET httpSession = WinHttpOpen(L"SonicDeck/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!httpSession)
        throw std::runtime_error("Could not initialize HTTPS");
    WinHttpSetTimeouts(httpSession, (int)timeoutMilliseconds, (int)timeoutMilliseconds,
                       (int)timeoutMilliseconds, (int)timeoutMilliseconds);
    HINTERNET httpConnection =
        WinHttpConnect(httpSession, hostName, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET httpRequest =
        httpConnection ? WinHttpOpenRequest(httpConnection, httpMethod, requestPath, nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                            WINHTTP_FLAG_SECURE)
                       : nullptr;
    if (!httpRequest) {
        if (httpConnection)
            WinHttpCloseHandle(httpConnection);
        WinHttpCloseHandle(httpSession);
        throw std::runtime_error("Could not create HTTPS request");
    }
    std::wstring requestHeaders = L"Accept: application/json\r\n";
    if (!accessToken.empty())
        requestHeaders += L"Authorization: Bearer " + toWideString(accessToken) + L"\r\n";
    if (additionalHeaders)
        requestHeaders += additionalHeaders;
    const BOOL requestSucceeded =
        WinHttpSendRequest(httpRequest, requestHeaders.c_str(), (DWORD)requestHeaders.size(),
                           requestBody.empty() ? WINHTTP_NO_REQUEST_DATA
                                               : (LPVOID)requestBody.data(),
                           (DWORD)requestBody.size(), (DWORD)requestBody.size(), 0) &&
        WinHttpReceiveResponse(httpRequest, nullptr);
    HttpResponse httpResponse;
    if (requestSucceeded) {
        DWORD statusCodeBufferSize = sizeof(httpResponse.statusCode);
        WinHttpQueryHeaders(httpRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &httpResponse.statusCode,
                            &statusCodeBufferSize, WINHTTP_NO_HEADER_INDEX);
        DWORD availableByteCount = 0;
        while (WinHttpQueryDataAvailable(httpRequest, &availableByteCount) && availableByteCount) {
            std::string responseChunk(availableByteCount, '\0');
            DWORD responseChunkByteCount = 0;
            if (!WinHttpReadData(httpRequest, responseChunk.data(), availableByteCount,
                                 &responseChunkByteCount))
                break;
            responseChunk.resize(responseChunkByteCount);
            httpResponse.responseBody += responseChunk;
        }
    }
    WinHttpCloseHandle(httpRequest);
    WinHttpCloseHandle(httpConnection);
    WinHttpCloseHandle(httpSession);
    if (!requestSucceeded)
        throw std::runtime_error("Spotify HTTPS request failed");
    return httpResponse;
}

std::string exchangeAuthorizationCode(const std::string& clientId,
                                      const std::string& authorizationCode,
                                      const std::string& pkceVerifier) {
    const std::string tokenRequestBody =
        "client_id=" + SpotifyHelpers::urlEncode(clientId) +
        "&grant_type=authorization_code&code=" + SpotifyHelpers::urlEncode(authorizationCode) +
        "&redirect_uri=" + SpotifyHelpers::urlEncode(REDIRECT_URI) +
        "&code_verifier=" + SpotifyHelpers::urlEncode(pkceVerifier);
    const auto tokenResponse =
        sendHttpRequest(L"accounts.spotify.com", L"/api/token", L"POST", {}, tokenRequestBody,
                        L"Content-Type: application/x-www-form-urlencoded\r\n");
    if (tokenResponse.statusCode != 200)
        throw std::runtime_error("Spotify token exchange was rejected (HTTP " +
                                 std::to_string(tokenResponse.statusCode) + ")");
    const auto tokenResponseJson = nlohmann::json::parse(tokenResponse.responseBody);
    return tokenResponseJson.value("refresh_token", std::string{});
}

std::string getAccessToken(const std::string& clientId, DWORD timeoutMilliseconds = 15000) {
    std::lock_guard accessTokenCacheLock(accessTokenMutex);
    const auto currentTime = std::chrono::steady_clock::now();
    if (cachedClientId == clientId && !cachedAccessToken.empty() &&
        currentTime + std::chrono::seconds(60) < cachedAccessTokenExpiry)
        return cachedAccessToken;
    const std::string refreshToken = loadToken();
    if (refreshToken.empty())
        throw std::runtime_error("Connect Spotify in the key inspector first");
    const std::string refreshRequestBody =
        "client_id=" + SpotifyHelpers::urlEncode(clientId) +
        "&grant_type=refresh_token&refresh_token=" + SpotifyHelpers::urlEncode(refreshToken);
    const auto tokenResponse = sendHttpRequest(
        L"accounts.spotify.com", L"/api/token", L"POST", {}, refreshRequestBody,
        L"Content-Type: application/x-www-form-urlencoded\r\n", timeoutMilliseconds);
    if (tokenResponse.statusCode != 200)
        throw std::runtime_error("Spotify sign-in expired. Connect again in the key inspector.");
    const auto tokenResponseJson = nlohmann::json::parse(tokenResponse.responseBody);
    if (tokenResponseJson.contains("refresh_token")) {
        std::lock_guard refreshTokenFileLock(tokenFileMutex);
        saveTokenUnlocked(tokenResponseJson["refresh_token"].get<std::string>());
    }
    cachedClientId = clientId;
    cachedAccessToken = tokenResponseJson.at("access_token").get<std::string>();
    cachedAccessTokenExpiry =
        currentTime + std::chrono::seconds(tokenResponseJson.value("expires_in", 3600));
    return cachedAccessToken;
}

HttpResponse getCurrentPlayback(const std::string& clientId) {
    auto& playbackCache = getSharedPlaybackCache();
    std::lock_guard cacheLock(playbackCache.mutex);
    if (playbackCache.valid && playbackCache.clientId == clientId &&
        std::chrono::steady_clock::now() - playbackCache.updated < std::chrono::milliseconds(1900))
        return playbackCache.playbackResponse;
    const auto accessToken = getAccessToken(clientId, 3000);
    const auto playbackResponse = sendHttpRequest(L"api.spotify.com", L"/v1/me/player", L"GET",
                                                  accessToken, {}, nullptr, 3000);
    playbackCache.clientId = clientId;
    playbackCache.playbackResponse = playbackResponse;
    playbackCache.updated = std::chrono::steady_clock::now();
    playbackCache.valid = true;
    return playbackResponse;
}

void invalidatePlaybackCache() {
    auto& playbackCache = getSharedPlaybackCache();
    std::lock_guard cacheLock(playbackCache.mutex);
    playbackCache.valid = false;
}
} // namespace

SonicDeckAction::SonicDeckAction(HSDConnectionManager* connectionManager,
                                 const std::string& actionId, const std::string& actionContext,
                                 bool shouldShowTrack, bool isTrackSkipAction,
                                 bool isPreviousTrackAction, bool shouldLaunchSpotify)
    : HSDAction(connectionManager, actionId, actionContext), trackDisplayEnabled(shouldShowTrack),
      isTrackSkipAction(isTrackSkipAction), isPreviousTrackAction(isPreviousTrackAction),
      isOpenSpotifyAction(shouldLaunchSpotify) {
}

SonicDeckAction::~SonicDeckAction() {
    stopPollingThread();
}

std::string SonicDeckAction::getSpotifyClientId() {
    return SPOTIFY_CLIENT_ID;
}

void SonicDeckAction::WillAppear(const nlohmann::json&) {
    lastDisplayedPlaybackState = -1;
    startPlaybackPolling();
}

void SonicDeckAction::DidReceiveSettings(const nlohmann::json&) {
}

void SonicDeckAction::SendToPlugin(const nlohmann::json& actionPayload) {
    const auto pluginEventName = actionPayload.value("event", std::string{});
    if (pluginEventName == "status") {
        const bool isSignInInProgress = spotifySignInInProgress.load();
        const bool isSpotifyConnected = !loadToken().empty();
        const std::string authStatusMessage = isSignInInProgress ? "Spotify sign-in is in progress…"
                                              : isSpotifyConnected ? "Spotify is connected."
                                                                   : getSpotifyAuthStatus();
        SendToPropertyInspector({{"status", authStatusMessage},
                                 {"connected", isSpotifyConnected},
                                 {"connecting", isSignInInProgress}});
        return;
    }
    if (pluginEventName == "disconnect") {
        ++authGeneration;
        try {
            deleteToken();
            invalidatePlaybackCache();
            setSpotifyAuthStatus("Spotify disconnected.");
            SendToPropertyInspector({{"status", getSpotifyAuthStatus()},
                                     {"connected", false},
                                     {"connecting", spotifySignInInProgress.load()}});
        } catch (const std::exception&) {
            invalidatePlaybackCache();
            setSpotifyAuthStatus("Could not disconnect Spotify. Please try again.");
            SendToPropertyInspector({{"status", getSpotifyAuthStatus()},
                                     {"connected", !loadToken().empty()},
                                     {"connecting", spotifySignInInProgress.load()}});
        }
        return;
    }
    if (pluginEventName == "connect")
        connectSpotify();
}

void SonicDeckAction::setSpotifyAuthStatus(const std::string& statusMessage) {
    setSharedAuthStatus(statusMessage);
}

std::string SonicDeckAction::getSpotifyAuthStatus() {
    return getSharedAuthStatus();
}

void SonicDeckAction::stopPollingThread() {
    shouldStopPolling = true;
    if (playbackPollingThread.joinable())
        playbackPollingThread.join();
}

void SonicDeckAction::startPlaybackPolling() {
    stopPollingThread();
    shouldStopPolling = false;
    if (trackDisplayEnabled)
        setTrackTextDisplay("Connect Spotify", {});
    else if (isTrackSkipAction) {
        SetState(0);
        lastDisplayedPlaybackState = 0;
        SetTitle(loadToken().empty()     ? "Connect Spotify"
                 : isPreviousTrackAction ? "Previous Track"
                                         : "Next Track");
    } else {
        SetState(0);
        lastDisplayedPlaybackState = 0;
        SetTitle("Play / Pause");
    }
    playbackPollingThread = std::thread([this]() {
        while (!shouldStopPolling) {
            if (!isActionBusy.load()) {
                std::unique_lock playbackRequestLock(playbackRequestMutex, std::try_to_lock);
                const auto spotifyClientId = getSpotifyClientId();
                if (playbackRequestLock.owns_lock() && !loadToken().empty() &&
                    !isActionBusy.load()) {
                    try {
                        const auto playbackResponse = getCurrentPlayback(spotifyClientId);
                        if (!shouldStopPolling && !isActionBusy.load()) {
                            if (playbackResponse.statusCode == 204) {
                                if (trackDisplayEnabled)
                                    setTrackTextDisplay("No track playing", {});
                                else if (!isTrackSkipAction)
                                    setNoPlaybackDisplay();
                            } else if (playbackResponse.statusCode == 200) {
                                const auto playback =
                                    nlohmann::json::parse(playbackResponse.responseBody);
                                const bool isPlaying = playback.value("is_playing", false);
                                const bool hasContext =
                                    !playback.value("item", nlohmann::json()).is_null() ||
                                    !playback.value("context", nlohmann::json()).is_null();
                                if (trackDisplayEnabled)
                                    setTrackDisplay(playback);
                                else if (!isTrackSkipAction) {
                                    if (!isPlaying && !hasContext)
                                        setNoPlaybackDisplay();
                                    else
                                        setPlaybackDisplay(isPlaying, false);
                                }
                            } else if (trackDisplayEnabled) {
                                setTrackTextDisplay(
                                    playbackResponse.statusCode == 401   ? "Sign in again"
                                    : playbackResponse.statusCode == 403 ? "Check Spotify access"
                                                                         : "Spotify unavailable",
                                    {});
                            }
                        }
                    } catch (const std::exception&) {
                        if (trackDisplayEnabled && !shouldStopPolling && !isActionBusy.load())
                            setTrackTextDisplay("Spotify unavailable", {});
                    }
                } else if (playbackRequestLock.owns_lock() && loadToken().empty() &&
                           !isActionBusy.load()) {
                    if (trackDisplayEnabled)
                        setTrackTextDisplay("Connect Spotify", {});
                    else
                        SetTitle(isTrackSkipAction
                                     ? (isPreviousTrackAction ? "Previous Track" : "Next Track")
                                     : "Connect Spotify");
                }
            }
            for (int pollDelayIteration = 0; pollDelayIteration < 20 && !shouldStopPolling;
                 ++pollDelayIteration)
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
}

void SonicDeckAction::WillDisAppear(const nlohmann::json&) {
    stopPollingThread();
}

void SonicDeckAction::connectSpotify() {
    const auto spotifyClientId = getSpotifyClientId();
    if (spotifySignInInProgress.exchange(true))
        return;
    const auto signInGeneration = authGeneration.load();
    setSpotifyAuthStatus("Opening Spotify sign-in in your browser…");
    std::thread([spotifyClientId, signInGeneration]() {
        const auto reportConnectionStatus = [](const std::string& statusMessage) {
            setSharedAuthStatus(statusMessage);
        };
        try {
            WSADATA winsockStartupData{};
            if (WSAStartup(MAKEWORD(2, 2), &winsockStartupData) != 0)
                throw std::runtime_error("Could not start local sign-in callback.");
            SOCKET callbackServerSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (callbackServerSocket == INVALID_SOCKET)
                throw std::runtime_error("Could not open local sign-in callback.");
            BOOL shouldReuseSocketAddress = TRUE;
            setsockopt(callbackServerSocket, SOL_SOCKET, SO_REUSEADDR,
                       (const char*)&shouldReuseSocketAddress, sizeof(shouldReuseSocketAddress));
            sockaddr_in callbackServerAddress{};
            callbackServerAddress.sin_family = AF_INET;
            callbackServerAddress.sin_port = htons(43821);
            inet_pton(AF_INET, "127.0.0.1", &callbackServerAddress.sin_addr);
            if (bind(callbackServerSocket, (sockaddr*)&callbackServerAddress,
                     sizeof(callbackServerAddress)) == SOCKET_ERROR ||
                listen(callbackServerSocket, 1) == SOCKET_ERROR) {
                closesocket(callbackServerSocket);
                WSACleanup();
                throw std::runtime_error("Port 43821 is busy; close the other app and try again.");
            }
            const auto pkceVerifier = generateRandomString(64);
            const auto oauthState = generateRandomString(32);
            const auto pkceChallenge = createPkceChallenge(pkceVerifier);
            const std::string authorizationUrl =
                "https://accounts.spotify.com/authorize?client_id=" +
                SpotifyHelpers::urlEncode(spotifyClientId) +
                "&response_type=code&redirect_uri=" + SpotifyHelpers::urlEncode(REDIRECT_URI) +
                "&scope=" + SpotifyHelpers::urlEncode(SPOTIFY_SCOPES) + "&state=" + oauthState +
                "&code_challenge_method=S256&code_challenge=" + pkceChallenge;
            ShellExecuteW(nullptr, L"open", toWideString(authorizationUrl).c_str(), nullptr,
                          nullptr, SW_SHOWNORMAL);
            const auto signInDeadline = std::chrono::steady_clock::now() + std::chrono::minutes(3);
            SOCKET callbackClientSocket = INVALID_SOCKET;
            std::string authorizationCode;
            std::string callbackState;
            std::string callbackError;
            while (true) {
                if (authGeneration.load() != signInGeneration) {
                    closesocket(callbackServerSocket);
                    WSACleanup();
                    throw std::runtime_error("Spotify sign-in was cancelled.");
                }
                const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
                    signInDeadline - std::chrono::steady_clock::now());
                if (remaining.count() <= 0) {
                    closesocket(callbackServerSocket);
                    WSACleanup();
                    throw std::runtime_error("Spotify sign-in timed out.");
                }
                fd_set readableSocketSet;
                FD_ZERO(&readableSocketSet);
                FD_SET(callbackServerSocket, &readableSocketSet);
                const auto waitDurationMilliseconds = std::min<long long>(remaining.count(), 250);
                timeval selectTimeout{static_cast<long>(waitDurationMilliseconds / 1000),
                                      static_cast<long>((waitDurationMilliseconds % 1000) * 1000)};
                const int readableSocketCount =
                    select(0, &readableSocketSet, nullptr, nullptr, &selectTimeout);
                if (readableSocketCount == 0)
                    continue;
                if (readableSocketCount < 0) {
                    closesocket(callbackServerSocket);
                    WSACleanup();
                    throw std::runtime_error("Spotify sign-in callback failed.");
                }
                callbackClientSocket = accept(callbackServerSocket, nullptr, nullptr);
                if (callbackClientSocket == INVALID_SOCKET) {
                    closesocket(callbackServerSocket);
                    WSACleanup();
                    throw std::runtime_error("Spotify sign-in callback failed.");
                }
                char callbackRequestBuffer[8192]{};
                const int callbackRequestByteCount =
                    recv(callbackClientSocket, callbackRequestBuffer,
                         sizeof(callbackRequestBuffer) - 1, 0);
                if (callbackRequestByteCount <= 0) {
                    closesocket(callbackClientSocket);
                    callbackClientSocket = INVALID_SOCKET;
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
                    replyToBrowser(callbackClientSocket,
                                   "Invalid Spotify sign-in callback. You can close this tab.");
                    closesocket(callbackClientSocket);
                    callbackClientSocket = INVALID_SOCKET;
                    continue;
                }
                const auto callbackTarget = callbackRequestText.substr(
                    requestLineFirstSpace + 1, requestLineSecondSpace - requestLineFirstSpace - 1);
                authorizationCode = SpotifyHelpers::extractQueryParameter(callbackTarget, "code");
                callbackState = SpotifyHelpers::extractQueryParameter(callbackTarget, "state");
                callbackError = SpotifyHelpers::extractQueryParameter(callbackTarget, "error");
                if (callbackState != oauthState) {
                    replyToBrowser(callbackClientSocket,
                                   "This callback does not match the current sign-in. "
                                   "Please finish the newest Spotify sign-in tab.");
                    closesocket(callbackClientSocket);
                    callbackClientSocket = INVALID_SOCKET;
                    continue;
                }
                break;
            }
            closesocket(callbackServerSocket);
            try {
                if (callbackState != oauthState)
                    throw std::runtime_error("Spotify sign-in state check failed.");
                if (!callbackError.empty())
                    throw std::runtime_error("Spotify sign-in was cancelled.");
                if (authorizationCode.empty())
                    throw std::runtime_error("Spotify did not return an authorization code.");
                const auto refreshToken =
                    exchangeAuthorizationCode(spotifyClientId, authorizationCode, pkceVerifier);
                if (refreshToken.empty())
                    throw std::runtime_error("Spotify did not return a refresh token.");
                if (authGeneration.load() != signInGeneration)
                    throw std::runtime_error("Spotify sign-in was cancelled.");
                saveToken(refreshToken);
                invalidatePlaybackCache();
                replyToBrowser(callbackClientSocket, "Spotify connected successfully.");
                reportConnectionStatus("Spotify connected successfully.");
            } catch (const std::exception&) {
                const bool isSignInCanceled = authGeneration.load() != signInGeneration;
                replyToBrowser(callbackClientSocket, isSignInCanceled
                                                         ? "Spotify sign-in canceled."
                                                         : "Spotify sign-in failed. Return to "
                                                           "Stream Dock and try again.");
                reportConnectionStatus(isSignInCanceled
                                           ? "Spotify sign-in canceled."
                                           : "Spotify sign-in failed. Return to Stream Dock and "
                                             "try again.");
            }
            closesocket(callbackClientSocket);
            WSACleanup();
        } catch (const std::exception&) {
            reportConnectionStatus(
                authGeneration.load() != signInGeneration
                    ? "Spotify sign-in canceled."
                    : "Spotify sign-in failed. Return to Stream Dock and try again.");
        }
        spotifySignInInProgress = false;
    }).detach();
    SendToPropertyInspector({{"status", "Opening Spotify sign-in in your browser…"},
                             {"connected", !loadToken().empty()},
                             {"connecting", true}});
}

void SonicDeckAction::KeyUp(const nlohmann::json&) {
    if (isOpenSpotifyAction) {
        launchSpotify();
        return;
    }
    if (spotifySignInInProgress.load())
        return;
    if (loadToken().empty()) {
        SetTitle("Connect Spotify");
        ShowAlert();
        return;
    }
    if (trackDisplayEnabled)
        return;
    if (isTrackSkipAction)
        skipToAdjacentTrack();
    else
        togglePlayback();
}

void SonicDeckAction::launchSpotify() {
    struct WindowSearch {
        HWND spotifyWindowHandle = nullptr;
    } spotifyWindowSearch;

    EnumWindows(
        [](HWND enumeratedWindow, LPARAM windowSearchContext) -> BOOL {
            if (!IsWindowVisible(enumeratedWindow))
                return TRUE;
            DWORD spotifyProcessId = 0;
            GetWindowThreadProcessId(enumeratedWindow, &spotifyProcessId);
            HANDLE spotifyProcess =
                OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, spotifyProcessId);
            if (!spotifyProcess)
                return TRUE;
            wchar_t spotifyExecutablePath[MAX_PATH]{};
            DWORD executablePathLength = MAX_PATH;
            const bool spotifyExecutableFound =
                QueryFullProcessImageNameW(spotifyProcess, 0, spotifyExecutablePath,
                                           &executablePathLength) != FALSE;
            CloseHandle(spotifyProcess);
            if (!spotifyExecutableFound || _wcsicmp(wcsrchr(spotifyExecutablePath, L'\\')
                                                        ? wcsrchr(spotifyExecutablePath, L'\\') + 1
                                                        : spotifyExecutablePath,
                                                    L"Spotify.exe") != 0)
                return TRUE;
            auto* windowSearchResult = reinterpret_cast<WindowSearch*>(windowSearchContext);
            windowSearchResult->spotifyWindowHandle = enumeratedWindow;
            return FALSE;
        },
        reinterpret_cast<LPARAM>(&spotifyWindowSearch));
    if (spotifyWindowSearch.spotifyWindowHandle) {
        ShowWindow(spotifyWindowSearch.spotifyWindowHandle, SW_RESTORE);
        SetForegroundWindow(spotifyWindowSearch.spotifyWindowHandle);
        return;
    }
    ShellExecuteW(nullptr, L"open", L"spotify:", nullptr, nullptr, SW_SHOWNORMAL);
}

void SonicDeckAction::skipToAdjacentTrack() {
    if (isActionBusy.exchange(true))
        return;
    std::lock_guard playbackRequestLock(playbackRequestMutex);
    SetTitle(isPreviousTrackAction ? "Going back…" : "Skipping…");
    try {
        const auto accessToken = getAccessToken(getSpotifyClientId());
        const auto trackChangeResponse = sendHttpRequest(
            L"api.spotify.com",
            isPreviousTrackAction ? L"/v1/me/player/previous" : L"/v1/me/player/next", L"POST",
            accessToken, {});
        invalidatePlaybackCache();
        if (trackChangeResponse.statusCode != 204) {
            const std::string trackChangeErrorTitle =
                SpotifyHelpers::createTrackChangeErrorLabel(trackChangeResponse.statusCode);
            SetTitle(trackChangeErrorTitle);
            ShowAlert();
            HSDLogger::LogMessage("Spotify track change request failed.");
        } else {
            SetTitle(isPreviousTrackAction ? "Previous track" : "Next track");
        }
    } catch (const std::exception& trackChangeException) {
        const std::string exceptionMessage = trackChangeException.what();
        const std::string trackChangeErrorTitle =
            SpotifyHelpers::createTrackChangeExceptionLabel(exceptionMessage);
        SetTitle(trackChangeErrorTitle);
        ShowAlert();
        HSDLogger::LogMessage("Spotify track change request failed.");
    }
    isActionBusy = false;
}

void SonicDeckAction::setPlaybackDisplay(bool isPlaying, bool shouldUpdateTitle) {
    // State 0 shows the play glyph (paused); state 1 shows pause bars (playing).
    const int nextPlaybackState = isPlaying ? 1 : 0;
    const int previousPlaybackState = lastDisplayedPlaybackState.exchange(nextPlaybackState);
    if (previousPlaybackState != nextPlaybackState)
        SetState(nextPlaybackState);
    if (shouldUpdateTitle || previousPlaybackState != nextPlaybackState)
        SetTitle(isPlaying ? "Playing" : "Paused");
}

void SonicDeckAction::setNoPlaybackDisplay() {
    const int previousPlaybackState = lastDisplayedPlaybackState.exchange(0);
    if (previousPlaybackState != 0)
        SetState(0);
    SetTitle("Start in Spotify");
}

void SonicDeckAction::setTrackDisplay(const nlohmann::json& playbackSnapshot) {
    const auto trackItem = playbackSnapshot.value("item", nlohmann::json());
    if (trackItem.is_null() || !trackItem.is_object()) {
        setTrackTextDisplay("No track playing", {});
        return;
    }
    const auto trackTitle = trackItem.value("name", std::string{});
    std::string artistNames;
    const auto trackArtistList = trackItem.value("artists", nlohmann::json::array());
    if (trackArtistList.is_array())
        for (const auto& artistObject : trackArtistList) {
            if (!artistObject.is_object())
                continue;
            const auto artistName = artistObject.value("name", std::string{});
            if (artistName.empty())
                continue;
            if (!artistNames.empty())
                artistNames += ", ";
            artistNames += artistName;
        }
    if (trackTitle.empty()) {
        setTrackTextDisplay("No track playing", {});
        return;
    }
    setTrackTextDisplay(trackTitle, artistNames);
}

void SonicDeckAction::setTrackTextDisplay(const std::string& trackTitle,
                                          const std::string& artistNames) {
    if (displayedTrackTitle == trackTitle && displayedArtistNames == artistNames)
        return;
    displayedTrackTitle = trackTitle;
    displayedArtistNames = artistNames;
    try {
        SetImage(createTrackTextImage(trackTitle, artistNames));
        SetTitle("");
    } catch (const std::exception&) {
        SetTitle(trackTitle + (artistNames.empty() ? std::string{} : "\n" + artistNames));
        HSDLogger::LogMessage("Could not render Spotify track information.");
    }
}

void SonicDeckAction::togglePlayback() {
    if (trackDisplayEnabled)
        return;
    const auto spotifyClientId = getSpotifyClientId();
    if (spotifyClientId.empty()) {
        SetTitle("Set Client ID");
        ShowAlert();
        return;
    }
    if (isActionBusy.exchange(true))
        return;
    std::lock_guard playbackRequestLock(playbackRequestMutex);
    SetTitle("Working…");

    bool shouldPlaybackBeActive = false;
    std::string accessToken;
    auto resumeWithoutSnapshot = [this, &accessToken]() {
        // If Spotify has a remembered playback context, this resumes it even
        // when GET /me/player currently has no snapshot. With no device/context
        // Spotify can return 404; that is an idle state, not a button failure.
        const auto resumeResponse =
            sendHttpRequest(L"api.spotify.com", L"/v1/me/player/play", L"PUT", accessToken, {});
        invalidatePlaybackCache();
        if (resumeResponse.statusCode == 204)
            setPlaybackDisplay(true);
        else if (resumeResponse.statusCode == 404)
            setNoPlaybackDisplay();
        else
            throw std::runtime_error("Spotify could not start playback (HTTP " +
                                     std::to_string(resumeResponse.statusCode) + ")");
    };
    try {
        accessToken = getAccessToken(spotifyClientId);
        const auto playbackResponse =
            sendHttpRequest(L"api.spotify.com", L"/v1/me/player", L"GET", accessToken, {});
        if (playbackResponse.statusCode == 204) {
            resumeWithoutSnapshot();
            isActionBusy = false;
            return;
        }
        if (playbackResponse.statusCode != 200) {
            throw std::runtime_error("Could not read Spotify playback (HTTP " +
                                     std::to_string(playbackResponse.statusCode) + ")");
        }

        const auto playbackSnapshot = nlohmann::json::parse(playbackResponse.responseBody);
        const bool isCurrentlyPlaying = playbackSnapshot.value("is_playing", false);
        const bool hasPlaybackContext =
            !playbackSnapshot.value("item", nlohmann::json()).is_null() ||
            !playbackSnapshot.value("context", nlohmann::json()).is_null();
        if (!isCurrentlyPlaying && !hasPlaybackContext) {
            resumeWithoutSnapshot();
            isActionBusy = false;
            return;
        }
        shouldPlaybackBeActive = !isCurrentlyPlaying;

        try {
            const auto playbackCommandResponse = sendHttpRequest(
                L"api.spotify.com",
                shouldPlaybackBeActive ? L"/v1/me/player/play" : L"/v1/me/player/pause", L"PUT",
                accessToken, {});
            invalidatePlaybackCache();
            if (playbackCommandResponse.statusCode != 204) {
                throw std::runtime_error("Spotify playback command returned HTTP " +
                                         std::to_string(playbackCommandResponse.statusCode));
            }
            setPlaybackDisplay(shouldPlaybackBeActive);
        } catch (const std::exception& commandError) {
            invalidatePlaybackCache();
            // A timeout can happen after Spotify has already applied the command.
            // Read state once before showing an error so a lost response does not
            // leave a false warning on a key whose playback actually changed.
            bool playbackMatchesRequestedState = false;
            for (int confirmationAttempt = 0;
                 confirmationAttempt < 3 && !playbackMatchesRequestedState; ++confirmationAttempt) {
                if (confirmationAttempt > 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(250));
                try {
                    const auto confirmedPlaybackResponse = sendHttpRequest(
                        L"api.spotify.com", L"/v1/me/player", L"GET", accessToken, {});
                    playbackMatchesRequestedState =
                        confirmedPlaybackResponse.statusCode == 200
                            ? nlohmann::json::parse(confirmedPlaybackResponse.responseBody)
                                      .value("is_playing", false) == shouldPlaybackBeActive
                            : confirmedPlaybackResponse.statusCode == 204 &&
                                  !shouldPlaybackBeActive;
                } catch (const std::exception&) {
                    // Preserve the original command error if confirmation also fails.
                }
            }
            if (playbackMatchesRequestedState)
                setPlaybackDisplay(shouldPlaybackBeActive);
            else
                throw std::runtime_error(commandError.what());
        }
    } catch (const std::exception& e) {
        const std::string errorMessage = e.what();
        const std::string playbackErrorTitle =
            SpotifyHelpers::createPlaybackErrorLabel(errorMessage);
        SetTitle(playbackErrorTitle);
        ShowAlert();
        // Never send exception text to the host logger; keep diagnostics
        // credential-free.
        HSDLogger::LogMessage("Spotify playback request failed.");
    }
    isActionBusy = false;
}
