#pragma once

#include <cstddef>

#include "util/CalendarMath.h"

class GfxRenderer;
struct ThemeMetrics;

// The header's date in the chosen calendar: Gregorian, Persian or both.
bool formatHeaderDateText(char* buffer, size_t length);
// One calendar each, in the chosen date format (Persian long formats use its month names).
bool formatGregorianDateText(char* buffer, size_t length);
void formatPersianDateText(const calmath::Date& gregorian, char* buffer, size_t length, bool withYear = true);
int headerDateReservedWidth(const GfxRenderer& renderer);
int headerDateLineBottomY(const GfxRenderer& renderer, const ThemeMetrics& metrics, int headerHeight = -1);
void drawHeaderDateAtBaseline(const GfxRenderer& renderer, int pageWidth, int baselineY);
void drawHeaderDateAtLineBottom(const GfxRenderer& renderer, int pageWidth, int lineBottomY);
void drawHeaderDate(const GfxRenderer& renderer, int pageWidth, const ThemeMetrics& metrics, int headerHeight = -1);
