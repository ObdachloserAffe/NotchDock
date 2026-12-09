#include "desktop_clock.h"
#include "clock_letter_paths.h"

#include <dwrite_1.h>
#include <wrl/client.h>
#include <algorithm>
#include <vector>

namespace desktop_clock {
namespace {

using Microsoft::WRL::ComPtr;
constexpr PCWSTR anurati = L"Anurati";
constexpr PCWSTR anuratiPro = L"Anurati Pro";
constexpr PCWSTR detailFamily = L"Bahnschrift";
constexpr PCWSTR systemFamily = L"Segoe UI";
constexpr float dayTop = 10, dateBaseline = 75, timeBaseline = 111, sideInset = 12;

struct Font {
    PCWSTR family{};
    ComPtr<IDWriteFontFace> face;
};

Font findFont(IDWriteFontCollection* collection, PCWSTR family, DWRITE_FONT_WEIGHT weight,
              DWRITE_FONT_STRETCH stretch = DWRITE_FONT_STRETCH_NORMAL) {
    UINT32 index{};
    BOOL exists{};
    ComPtr<IDWriteFontFamily> found;
    ComPtr<IDWriteFont> font;
    Font result;
    if (collection && SUCCEEDED(collection->FindFamilyName(family, &index, &exists)) && exists &&
        SUCCEEDED(collection->GetFontFamily(index, found.GetAddressOf())) &&
        SUCCEEDED(found->GetFirstMatchingFont(weight, stretch, DWRITE_FONT_STYLE_NORMAL, font.GetAddressOf())) &&
        SUCCEEDED(font->CreateFontFace(result.face.GetAddressOf()))) result.family = family;
    return result;
}

bool covers(const Font& font, UINT32 scalar) {
    UINT16 index{};
    return font.face && SUCCEEDED(font.face->GetGlyphIndices(&scalar, 1, &index)) && index != 0;
}

Font findAnurati(IDWriteFontCollection* collection) {
    auto pro = findFont(collection, anuratiPro, DWRITE_FONT_WEIGHT_NORMAL);
    if (pro.family) return pro;
    return findFont(collection, anurati, DWRITE_FONT_WEIGHT_NORMAL);
}

float atCapHeight(const Font& font) {
    DWRITE_FONT_METRICS metrics{};
    if (font.face) font.face->GetMetrics(&metrics);
    return metrics.capHeight && metrics.designUnitsPerEm ?
        dayHeight * metrics.designUnitsPerEm / metrics.capHeight : dayHeight / 0.7f;
}

struct TextRun {
    ComPtr<IDWriteTextLayout> layout;
    float width{}, baseline{};
};

TextRun layout(IDWriteFactory& factory, IDWriteFontCollection* collection, std::wstring_view value,
               PCWSTR family, DWRITE_FONT_WEIGHT weight, DWRITE_FONT_STRETCH stretch, float em, float tracking) {
    ComPtr<IDWriteTextFormat> format;
    TextRun result;
    if (value.empty() || FAILED(factory.CreateTextFormat(family, collection, weight, DWRITE_FONT_STYLE_NORMAL,
            stretch, em, L"", format.GetAddressOf())) ||
        FAILED(format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP)) ||
        FAILED(factory.CreateTextLayout(value.data(), static_cast<UINT32>(value.size()), format.Get(),
            4096, height, result.layout.GetAddressOf()))) return {};
    if (tracking > 0) {
        ComPtr<IDWriteTextLayout1> spaced;
        if (SUCCEEDED(result.layout.As(&spaced)))
            spaced->SetCharacterSpacing(tracking / 2, tracking / 2, 0, {0, static_cast<UINT32>(value.size())});
    }
    DWRITE_LINE_METRICS line{};
    DWRITE_TEXT_METRICS metrics{};
    UINT32 actual{};
    if (FAILED(result.layout->GetLineMetrics(&line, 1, &actual)) || !actual ||
        FAILED(result.layout->GetMetrics(&metrics))) return {};
    result.width = metrics.widthIncludingTrailingWhitespace;
    result.baseline = line.baseline;
    return result;
}

struct DayPiece {
    ComPtr<ID2D1TransformedGeometry> path;
    TextRun text;
    float x{};
};

struct DayLine {
    std::vector<DayPiece> pieces;
    float advance{};
};

DayLine layoutDay(ID2D1Factory& drawing, IDWriteFactory& factory, IDWriteFontCollection* collection,
                  std::wstring_view word, const Font& installed) {
    DayLine day;
    for (size_t i = 0; i < word.size(); ++i) {
        const wchar_t letter = word[i];
        if (i) day.advance += dayHeight * letterGap(word[i - 1], letter);
        if (covers(installed, letter)) {
            auto text = layout(factory, collection, word.substr(i, 1), installed.family,
                               DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, atCapHeight(installed), 0);
            if (text.layout) {
                const auto advance = text.width;
                day.pieces.push_back({{}, std::move(text), day.advance});
                day.advance += advance;
                continue;
            }
        }
        const auto* glyph = findGlyph(letter);
        if (!glyph) return {};
        auto path = makePath(drawing, *glyph, dayHeight);
        if (!path) return {};
        day.pieces.push_back({std::move(path), {}, day.advance});
        day.advance += glyph->advance * dayHeight * clockStyle.widthScale;
    }
    return day;
}

}

bool hasAnurati() {
    ComPtr<IDWriteFactory> factory;
    ComPtr<IDWriteFontCollection> collection;
    return SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
               reinterpret_cast<IUnknown**>(factory.GetAddressOf()))) &&
        SUCCEEDED(factory->GetSystemFontCollection(collection.GetAddressOf(), TRUE)) &&
        findAnurati(collection.Get()).family;
}

bool draw(ID2D1Factory& factory, IDWriteFactory& textFactory, ID2D1RenderTarget& target,
          ID2D1SolidColorBrush& brush, UINT dpi, const SYSTEMTIME& now) {
    ComPtr<IDWriteFontCollection> collection;
    textFactory.GetSystemFontCollection(collection.GetAddressOf(), TRUE);
    const auto installed = findAnurati(collection.Get());
    const auto bahn = findFont(collection.Get(), detailFamily, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                              DWRITE_FONT_STRETCH_SEMI_CONDENSED);
    const auto details = [&](std::wstring_view value, float em) {
        auto run = bahn.face ? layout(textFactory, collection.Get(), value, detailFamily,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_SEMI_CONDENSED, em, detailTracking * em) : TextRun{};
        if (!run.layout) run = layout(textFactory, collection.Get(), value, systemFamily,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_NORMAL, em, detailTracking * em);
        return run;
    };
    const auto day = layoutDay(factory, textFactory, collection.Get(), weekdayName(now.wDayOfWeek), installed);
    const auto date = details(formatDate(now.wDay, now.wMonth, now.wYear), dateEm);
    const auto time = details(formatTime(now.wHour, now.wMinute), timeEm);
    const auto stroke = makeStroke(factory, clockStyle.cap);
    if (day.pieces.empty() || !date.layout || !time.layout || !stroke) return false;

    const float dpiScale = static_cast<float>(dpi) / 96.0f;
    const auto place = [&](float advance, float dx) {
        const float fit = std::min(1.0f, (width - 2 * sideInset) / std::max(advance, 1.0f));
        const float left = (width - advance * fit) / 2 + dx;
        target.SetTransform(D2D1::Matrix3x2F::Scale(fit * dpiScale, dpiScale) *
                            D2D1::Matrix3x2F::Translation(left * dpiScale, 0));
    };
    const auto drawText = [&](const TextRun& text, float x, float baseline) {
        target.DrawTextLayout({x, baseline - text.baseline}, text.layout.Get(), &brush);
    };
    const auto layer = [&](float dx, float dy, D2D1_COLOR_F color) {
        brush.SetColor(color);
        place(day.advance, dx);
        D2D1_MATRIX_3X2_F row{};
        target.GetTransform(&row);
        for (const auto& piece : day.pieces) {
            if (piece.text.layout) {
                drawText(piece.text, piece.x, dayTop + dayHeight + dy);
            } else {
                target.SetTransform(D2D1::Matrix3x2F::Translation(piece.x, dayTop + dy) * row);
                target.DrawGeometry(piece.path.Get(), &brush, clockStyle.stroke, stroke.Get());
                target.SetTransform(row);
            }
        }
        place(date.width, dx);
        drawText(date, 0, dateBaseline + dy);
        place(time.width, dx);
        drawText(time, 0, timeBaseline + dy);
    };

    target.BeginDraw();
    target.Clear(D2D1::ColorF(0, 0.0f));
    for (const auto& shadow : clockShadow) layer(shadow.x, shadow.y, D2D1::ColorF(0, shadow.opacity));
    layer(0, 0, D2D1::ColorF(0xFFFFFF));
    target.SetTransform(D2D1::Matrix3x2F::Identity());
    return true;
}

}
