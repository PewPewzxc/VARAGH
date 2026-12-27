#include "NaturalSort.h"

#include <PersianOrder.h>

#include <cctype>

namespace {
// The next letter as a big-endian byte pair, so that its order matches the bytes of naturalSortKey(): capitals and
// accents (ä, é) count as the plain letter, Persian letters by their place in the alphabet.
uint16_t nextLetter(const char*& s) {
  static constexpr char LATIN[] = "aaaaaaaceeeeiiiidnooooo*ouuuuyps";  // À to ß; à to þ are the same letters
  const uint8_t lead = static_cast<uint8_t>(*s++);
  const uint8_t next = static_cast<uint8_t>(*s);
  if (lead < 0xC2 || lead > 0xDF || (next & 0xC0) != 0x80) return static_cast<uint16_t>(tolower(lead) << 8);
  s++;
  if (lead == 0xC3) return static_cast<uint16_t>(LATIN[next & 0x1F] << 8);
  return persianOrder(lead, next);
}
}  // namespace

namespace FsHelpers {

int naturalCompare(const char* s1, const char* s2) {
  int tie = 0;  // the first difference that nextLetter() hides, such as "Bar" and "Bär"
  while (*s1 && *s2) {
    if (isdigit(static_cast<unsigned char>(*s1)) && isdigit(static_cast<unsigned char>(*s2))) {
      while (*s1 == '0') s1++;
      while (*s2 == '0') s2++;

      int len1 = 0;
      int len2 = 0;
      while (isdigit(static_cast<unsigned char>(s1[len1]))) len1++;
      while (isdigit(static_cast<unsigned char>(s2[len2]))) len2++;

      if (len1 != len2) return len1 - len2;

      for (int i = 0; i < len1; i++) {
        if (s1[i] != s2[i]) return s1[i] - s2[i];
      }

      s1 += len1;
      s2 += len2;
    } else {
      const char* const start1 = s1;
      const char* const start2 = s2;
      const int c1 = nextLetter(s1);
      const int c2 = nextLetter(s2);
      if (c1 != c2) return c1 - c2;
      if (tie == 0) tie = (s1 - start1) - (s2 - start2);
      if (tie == 0 && s1 - start1 == 2) tie = static_cast<uint8_t>(start1[1]) - static_cast<uint8_t>(start2[1]);
    }
  }

  if (*s1 == *s2) return tie;
  return (*s1 == '\0') ? -1 : 1;
}

size_t naturalSortKey(const char* name, uint8_t* out, size_t cap) {
  static constexpr uint8_t DIGIT_RUN_MARKER = 0x30;
  size_t n = 0;
  const char* s = name;

  while (*s && n < cap) {
    if (isdigit(static_cast<unsigned char>(*s))) {
      while (*s == '0') s++;

      size_t len = 0;
      while (isdigit(static_cast<unsigned char>(s[len]))) len++;

      out[n++] = DIGIT_RUN_MARKER;
      if (n >= cap) break;

      if (len == 0) {
        out[n++] = 1;
        if (n >= cap) break;
        out[n++] = '0';
      } else {
        out[n++] = static_cast<uint8_t>(len > 255 ? 255 : len);
        for (size_t i = 0; i < len && n < cap; i++) {
          out[n++] = static_cast<uint8_t>(s[i]);
        }
      }
      s += len;
    } else {
      const uint16_t letter = nextLetter(s);
      out[n++] = static_cast<uint8_t>(letter >> 8);
      if ((letter & 0xFF) != 0 && n < cap) out[n++] = static_cast<uint8_t>(letter);
    }
  }

  return n;
}

}  // namespace FsHelpers
