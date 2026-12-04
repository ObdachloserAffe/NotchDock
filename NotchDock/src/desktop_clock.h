#pragma once

#include <d2d1.h>
#include <dwrite.h>
#include "clock_glyphs.h"

namespace desktop_clock {

bool hasAnurati();
bool draw(ID2D1Factory& factory, IDWriteFactory& textFactory, ID2D1RenderTarget& target,
          ID2D1SolidColorBrush& brush, UINT dpi, const SYSTEMTIME& now);

}
