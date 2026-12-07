#include "SpotifyHttp.h"

#include <windows.h>
#include <winhttp.h>

#include <stdexcept>

namespace SpotifyHttp {

namespace {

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

} // namespace

Response sendRequest(const wchar_t* hostName, const wchar_t* requestPath,
                     const wchar_t* httpMethod, const std::string& accessToken,
                     const std::string& requestBody, const wchar_t* additionalHeaders,
                     std::uint32_t timeoutMilliseconds) {

    HINTERNET httpSession = WinHttpOpen(L"SonicDeck/0.2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);

    if (!httpSession)
        throw std::runtime_error("Could not initialize HTTPS");

    WinHttpSetTimeouts(httpSession, static_cast<int>(timeoutMilliseconds),
                       static_cast<int>(timeoutMilliseconds), static_cast<int>(timeoutMilliseconds),
                       static_cast<int>(timeoutMilliseconds));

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
        WinHttpSendRequest(httpRequest, requestHeaders.c_str(),
                           static_cast<DWORD>(requestHeaders.size()),
                           requestBody.empty() ? WINHTTP_NO_REQUEST_DATA
                                               : const_cast<char*>(requestBody.data()),
                           static_cast<DWORD>(requestBody.size()),
                           static_cast<DWORD>(requestBody.size()), 0) &&
        WinHttpReceiveResponse(httpRequest, nullptr);

    Response response;

    if (requestSucceeded) {

        DWORD statusCodeBufferSize = sizeof(response.statusCode);

        WinHttpQueryHeaders(httpRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &response.statusCode,
                            &statusCodeBufferSize, WINHTTP_NO_HEADER_INDEX);

        DWORD availableByteCount = 0;

        while (WinHttpQueryDataAvailable(httpRequest, &availableByteCount) && availableByteCount) {

            std::string responseChunk(availableByteCount, '\0');

            DWORD responseChunkByteCount = 0;

            if (!WinHttpReadData(httpRequest, responseChunk.data(), availableByteCount,
                                 &responseChunkByteCount))
                break;

            responseChunk.resize(responseChunkByteCount);

            response.responseBody += responseChunk;

        }

    }
    WinHttpCloseHandle(httpRequest);

    if (httpConnection)
        WinHttpCloseHandle(httpConnection);

    WinHttpCloseHandle(httpSession);

    if (!requestSucceeded)
        throw std::runtime_error("Spotify HTTPS request failed");

    return response;

}

} // namespace SpotifyHttp
