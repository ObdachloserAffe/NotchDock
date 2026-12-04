#include "clock_letter_paths.h"

#include <dwrite.h>
#include <wincodec.h>
#include <filesystem>
#include <iostream>
#include <vector>

namespace {

using Microsoft::WRL::ComPtr;
using namespace desktop_clock;
constexpr int panelWidth = 2440, headerHeight = 75, rowHeight = 264;
constexpr int sheetWidth = 2 * panelWidth;
constexpr int panelHeight = headerHeight + static_cast<int>(std::size(weekdays)) * rowHeight;
constexpr int sheetHeight = 2 * panelHeight;
constexpr float posterSize = 160;
constexpr float sampleSizes[]{dayHeight, dayHeight * 1.5f};
constexpr PCWSTR sampleLabels[]{L"100%", L"150%"};

bool word(ID2D1Factory& factory, ID2D1RenderTarget& target, ID2D1SolidColorBrush& brush,
          std::wstring_view value, float center, float top, float em, LetterStyle style, const std::array<Glyph, 15>& table) {
    struct Letter { float left; ComPtr<ID2D1TransformedGeometry> path; };
    std::vector<Letter> letters;
    float width{};
    for (size_t i = 0; i < value.size(); ++i) {
        const auto* glyph = findGlyph(value[i], table);
        if (!glyph) return false;
        if (i) width += em * letterGap(value[i - 1], value[i], style);
        auto path = makePath(factory, *glyph, em, style);
        if (!path) return false;
        letters.push_back({width, std::move(path)});
        width += em * glyph->advance * style.widthScale;
    }
    const auto stroke = makeStroke(factory, style.cap);
    if (!stroke) return false;
    const float left = center - width / 2;
    const float scale = em / dayHeight;
    const auto layer = [&](float dx, float dy, D2D1_COLOR_F color) {
        brush.SetColor(color);
        for (const auto& letter : letters) {
            target.SetTransform(D2D1::Matrix3x2F::Translation(left + letter.left + dx * scale, top + dy * scale));
            target.DrawGeometry(letter.path.Get(), &brush, style.stroke * scale, stroke.Get());
        }
    };
    for (const auto& shadow : clockShadow) layer(shadow.x, shadow.y, D2D1::ColorF(0, shadow.opacity));
    layer(0, 0, D2D1::ColorF(0xFFFFFF));
    target.SetTransform(D2D1::Matrix3x2F::Identity());
    return true;
}

bool drawSheet(ID2D1Factory& factory, IDWriteFactory& text, ID2D1RenderTarget& target) {
    ComPtr<IDWriteTextFormat> label;
    ComPtr<ID2D1SolidColorBrush> brush;
    if (FAILED(target.CreateSolidColorBrush(D2D1::ColorF(0xFFFFFF), brush.GetAddressOf())) ||
        FAILED(text.CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 22, L"en-US", label.GetAddressOf())) ||
        FAILED(label->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER))) return false;
    const auto caption = [&](std::wstring_view text, D2D1_RECT_F bounds, unsigned color) {
        brush->SetColor(D2D1::ColorF(color));
        target.DrawText(text.data(), static_cast<UINT32>(text.size()), label.Get(), bounds, brush.Get());
    };
    target.BeginDraw();
    target.Clear(D2D1::ColorF(0x151C26));
    brush->SetColor(D2D1::ColorF(0xC0C9CE));
    target.FillRectangle(D2D1::RectF(0, panelHeight, sheetWidth, sheetHeight), brush.Get());
    bool ok = true;
    for (int panel = 0; panel < 4; ++panel) {
        const bool light = panel >= 2;
        const bool bold = panel % 2 != 0;
        const float left = bold ? panelWidth : 0;
        const float origin = light ? panelHeight : 0;
        const auto style = bold ? boldStyle : clockStyle;
        const auto& table = bold ? boldGlyphs : glyphs;
        const unsigned ink = light ? 0x18202B : 0xDFE8EF;
        caption(bold ? L"B  |  14% STROKE  /  1.0 GAP" : L"A  |  12% STROKE  /  0.7 GAP",
                {left, origin + 14, left + panelWidth, origin + 45}, ink);
        for (size_t row = 0; row < std::size(weekdays); ++row) {
            const float top = origin + static_cast<float>(headerHeight + row * rowHeight);
            if (!word(factory, target, *brush.Get(), weekdays[row], left + panelWidth / 2,
                      top, posterSize, style, table)) ok = false;
            for (size_t i = 0; i < std::size(sampleSizes); ++i) {
                constexpr float cellWidth = panelWidth / static_cast<float>(std::size(sampleSizes));
                const float cell = left + i * cellWidth;
                if (!word(factory, target, *brush.Get(), weekdays[row], cell + cellWidth / 2,
                          top + 164, sampleSizes[i], style, table)) ok = false;
                caption(sampleLabels[i], {cell, top + 225, cell + cellWidth, top + 254}, ink);
            }
        }
    }
    return SUCCEEDED(target.EndDraw()) && ok;
}

bool writePng(IWICImagingFactory& wic, IWICBitmap& image, const std::filesystem::path& path) {
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(wic.CreateStream(stream.GetAddressOf())) &&
        SUCCEEDED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(wic.CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.GetAddressOf())) &&
        SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(frame.GetAddressOf(), nullptr)) &&
        SUCCEEDED(frame->Initialize(nullptr)) &&
        SUCCEEDED(frame->SetSize(sheetWidth, sheetHeight)) &&
        SUCCEEDED(frame->SetPixelFormat(&format)) &&
        SUCCEEDED(frame->WriteSource(&image, nullptr)) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

bool run(const std::filesystem::path& output) {
    ComPtr<ID2D1Factory> drawing;
    ComPtr<IDWriteFactory> text;
    ComPtr<IWICImagingFactory> wic;
    ComPtr<IWICBitmap> image;
    ComPtr<ID2D1RenderTarget> target;
    return SUCCEEDED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, drawing.GetAddressOf())) &&
        SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(text.GetAddressOf()))) &&
        SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(wic.GetAddressOf()))) &&
        SUCCEEDED(wic->CreateBitmap(sheetWidth, sheetHeight, GUID_WICPixelFormat32bppPBGRA,
            WICBitmapCacheOnLoad, image.GetAddressOf())) &&
        SUCCEEDED(drawing->CreateWicBitmapRenderTarget(image.Get(), D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_SOFTWARE,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96),
            target.GetAddressOf())) &&
        drawSheet(*drawing.Get(), *text.Get(), *target.Get()) && writePng(*wic.Get(), *image.Get(), output);
}

}

int wmain() {
    std::error_code error;
    const auto directory = std::filesystem::temp_directory_path(error);
    if (error || FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;
    const auto path = directory / L"NotchDock-glyphsheet.png";
    const bool ok = run(path);
    CoUninitialize();
    if (!ok) {
        std::wcerr << L"Could not write " << path.native() << L'\n';
        return 2;
    }
    std::wcout << path.native() << L'\n';
    return 0;
}
