#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

// A page of an EPUB. The text offset finds it again after the text was laid out differently.
struct ReadingPlace {
  static constexpr uint32_t NO_TEXT_OFFSET = UINT32_MAX;

  int spineIndex = 0;
  int pageNumber = 0;
  uint32_t textOffset = NO_TEXT_OFFSET;

  bool samePage(const ReadingPlace& other) const {
    return spineIndex == other.spineIndex && pageNumber == other.pageNumber;
  }
};

// Where the reader came from: the pages links were followed from (the Back key returns there, newest first) and the
// page left by the last jump (contents, percent, bookmark, search), which the menu returns to.
class ReadingPlaces {
 public:
  static constexpr uint8_t MAX_LINKS = 3;
  static constexpr size_t MAX_ENCODED_SIZE = 2 + (MAX_LINKS + 1) * 8;

  bool hasLink() const { return linkCount > 0; }
  const ReadingPlace& newestLink() const { return links[linkCount > 0 ? linkCount - 1 : 0]; }
  const std::optional<ReadingPlace>& previous() const { return beforeJump; }

  void pushLink(const ReadingPlace& from) {
    if (linkCount == MAX_LINKS) {
      std::copy(links + 1, links + MAX_LINKS, links);
      linkCount--;
    }
    links[linkCount++] = from;
    readSinceLink = false;
  }

  std::optional<ReadingPlace> popLink() {
    if (linkCount == 0) return std::nullopt;
    return links[--linkCount];
  }

  // Back from a page that is no footnote view. When the reader went on reading there, that page stays reachable from
  // the menu: Back is also the way home on button readers, and the link may be days old.
  std::optional<ReadingPlace> returnFrom(const ReadingPlace& page) {
    const auto target = popLink();
    if (target && readSinceLink) beforeJump = page;
    return target;
  }

  // A link that leads back to a page a link was followed from (a note's own way back) is a return, not a new step.
  void linkLandedOn(const ReadingPlace& page) {
    for (uint8_t i = linkCount; i > 0; i--) {
      if (links[i - 1].samePage(page)) {
        linkCount = i - 1;
        return;
      }
    }
  }

  // Several jumps in a row without reading in between keep the page that was really being read.
  void jumpedFrom(const ReadingPlace& page) {
    linkCount = 0;
    if (!beforeJump || readSinceJump) beforeJump = page;
    readSinceJump = false;
  }
  void pageTurned() { readSinceJump = readSinceLink = true; }

  // Going back swaps the two pages, so nothing is lost by trying it.
  std::optional<ReadingPlace> swapPrevious(const ReadingPlace& current) {
    const auto target = beforeJump;
    if (target) {
      linkCount = 0;
      beforeJump = current;
      readSinceJump = true;
    }
    return target;
  }

  size_t encode(uint8_t (&out)[MAX_ENCODED_SIZE]) const {
    if (linkCount == 0 && !beforeJump) return 0;
    out[0] = FORMAT;
    out[1] = static_cast<uint8_t>(linkCount | (beforeJump ? HAS_PREVIOUS : 0));
    size_t size = 2;
    for (uint8_t i = 0; i < linkCount; i++) size = put(out, size, links[i]);
    if (beforeJump) size = put(out, size, *beforeJump);
    return size;
  }

  bool decode(const uint8_t* data, const size_t size, const int spineCount) {
    *this = {};
    if (size < 2 || data[0] != FORMAT) return false;
    const uint8_t count = data[1] & ~HAS_PREVIOUS;
    const bool hasPrevious = (data[1] & HAS_PREVIOUS) != 0;
    if (count > MAX_LINKS || size != 2u + (count + (hasPrevious ? 1u : 0u)) * 8u) return false;
    ReadingPlace places[MAX_LINKS + 1];
    for (size_t i = 0; i < (size - 2) / 8; i++) {
      const uint8_t* p = data + 2 + i * 8;
      places[i].spineIndex = p[0] | (p[1] << 8);
      places[i].pageNumber = p[2] | (p[3] << 8);
      places[i].textOffset = static_cast<uint32_t>(p[4]) | (static_cast<uint32_t>(p[5]) << 8) |
                             (static_cast<uint32_t>(p[6]) << 16) | (static_cast<uint32_t>(p[7]) << 24);
      if (places[i].spineIndex >= spineCount) return false;
    }
    std::copy(places, places + count, links);
    linkCount = count;
    if (hasPrevious) beforeJump = places[count];
    return true;
  }

 private:
  static constexpr uint8_t FORMAT = 1;
  static constexpr uint8_t HAS_PREVIOUS = 0x80;

  static size_t put(uint8_t* out, const size_t at, const ReadingPlace& place) {
    const uint32_t head = static_cast<uint16_t>(place.spineIndex) | (static_cast<uint32_t>(place.pageNumber) << 16);
    for (int i = 0; i < 4; i++) {
      out[at + i] = static_cast<uint8_t>(head >> (8 * i));
      out[at + 4 + i] = static_cast<uint8_t>(place.textOffset >> (8 * i));
    }
    return at + 8;
  }

  ReadingPlace links[MAX_LINKS];
  uint8_t linkCount = 0;
  std::optional<ReadingPlace> beforeJump;
  bool readSinceJump = true;
  bool readSinceLink = true;
};

// 100% belongs to the last page of the book only: an earlier page must not round up to it.
constexpr float capUnfinishedPercent(const float percent, const int decimals) {
  const float highest = decimals <= 0 ? 99.0f : decimals == 1 ? 99.9f : 99.99f;
  const float roundsUpFrom = decimals <= 0 ? 99.5f : decimals == 1 ? 99.95f : 99.995f;
  return percent >= roundsUpFrom ? highest : percent;
}
