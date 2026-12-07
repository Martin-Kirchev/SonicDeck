#include "TrackTextImageRenderer.h"

#include <windows.h>
#include <gdiplus.h>
#include <wincrypt.h>
#include <objbase.h>
#include <stdexcept>
#include <mutex>
#include <vector>

namespace TrackTextImageRenderer {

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


} // namespace TrackTextImageRenderer
