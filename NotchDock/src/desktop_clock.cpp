#include "desktop_clock.h"

#include <dwrite_1.h>
#include <wrl/client.h>
#include <algorithm>
#include <vector>

namespace desktop_clock {
namespace {

using Microsoft::WRL::ComPtr;
constexpr PCWSTR anurati = L"Anurati";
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

float atCapHeight(const Font& font) {
    DWRITE_FONT_METRICS metrics{};
    if (font.face) font.face->GetMetrics(&metrics);
    return metrics.capHeight && metrics.designUnitsPerEm ?
        dayHeight * metrics.designUnitsPerEm / metrics.capHeight : dayHeight / 0.7f;
}

std::wstring uppercaseDateField(const SYSTEMTIME& now, PCWSTR pattern) {
    wchar_t field[128]{}, upper[256]{};
    int count = GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, 0, &now, pattern, field, ARRAYSIZE(field), nullptr);
    if (!count) count = GetDateFormatEx(L"en-US", 0, &now, pattern, field, ARRAYSIZE(field), nullptr);
    if (count > 1 && LCMapStringEx(LOCALE_NAME_USER_DEFAULT, LCMAP_UPPERCASE, field, -1,
                                   upper, ARRAYSIZE(upper), nullptr, nullptr, 0)) return upper;
    return field;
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
    std::span<const Segment> lines;
    TextRun text;
    float width{};
};

struct Character { wchar_t unit; UINT32 scalar; size_t length; };

Character characterAt(std::wstring_view word, size_t i) {
    const wchar_t unit = word[i];
    if (unit >= 0xD800 && unit <= 0xDBFF && i + 1 < word.size() &&
        word[i + 1] >= 0xDC00 && word[i + 1] <= 0xDFFF) {
        const auto high = static_cast<UINT32>(unit - 0xD800);
        const auto low = static_cast<UINT32>(word[i + 1] - 0xDC00);
        return {unit, 0x10000 + (high << 10) + low, 2};
    }
    return {unit, unit, 1};
}

std::vector<DayPiece> layoutDay(IDWriteFactory& factory, IDWriteFontCollection* collection,
                               std::wstring_view word, const Font& installed, const Font& segoe) {
    std::vector<DayPiece> pieces;
    for (size_t i = 0; i < word.size();) {
        const auto ch = characterAt(word, i);
        const auto vector = ch.length == 1 ? strokes(ch.unit) : std::span<const Segment>{};
        if (covers(installed, ch.scalar)) {
            auto text = layout(factory, collection, word.substr(i, ch.length), installed.family,
                               DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STRETCH_NORMAL, atCapHeight(installed), 0);
            if (text.layout) {
                const auto advance = text.width;
                pieces.push_back({{}, std::move(text), advance});
                i += ch.length;
                continue;
            }
        }
        if (!vector.empty()) {
            pieces.push_back({vector, {}, dayWidth});
            i += ch.length;
            continue;
        }
        // Keep adjacent system-font characters together for contextual shaping.
        const size_t start = i;
        i += ch.length;
        while (i < word.size()) {
            const auto next = characterAt(word, i);
            if (covers(installed, next.scalar) || (next.length == 1 && !strokes(next.unit).empty())) break;
            i += next.length;
        }
        auto text = layout(factory, collection, word.substr(start, i - start), systemFamily, DWRITE_FONT_WEIGHT_LIGHT,
                           DWRITE_FONT_STRETCH_NORMAL, atCapHeight(segoe), dayGap);
        if (!text.layout) return {};
        const auto advance = text.width;
        pieces.push_back({{}, std::move(text), advance});
    }
    return pieces;
}

}

bool hasAnurati() {
    ComPtr<IDWriteFactory> factory;
    ComPtr<IDWriteFontCollection> collection;
    return SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
               reinterpret_cast<IUnknown**>(factory.GetAddressOf()))) &&
        SUCCEEDED(factory->GetSystemFontCollection(collection.GetAddressOf(), TRUE)) &&
        findFont(collection.Get(), anurati, DWRITE_FONT_WEIGHT_NORMAL).family;
}

bool draw(ID2D1Factory& factory, IDWriteFactory& textFactory, ID2D1RenderTarget& target,
          ID2D1SolidColorBrush& brush, UINT dpi, const SYSTEMTIME& now) {
    ComPtr<IDWriteFontCollection> collection;
    textFactory.GetSystemFontCollection(collection.GetAddressOf(), TRUE);
    const auto installed = findFont(collection.Get(), anurati, DWRITE_FONT_WEIGHT_NORMAL);
    const auto segoe = findFont(collection.Get(), systemFamily, DWRITE_FONT_WEIGHT_LIGHT);
    const auto bahn = findFont(collection.Get(), detailFamily, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                              DWRITE_FONT_STRETCH_SEMI_CONDENSED);
    const auto details = [&](std::wstring_view value, float em) {
        auto run = bahn.face ? layout(textFactory, collection.Get(), value, detailFamily,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_SEMI_CONDENSED, em, detailTracking * em) : TextRun{};
        if (!run.layout) run = layout(textFactory, collection.Get(), value, systemFamily,
            DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STRETCH_NORMAL, em, detailTracking * em);
        return run;
    };
    const auto day = layoutDay(textFactory, collection.Get(), uppercaseDateField(now, L"dddd"), installed, segoe);
    const auto date = details(formatDate(now.wDay, uppercaseDateField(now, L"MMMM"), now.wYear), dateEm);
    const auto time = details(formatTime(now.wHour, now.wMinute), timeEm);
    ComPtr<ID2D1StrokeStyle> round;
    const auto style = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND);
    if (day.empty() || !date.layout || !time.layout ||
        FAILED(factory.CreateStrokeStyle(style, nullptr, 0, round.GetAddressOf()))) return false;

    float dayAdvance = dayGap * static_cast<float>(day.size() - 1);
    for (const auto& piece : day) dayAdvance += piece.width;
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
        place(dayAdvance, dx);
        float x{};
        for (const auto& piece : day) {
            if (piece.text.layout) drawText(piece.text, x, dayTop + dayHeight + dy);
            for (const auto& line : piece.lines)
                target.DrawLine({x + line.x1 * dayWidth, dayTop + dy + line.y1 * dayHeight},
                                {x + line.x2 * dayWidth, dayTop + dy + line.y2 * dayHeight},
                                &brush, dayStroke, round.Get());
            x += piece.width + dayGap;
        }
        place(date.width, dx);
        drawText(date, 0, dateBaseline + dy);
        place(time.width, dx);
        drawText(time, 0, timeBaseline + dy);
    };

    target.BeginDraw();
    target.Clear(D2D1::ColorF(0, 0.0f));
    layer(-1, 1, D2D1::ColorF(0, 0.12f));
    layer(1, 2, D2D1::ColorF(0, 0.18f));
    layer(0, 1, D2D1::ColorF(0, 0.30f));
    layer(0, 0, D2D1::ColorF(0xFFFFFF));
    target.SetTransform(D2D1::Matrix3x2F::Identity());
    return true;
}

}
