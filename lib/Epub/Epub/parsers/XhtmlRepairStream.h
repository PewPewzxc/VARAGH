#pragma once

#include <Print.h>

#include <cstddef>
#include <cstdint>
#include <string>

// Turns the text of a book chapter into XML that expat can read, on its way to the card: closes and
// drops tags so that they match, escapes stray & and <, quotes attributes, repairs bytes that are not
// UTF-8. Comments, scripts and style sheets are left out. Sound XHTML keeps its elements and text.
class XhtmlRepairStream final : public Print {
 public:
  explicit XhtmlRepairStream(Print& out) : out_(out) {}

  size_t write(uint8_t byte) override { return write(&byte, 1); }
  size_t write(const uint8_t* data, size_t length) override;
  // Closes what is still open. False when something could not be written.
  bool finish();

 private:
  enum class State : uint8_t {
    Text,
    Entity,
    Lt,
    TagName,
    EndTagName,
    Attributes,
    AttributeName,
    AfterAttributeName,
    BeforeValue,
    Value,
    Bang,
    Comment,
    Cdata,
    Declaration,
    Instruction,
    RawText,
    Done,
  };
  static constexpr size_t MAX_NAME = 63;
  static constexpr size_t MAX_ATTRIBUTES = 32;
  static constexpr size_t MAX_OPEN_TAG_BYTES = 2048;

  Print& out_;
  char buffer_[512];
  size_t buffered_ = 0;
  bool ok_ = true;

  // Input bytes
  bool started_ = false;
  bool passThrough_ = false;  // UTF-16: expat reads it as it is
  bool singleByte_ = false;   // declared as ISO-8859-1 or Windows-1252
  uint8_t sequence_[4] = {};
  uint8_t sequenceLength_ = 0;
  uint8_t sequenceNeeded_ = 0;

  // Markup
  State state_ = State::Text;
  State entityReturn_ = State::Text;
  char token_[MAX_NAME + 1] = {};  // name, entity or start of a <! being read
  size_t tokenLength_ = 0;
  uint32_t attributeHashes_[MAX_ATTRIBUTES] = {};
  size_t attributeCount_ = 0;
  char tagName_[MAX_NAME + 1] = {};
  char quote_ = 0;     // 0 = value without quotes
  bool slash_ = false;
  bool mute_ = false;  // a repeated attribute is dropped
  uint8_t matched_ = 0;
  std::string openTags_;       // "\nhtml\nbody\np"
  uint32_t untrackedTags_ = 0;  // opened after openTags_ was full
  bool rootSeen_ = false;

  void put(char c);
  void put(const char* text);
  void flushBuffer();
  void decode(uint8_t byte);
  void flushSequence();
  void step(char c);
  void addToken(char c);
  void beginToken() { tokenLength_ = 0; }
  void openTag();
  void finishTag();
  void closeTag(const char* name);
  void popTag();
  bool topTagIs(const char* name) const;
  void ensureRoot(bool isHtml);
  void beginAttribute();
  void putEntity(bool terminated);
};
