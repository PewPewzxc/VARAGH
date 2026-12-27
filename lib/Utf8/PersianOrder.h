#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// Unicode puts the letters Persian added (پ چ ژ ک گ ی) behind the whole Arabic alphabet. For sorting only,
// each letter is replaced by its place in the Persian alphabet, still as two bytes, so text keeps its length
// and stays comparable byte by byte.
inline uint16_t persianOrder(const uint8_t lead, const uint8_t next) {
  static constexpr char16_t ALPHABET[] = u"ءآاأإٱبپتثجچحخدذرزژسشصضطظعغفقکكگلمنوؤهةیيىئ";
  const char16_t letter = static_cast<char16_t>((lead & 0x1F) << 6 | (next & 0x3F));
  if (letter >= 0x0621 && letter <= 0x06CC) {
    for (uint16_t i = 0; ALPHABET[i]; i++) {
      if (ALPHABET[i] == letter) return 0xD8A0 + i;
    }
  }
  return static_cast<uint16_t>(lead << 8 | next);
}

inline void toPersianOrder(std::string& text) {
  for (size_t i = 0; i + 1 < text.size(); i++) {
    const uint8_t lead = static_cast<uint8_t>(text[i]);
    if (lead < 0xD8 || lead > 0xDB) continue;
    const uint16_t order = persianOrder(lead, static_cast<uint8_t>(text[i + 1]));
    text[i++] = static_cast<char>(order >> 8);
    text[i] = static_cast<char>(order);
  }
}
