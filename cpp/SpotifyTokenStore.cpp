#include "SpotifyTokenStore.h"

#include <windows.h>
#include <dpapi.h>
#include <shlobj.h>

#include <fstream>
#include <mutex>
#include <stdexcept>
#include <vector>

namespace SpotifyTokenStore {

namespace {

constexpr wchar_t TOKEN_PATH[] = L"\\SonicDeck\\spotify-token.bin";

std::mutex tokenFileMutex;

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

void saveUnlocked(const std::string& refreshToken) {

    DATA_BLOB plaintextTokenBlob{static_cast<DWORD>(refreshToken.size()),
                                 reinterpret_cast<BYTE*>(const_cast<char*>(refreshToken.data()))};

    DATA_BLOB encryptedTokenBlob{};

    if (!CryptProtectData(&plaintextTokenBlob, L"SonicDeck Spotify refresh token", nullptr, nullptr,
                          nullptr, CRYPTPROTECT_UI_FORBIDDEN, &encryptedTokenBlob))
        throw std::runtime_error("Could not protect Spotify token");

    std::ofstream tokenFile(getTokenFilePath(), std::ios::binary | std::ios::trunc);

    if (!tokenFile) {

        LocalFree(encryptedTokenBlob.pbData);

        throw std::runtime_error("Could not save Spotify sign-in token.");

    }
    tokenFile.write(reinterpret_cast<char*>(encryptedTokenBlob.pbData), encryptedTokenBlob.cbData);

    const bool tokenWasSaved = tokenFile.good();

    LocalFree(encryptedTokenBlob.pbData);

    if (!tokenWasSaved)
        throw std::runtime_error("Could not save Spotify sign-in token.");

}

std::string loadUnlocked() {

    std::ifstream tokenFile(getTokenFilePath(), std::ios::binary);

    if (!tokenFile)
        return {};

    std::vector<char> encryptedTokenBytes((std::istreambuf_iterator<char>(tokenFile)), {});

    DATA_BLOB encryptedTokenBlob{static_cast<DWORD>(encryptedTokenBytes.size()),
                                 reinterpret_cast<BYTE*>(encryptedTokenBytes.data())};

    DATA_BLOB plaintextTokenBlob{};

    if (!CryptUnprotectData(&encryptedTokenBlob, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &plaintextTokenBlob))
        return {};

    std::string refreshToken(reinterpret_cast<char*>(plaintextTokenBlob.pbData),
                             plaintextTokenBlob.cbData);

    LocalFree(plaintextTokenBlob.pbData);

    return refreshToken;

}

} // namespace

void save(const std::string& refreshToken) {

    std::lock_guard tokenFileLock(tokenFileMutex);

    saveUnlocked(refreshToken);

}

std::string load() {

    std::lock_guard tokenFileLock(tokenFileMutex);

    return loadUnlocked();

}

void remove() {

    std::lock_guard tokenFileLock(tokenFileMutex);

    const auto tokenFilePath = getTokenFilePath();

    if (tokenFilePath.empty())
        throw std::runtime_error("Could not locate Spotify token storage.");

    if (!DeleteFileW(tokenFilePath.c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND)
        throw std::runtime_error("Could not remove Spotify sign-in token.");

}

} // namespace SpotifyTokenStore
