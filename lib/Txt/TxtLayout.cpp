#include "TxtLayout.h"

#include <algorithm>

namespace TxtLayout {
namespace {

std::string_view trimmed(std::string_view text) {
  const auto blank = [](const char c) { return static_cast<uint8_t>(c) <= ' '; };
  while (!text.empty() && blank(text.front())) text.remove_prefix(1);
  while (!text.empty() && blank(text.back())) text.remove_suffix(1);
  return text;
}

char lower(const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

// The word at the start of `line`, in any ASCII case, ending at the end of a word.
bool startsWithWord(const std::string_view line, const std::string_view word) {
  if (line.size() < word.size()) return false;
  for (size_t i = 0; i < word.size(); i++) {
    if (lower(line[i]) != word[i]) return false;
  }
  if (line.size() == word.size()) return true;
  const char next = line[word.size()];
  return next == ' ' || next == '.' || next == ':';
}

// Bytes of the number at the start of `line`: 12, ۱۲, ١٢ or a Roman number in capitals.
size_t numberLength(const std::string_view line) {
  size_t length = 0;
  while (length < line.size()) {
    const auto c = static_cast<uint8_t>(line[length]);
    const uint8_t next = length + 1 < line.size() ? static_cast<uint8_t>(line[length + 1]) : 0;
    if (c >= '0' && c <= '9')
      length++;
    else if ((c == 0xDB && next >= 0xB0 && next <= 0xB9) || (c == 0xD9 && next >= 0xA0 && next <= 0xA9))
      length += 2;
    else
      break;
  }
  if (length > 0) return length <= 8 ? length : 0;
  while (length < line.size() && std::string_view("IVXLC").find(line[length]) != std::string_view::npos) length++;
  return length <= 7 ? length : 0;
}

bool endsWithAny(const std::string_view line, const std::initializer_list<std::string_view> endings) {
  return std::any_of(endings.begin(), endings.end(), [line](const std::string_view end) {
    return line.size() >= end.size() && line.substr(line.size() - end.size()) == end;
  });
}

bool isNamedHeading(const std::string_view line) {
  if (endsWithAny(line, {",", ";", "،", "؛", "-"})) return false;
  for (const std::string_view word : {"chapter", "kapitel", "فصل"}) {
    if (startsWithWord(line, word) && line.size() > word.size()) return true;
  }
  // Common in running text too, so these need their number.
  for (const std::string_view word : {"part", "book", "teil", "buch", "abschnitt", "بخش", "باب", "گفتار", "دفتر"}) {
    if (!startsWithWord(line, word) || line.size() == word.size()) continue;
    const std::string_view rest = trimmed(line.substr(word.size()));
    if (numberLength(rest) > 0) return true;
    for (const std::string_view number :
         {"one",    "two",     "three", "four",  "five",   "first", "second", "third", "eins", "zwei",
          "drei",   "vier",    "erster", "zweiter", "اول", "یکم",   "دوم",    "سوم",   "چهارم", "پنجم",
          "ششم",    "هفتم",    "هشتم",  "نهم",   "دهم",    "نخست"}) {
      if (startsWithWord(rest, number)) return true;
    }
  }
  for (const std::string_view word : {"prologue", "epilogue", "preface", "foreword", "introduction", "afterword",
                                      "prolog", "epilog", "vorwort", "nachwort", "einleitung", "مقدمه", "پیشگفتار",
                                      "پیش‌گفتار", "دیباچه", "سرآغاز"}) {
    if (startsWithWord(line, word) && line.size() <= word.size() + 2) return true;
  }
  return false;
}

// "7", "XII." or "3. The Storm"
bool isNumberedHeading(const std::string_view line) {
  const size_t number = numberLength(line);
  if (number == 0) return false;
  std::string_view rest = line.substr(number);
  if (rest.empty() || rest == ".") return true;
  if (rest.substr(0, 2) != ". ") return false;
  rest = trimmed(rest.substr(2));
  return rest.size() <= 60 && !endsWithAny(rest, {".", ",", ";", ":", "،", "؛", "-"});
}

}  // namespace

bool ChapterFinder::addLine(std::string_view line, const uint32_t offset, Chapter& found) {
  if (offset == 0 && line.substr(0, 3) == "\xEF\xBB\xBF") line.remove_prefix(3);
  const std::string_view text = trimmed(line);
  const Chapter here{offset, static_cast<uint16_t>(std::min(line.size(), MAX_HEADING_BYTES))};

  if (text.empty()) {
    const bool confirmed = numbered.length != 0;
    found = numbered;
    numbered = Chapter{};
    paragraphEnds = true;
    lineBefore = false;
    return confirmed;
  }

  numbered = Chapter{};
  const bool mayStart = paragraphEnds;
  const bool alone = !lineBefore;
  lineBefore = true;
  paragraphEnds = endsWithAny(text, {".", "!", "?", ":", "\"", "”", "“", "»", "…", "؟", "*"});
  if (line.size() > MAX_HEADING_BYTES || !mayStart) return false;
  if (isNamedHeading(text)) {
    found = here;
    paragraphEnds = true;
    return true;
  }
  if (alone && isNumberedHeading(text)) numbered = here;
  return false;
}

}  // namespace TxtLayout
