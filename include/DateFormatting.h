#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

// The app points this at its menu language's month names. Without it (host tests) they are English.
inline void (*translatedMonthName)(int month, bool shortForm, char* out, size_t size) = nullptr;

inline void monthText(const int month, const bool shortForm, char* out, const size_t size) {
  static constexpr const char* english[] = {"January",   "February", "March",    "April",
                                            "May",       "June",     "July",     "August",
                                            "September", "October",  "November", "December"};
  if (translatedMonthName) {
    translatedMonthName(month, shortForm, out, size);
  } else {
    std::snprintf(out, size, shortForm ? "%.3s" : "%s", english[month - 1]);
  }
}

// Format a known date using the persisted date-format values shared by settings and HalClock.
inline bool formatDateParts(char* buf, const size_t bufSize, const uint16_t year, const uint8_t month,
                            const uint8_t day, const uint8_t dateFormat, const char numericSeparator = '/') {
  if (bufSize == 0 || month < 1 || month > 12 || day < 1 || day > 31) return false;

  char shortName[24];
  char fullName[32];
  monthText(month, true, shortName, sizeof(shortName));
  monthText(month, false, fullName, sizeof(fullName));
  const char separator = numericSeparator == '.' || numericSeparator == '-' ? numericSeparator : '/';
  int length = 0;
  switch (dateFormat) {
    case 1:  // Day month year, long
      length = std::snprintf(buf, bufSize, "%02u %s %u", day, shortName, year);
      break;
    case 2:  // Month day year, numeric
      length = std::snprintf(buf, bufSize, "%02u%c%02u%c%u", month, separator, day, separator, year);
      break;
    case 3:  // Day month year, numeric
      length = std::snprintf(buf, bufSize, "%02u%c%02u%c%u", day, separator, month, separator, year);
      break;
    case 4:  // Year month day, numeric
      length = std::snprintf(buf, bufSize, "%u%c%02u%c%02u", year, separator, month, separator, day);
      break;
    case 5:  // Month day, numeric
      length = std::snprintf(buf, bufSize, "%02u%c%02u", month, separator, day);
      break;
    case 6:  // Day month, numeric
      length = std::snprintf(buf, bufSize, "%02u%c%02u", day, separator, month);
      break;
    case 7:  // Month day, long
      length = std::snprintf(buf, bufSize, "%s %02u", fullName, day);
      break;
    case 8:  // Day month, long
      length = std::snprintf(buf, bufSize, "%02u %s", day, fullName);
      break;
    case 0:  // Month day year, long
    default:
      length = std::snprintf(buf, bufSize, "%s %02u, %u", shortName, day, year);
      break;
  }
  return length >= 0 && static_cast<size_t>(length) < bufSize;
}
