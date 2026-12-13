#pragma once

#include <Print.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Reads the visible text of a chapter's XHTML while it is unpacked, without laying out pages.
class ChapterTextReader : public Print {
 public:
  size_t write(uint8_t byte) override { return write(&byte, 1); }
  // Returns less than size once the reader has what it needs, which stops the unpacking.
  size_t write(const uint8_t* data, size_t size) override;

 protected:
  // offset counts every character of the body, like Section::getPageForVisibleTextOffset().
  virtual void onText(uint32_t codepoint, uint32_t offset) = 0;
  // Elements without an end tag (<br/>) report an open tag only.
  virtual void onTag(std::string_view name, bool closing, bool empty, std::string_view id) = 0;
  static bool isBlock(std::string_view name);

  bool done_ = false;

 private:
  enum class State : uint8_t { Text, Tag, Entity };

  void consume(char c);
  void finishTag();
  void finishEntity();
  void text(uint32_t codepoint);

  std::string pending_;  // the tag or entity being read
  uint32_t codepoint_ = 0;
  uint8_t codepointBytes_ = 0;
  uint32_t offset_ = 0;
  uint16_t hiddenDepth_ = 0;  // inside head, script, style, rp
  State state_ = State::Text;
  char quote_ = 0;
};

struct BookTextMatch {
  int spineIndex = 0;
  uint32_t offset = 0;
  std::string snippet;  // the match with some text around it
};

// Finds a phrase in one chapter: capitals, line breaks and the two Persian spellings of ye and kaf do not matter.
class ChapterTextSearch final : public ChapterTextReader {
 public:
  static constexpr size_t MAX_QUERY = 48;

  ChapterTextSearch(std::string_view query, int spineIndex, std::vector<BookTextMatch>& matches, size_t maxMatches);
  // Call after the last byte: a match at the very end still waits for text after it.
  void finish();

 protected:
  void onText(uint32_t codepoint, uint32_t offset) override;
  void onTag(std::string_view name, bool closing, bool empty, std::string_view id) override;

 private:
  static constexpr size_t BEFORE = 24;
  static constexpr size_t AFTER = 40;
  static constexpr size_t HISTORY = MAX_QUERY * 2 + BEFORE;

  struct Seen {
    uint32_t raw = 0;
    uint32_t folded = 0;  // 0: not compared
    uint32_t offset = 0;
  };

  static uint32_t fold(uint32_t codepoint);
  void add(uint32_t codepoint, uint32_t offset);
  const Seen& seen(size_t back) const { return history_[(count_ - 1 - back) % HISTORY]; }

  std::vector<uint32_t> query_;
  int spineIndex_;
  std::vector<BookTextMatch>& matches_;
  size_t maxMatches_;
  Seen history_[HISTORY];
  size_t count_ = 0;
  size_t stillToAdd_ = 0;  // characters the last match's snippet still wants
};

// The text of the element an internal link points to: a footnote.
class FootnoteTextReader final : public ChapterTextReader {
 public:
  explicit FootnoteTextReader(std::string anchor) : anchor_(std::move(anchor)) {}
  // Empty when the link's target has no text. Paragraphs are separated by '\n'.
  std::string take();

 protected:
  void onText(uint32_t codepoint, uint32_t offset) override;
  void onTag(std::string_view name, bool closing, bool empty, std::string_view id) override;

 private:
  static constexpr size_t MAX_BYTES = 2000;

  std::string anchor_;
  std::string text_;
  int depth_ = 0;
  int elementDepth_ = 0;  // depth of the block element that carries the anchor; 0 = the anchor is inside a line
  bool found_ = false;
  bool hasLetters_ = false;
  bool breakPending_ = false;
  bool spacePending_ = false;
};
