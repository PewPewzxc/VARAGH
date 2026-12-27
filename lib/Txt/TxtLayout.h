#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

// Text logic of the TXT reader without screen or card, so that it can be tested on a PC.
namespace TxtLayout {

// How many bytes of `line` go on one screen line: up to the last space that fits, else as many characters as fit
// (at least one). `fits` is asked for a few short pieces only, since measuring is what makes long lines slow.
template <typename Fits>
size_t wrapPosition(const std::string& line, Fits fits) {
  size_t best = 0;
  for (size_t next = line.find(' ', 1);; next = line.find(' ', next + 1)) {
    if (next == std::string::npos) next = line.size();
    if (!fits(line.substr(0, next))) break;
    best = next;
    if (best == line.size()) return best;
  }
  if (best > 0) return best;

  const auto nextCharacter = [&line](size_t pos) {
    pos++;
    while (pos < line.size() && (static_cast<uint8_t>(line[pos]) & 0xC0) == 0x80) pos++;
    return pos;
  };
  best = nextCharacter(0);
  while (best < line.size() && fits(line.substr(0, nextCharacter(best)))) best = nextCharacter(best);
  return best;
}

struct Chapter {
  uint32_t offset = 0;  // file position of the heading
  uint16_t length = 0;  // bytes of the heading
};

// Finds chapter headings in a plain text, fed line by line in file order.
class ChapterFinder {
 public:
  // Longest line that can be a heading; callers need not keep more than this of a line.
  static constexpr size_t MAX_HEADING_BYTES = 120;

  // `line` without its line end. True when `found` holds a new heading.
  bool addLine(std::string_view line, uint32_t offset, Chapter& found);

 private:
  Chapter numbered;           // "3" or "IV. Title", a heading only if an empty line follows
  bool paragraphEnds = true;  // the text before this line has ended
  bool lineBefore = false;    // there is text on the line before
};

}  // namespace TxtLayout
