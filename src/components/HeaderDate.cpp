#include "HeaderDate.h"

#include <GfxRenderer.h>
#include <DateFormatting.h>
#include <HalClock.h>

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstring>

#include "CrossPointSettings.h"
#include "activities/apps/ClockFace.h"
#include "components/themes/BaseTheme.h"
#include "fontIds.h"

namespace {
constexpr int kHeaderDateRightInset = 12;
constexpr int kHeaderDateBottomGap = 10;

char dateSeparatorChar() {
  switch (SETTINGS.dateSeparator) {
    case CrossPointSettings::DATE_SEPARATOR_PERIOD:
      return '.';
    case CrossPointSettings::DATE_SEPARATOR_HYPHEN:
      return '-';
    case CrossPointSettings::DATE_SEPARATOR_SLASH:
    default:
      return '/';
  }
}

bool gregorianImpl(char* buf, const size_t len) {
  if (!halClock.isAvailable()) return false;
  if (!SETTINGS.clockDateHasBeenSynced) return false;
#if defined(SIMULATOR) && !defined(CROSSPOINT_SIMULATOR_HAS_DATE_FORMAT)
  // Keep compatibility with older downloaded simulator libraries.
  return halClock.formatDate(buf, len, SETTINGS.clockUtcOffsetQ);
#elif defined(SIMULATOR) && !defined(CROSSPOINT_SIMULATOR_HAS_DATE_SEPARATOR)
  // Older simulator libraries support date formats but always emit slashes.
  if (!halClock.formatDate(buf, len, SETTINGS.clockUtcOffsetQ,
                           static_cast<HalClock::DateFormat>(SETTINGS.dateFormat))) {
    return false;
  }
  const char separator = dateSeparatorChar();
  if (separator != '/') {
    for (char* p = buf; *p != '\0'; ++p) {
      if (*p == '/') *p = separator;
    }
  }
  return true;
#else
  return halClock.formatDate(buf, len, SETTINGS.clockUtcOffsetQ, static_cast<HalClock::DateFormat>(SETTINGS.dateFormat),
                             dateSeparatorChar());
#endif
}

bool formatHeaderDateImpl(char* buf, const size_t len) {
  if (!gregorianImpl(buf, len)) return false;
  calmath::DateTime time;
  if (SETTINGS.calendarType == CrossPointSettings::CALENDAR_GREGORIAN || !clockface::now(time)) return true;
  if (SETTINGS.calendarType == CrossPointSettings::CALENDAR_PERSIAN) {
    formatPersianDateText(time.date, buf, len);
    return true;
  }
  // Both: Gregorian first, the Persian day and month behind it.
  const size_t used = std::strlen(buf);
  char persian[32];
  formatPersianDateText(time.date, persian, sizeof(persian), false);
  std::snprintf(buf + used, len - used, " \xc2\xb7 %s", persian);
  return true;
}
}  // namespace

bool formatHeaderDateText(char* buffer, const size_t length) { return formatHeaderDateImpl(buffer, length); }
bool formatGregorianDateText(char* buffer, const size_t length) { return gregorianImpl(buffer, length); }

void formatPersianDateText(const calmath::Date& gregorian, char* buffer, const size_t length, const bool withYear) {
  const calmath::Date date = calmath::toPersian(gregorian);
  const uint8_t format = SETTINGS.dateFormat;
  // 2..6 are the numeric formats (include/DateFormatting.h); 5 and 6 carry no year.
  if (withYear && format >= 2 && format <= 6 &&
      formatDateParts(buffer, length, static_cast<uint16_t>(date.year), date.month, date.day, format,
                      dateSeparatorChar())) {
    return;
  }
  if (withYear && format != 7 && format != 8) {
    std::snprintf(buffer, length, "%d %s %d", static_cast<int>(date.day), calmath::persianMonthName(date.month),
                  static_cast<int>(date.year));
  } else {
    std::snprintf(buffer, length, "%d %s", static_cast<int>(date.day), calmath::persianMonthName(date.month));
  }
}

int headerDateReservedWidth(const GfxRenderer& renderer) {
  char dateBuf[64];
  if (!formatHeaderDateImpl(dateBuf, sizeof(dateBuf))) return 0;

  return renderer.getTextWidth(UI_10_FONT_ID, dateBuf) + kHeaderDateRightInset;
}

int headerDateLineBottomY(const GfxRenderer&, const ThemeMetrics& metrics, const int headerHeight) {
  const int effectiveHeaderHeight = headerHeight >= 0 ? headerHeight : metrics.headerHeight;
  return metrics.topPadding + effectiveHeaderHeight - kHeaderDateBottomGap;
}

void drawHeaderDate(const GfxRenderer& renderer, const int pageWidth, const ThemeMetrics& metrics,
                    const int headerHeight) {
  drawHeaderDateAtLineBottom(renderer, pageWidth, headerDateLineBottomY(renderer, metrics, headerHeight));
}

void drawHeaderDateAtLineBottom(const GfxRenderer& renderer, const int pageWidth, const int lineBottomY) {
  constexpr int dateFontId = UI_10_FONT_ID;
  drawHeaderDateAtBaseline(renderer, pageWidth,
                           lineBottomY - renderer.getLineHeight(dateFontId) + renderer.getFontAscenderSize(dateFontId));
}

void drawHeaderDateAtBaseline(const GfxRenderer& renderer, const int pageWidth, const int baselineY) {
  char dateBuf[64];
  if (!formatHeaderDateImpl(dateBuf, sizeof(dateBuf))) return;

  constexpr int dateFontId = UI_10_FONT_ID;
  const int textWidth = renderer.getTextWidth(dateFontId, dateBuf);
  const int dateX = pageWidth - kHeaderDateRightInset - textWidth;
  const int dateY = baselineY - renderer.getFontAscenderSize(dateFontId);
  renderer.drawText(dateFontId, std::max(0, dateX), std::max(0, dateY), dateBuf);
}
