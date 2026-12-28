#pragma once

#include <cstddef>

#include "util/CalendarMath.h"

class GfxRenderer;
struct ThemeMetrics;

void formatPersianDateText(const calmath::Date& gregorian, char* buffer, size_t length, bool withYear = true);
int headerDateReservedWidth(const GfxRenderer& renderer);
void drawHeaderDateAtBaseline(const GfxRenderer& renderer, int pageWidth, int baselineY);
