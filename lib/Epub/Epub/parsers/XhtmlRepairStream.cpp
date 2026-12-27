#include "XhtmlRepairStream.h"

#include <Utf8.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <iterator>

namespace {
bool isSpace(const char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }
char lower(const char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }
bool startsName(const char c) {
  return (lower(c) >= 'a' && lower(c) <= 'z') || c == '_';
}
bool continuesName(const char c) {
  return startsName(c) || (c >= '0' && c <= '9') || c == '-' || c == '.' || c == ':';
}

// HTML elements that never have content, so books often leave them open.
bool isVoidElement(const char* name) {
  static constexpr const char* const NAMES[] = {"br",    "img",   "hr",    "meta",   "link",  "input", "col",
                                                "area",  "base",  "embed", "param",  "source", "track", "wbr"};
  return std::any_of(std::begin(NAMES), std::end(NAMES), [name](const char* tag) { return strcmp(tag, name) == 0; });
}

// Windows-1252, 0x80 to 0x9F. Unused positions become the replacement character.
constexpr uint16_t CP1252[] = {0x20AC, 0xFFFD, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                               0x2039, 0x0152, 0xFFFD, 0x017D, 0xFFFD, 0xFFFD, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                               0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0xFFFD, 0x017E, 0x0178};
}  // namespace

void XhtmlRepairStream::flushBuffer() {
  if (buffered_ > 0 && out_.write(reinterpret_cast<const uint8_t*>(buffer_), buffered_) != buffered_) ok_ = false;
  buffered_ = 0;
}

void XhtmlRepairStream::put(const char c) {
  buffer_[buffered_++] = c;
  if (buffered_ == sizeof(buffer_)) flushBuffer();
}

void XhtmlRepairStream::put(const char* text) {
  while (*text) put(*text++);
}

size_t XhtmlRepairStream::write(const uint8_t* data, const size_t length) {
  if (!started_ && length > 0) {
    started_ = true;
    passThrough_ = data[0] == 0xFE || data[0] == 0xFF || data[0] == 0 || (length > 1 && data[1] == 0);
  }
  if (passThrough_) return out_.write(data, length);
  for (size_t i = 0; i < length; ++i) decode(data[i]);
  return ok_ ? length : 0;
}

bool XhtmlRepairStream::finish() {
  if (passThrough_) return ok_;
  flushSequence();
  if (state_ == State::Entity) putEntity(false);
  // A chapter cut off inside a tag: end the tag, then everything around it.
  if (state_ == State::Value && !mute_) put(quote_ ? quote_ : '"');
  if (state_ == State::AttributeName || state_ == State::AfterAttributeName || state_ == State::BeforeValue) {
    if (state_ == State::AttributeName) beginAttribute();
    if (!mute_) put("=\"\"");
  }
  if (state_ == State::TagName) openTag();
  if (state_ >= State::Attributes && state_ <= State::Value) finishTag();
  if (state_ == State::Cdata) put("]]>");
  ensureRoot(false);
  state_ = State::Done;
  while (untrackedTags_ == 0 && !openTags_.empty()) popTag();
  flushBuffer();
  return ok_;
}

// Checks UTF-8. A byte that cannot be right is taken as Windows-1252, the usual reason for it.
void XhtmlRepairStream::decode(const uint8_t byte) {
  if (sequenceNeeded_ > 0) {
    if ((byte & 0xC0) == 0x80) {
      sequence_[sequenceLength_++] = byte;
      if (sequenceLength_ < sequenceNeeded_) return;
      uint32_t cp = sequence_[0] & (0x7F >> sequenceNeeded_);
      for (uint8_t i = 1; i < sequenceNeeded_; ++i) cp = (cp << 6) | (sequence_[i] & 0x3F);
      const uint32_t smallest = sequenceNeeded_ == 2 ? 0x80 : (sequenceNeeded_ == 3 ? 0x800 : 0x10000);
      if (cp < smallest || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF) || cp == 0xFFFE || cp == 0xFFFF) {
        flushSequence();
        return;
      }
      const uint8_t length = sequenceNeeded_;
      sequenceNeeded_ = sequenceLength_ = 0;
      // The byte order mark before the text is no text.
      if (cp == 0xFEFF && !rootSeen_) return;
      for (uint8_t i = 0; i < length; ++i) step(static_cast<char>(sequence_[i]));
      return;
    }
    flushSequence();
  }
  if (byte < 0x80) {
    if (byte >= 0x20 || isSpace(static_cast<char>(byte))) step(static_cast<char>(byte));
    return;
  }
  sequence_[0] = byte;
  sequenceLength_ = 1;
  sequenceNeeded_ = byte >= 0xF5 || byte < 0xC2 ? 0 : (byte < 0xE0 ? 2 : (byte < 0xF0 ? 3 : 4));
  if (singleByte_ || sequenceNeeded_ == 0) flushSequence();
}

void XhtmlRepairStream::flushSequence() {
  const uint8_t length = sequenceLength_;
  sequenceNeeded_ = sequenceLength_ = 0;
  for (uint8_t i = 0; i < length; ++i) {
    std::string utf8;
    utf8AppendCodepoint(sequence_[i] >= 0xA0 ? sequence_[i] : CP1252[sequence_[i] - 0x80], utf8);
    for (const char c : utf8) step(c);
  }
}

void XhtmlRepairStream::addToken(const char c) {
  if (tokenLength_ < MAX_NAME) token_[tokenLength_++] = c;
  token_[tokenLength_] = '\0';
}

bool XhtmlRepairStream::topTagIs(const char* name) const {
  const size_t length = strlen(name);
  return openTags_.size() > length && openTags_[openTags_.size() - length - 1] == '\n' &&
         openTags_.compare(openTags_.size() - length, length, name) == 0;
}

void XhtmlRepairStream::popTag() {
  const size_t start = openTags_.rfind('\n');
  put("</");
  put(openTags_.c_str() + start + 1);
  put('>');
  openTags_.resize(start);
}

// The first thing in the file. A piece without <html> gets one, because XML allows only one root.
void XhtmlRepairStream::ensureRoot(const bool isHtml) {
  if (rootSeen_) return;
  rootSeen_ = true;
  // A SYSTEM doctype makes expat hand over unknown entities (&nbsp;) instead of failing.
  put("<!DOCTYPE html SYSTEM \"x\">");
  if (isHtml) return;
  put("<html>");
  openTags_ += "\nhtml";
}

void XhtmlRepairStream::openTag() {
  strcpy(tagName_, token_);
  ensureRoot(strcmp(tagName_, "html") == 0);
  // <p>one<p>two and <li>one<li>two: the second one ends the first.
  if ((strcmp(tagName_, "p") == 0 || strcmp(tagName_, "li") == 0) && untrackedTags_ == 0 && topTagIs(tagName_)) {
    popTag();
  }
  put('<');
  put(tagName_);
  attributeCount_ = 0;
  slash_ = false;
  state_ = State::Attributes;
}

void XhtmlRepairStream::finishTag() {
  state_ = State::Text;
  // The root must stay open for what follows it.
  if ((slash_ && !openTags_.empty()) || isVoidElement(tagName_)) {
    put("/>");
    return;
  }
  put('>');
  if (untrackedTags_ > 0 || openTags_.size() + strlen(tagName_) + 1 > MAX_OPEN_TAG_BYTES) {
    untrackedTags_++;
  } else {
    openTags_ += '\n';
    openTags_ += tagName_;
  }
  if (strcmp(tagName_, "script") == 0 || strcmp(tagName_, "style") == 0) {
    state_ = State::RawText;
    matched_ = 0;
  }
}

void XhtmlRepairStream::closeTag(const char* name) {
  state_ = State::Text;
  if (isVoidElement(name)) return;
  if (untrackedTags_ > 0) {
    untrackedTags_--;
    put("</");
    put(name);
    put('>');
    return;
  }
  const std::string key = std::string("\n") + name;
  size_t found = openTags_.rfind(key);
  while (found != std::string::npos && found + key.size() < openTags_.size() && openTags_[found + key.size()] != '\n') {
    found = found == 0 ? std::string::npos : openTags_.rfind(key, found - 1);
  }
  if (found == std::string::npos) return;
  while (openTags_.size() > found) popTag();
  if (openTags_.empty()) state_ = State::Done;
}

void XhtmlRepairStream::beginAttribute() {
  uint32_t hash = 2166136261u;
  for (size_t i = 0; i < tokenLength_; ++i) hash = (hash ^ static_cast<uint8_t>(token_[i])) * 16777619u;
  const auto end = attributeHashes_ + attributeCount_;
  mute_ = attributeCount_ == MAX_ATTRIBUTES || std::find(attributeHashes_, end, hash) != end;
  if (mute_) return;
  attributeHashes_[attributeCount_++] = hash;
  put(' ');
  put(token_);
}

// token_ holds what followed an '&'.
void XhtmlRepairStream::putEntity(const bool terminated) {
  state_ = entityReturn_;
  if (state_ == State::Value && mute_) return;
  if (terminated && token_[0] == '#') {
    char* end = nullptr;
    const bool hex = token_[1] == 'x' || token_[1] == 'X';
    const unsigned long cp = strtoul(token_ + (hex ? 2 : 1), &end, hex ? 16 : 10);
    if (*end != '\0' || end == token_ + (hex ? 2 : 1) || cp > 0x10FFFF ||
        (cp < 0x20 && cp != 9 && cp != 10 && cp != 13) || (cp >= 0xD800 && cp <= 0xDFFF) || cp == 0xFFFE ||
        cp == 0xFFFF) {
      return;
    }
    put(hex ? "&#x" : "&#");
    put(token_ + (hex ? 2 : 1));
    put(';');
    return;
  }
  const bool sound = terminated && tokenLength_ > 0 && startsName(token_[0]);
  put(sound ? "&" : "&amp;");
  put(token_);
  if (terminated) put(';');
}

void XhtmlRepairStream::step(const char c) {
  switch (state_) {
    case State::Text:
      if (c == '<') {
        state_ = State::Lt;
        return;
      }
      if (!rootSeen_) {
        if (isSpace(c)) return;
        ensureRoot(false);
      }
      if (c == '&') {
        entityReturn_ = State::Text;
        state_ = State::Entity;
        beginToken();
        token_[0] = '\0';
      } else if (c == '>') {
        put("&gt;");  // "]]>" is not allowed in text
      } else {
        put(c);
      }
      return;

    case State::Entity:
      if (c == ';') {
        putEntity(true);
      } else if (tokenLength_ < MAX_NAME && (continuesName(c) || (c == '#' && tokenLength_ == 0))) {
        addToken(c);
      } else {
        putEntity(false);
        step(c);
      }
      return;

    case State::Lt:
      beginToken();
      if (startsName(c)) {
        addToken(lower(c));
        state_ = State::TagName;
      } else if (c == '/') {
        token_[0] = '\0';
        matched_ = 0;
        state_ = State::EndTagName;
      } else if (c == '!') {
        token_[0] = '\0';
        state_ = State::Bang;
      } else if (c == '?') {
        token_[0] = '\0';
        state_ = State::Instruction;
      } else {
        ensureRoot(false);
        put("&lt;");
        state_ = State::Text;
        step(c);
      }
      return;

    case State::TagName:
      if (continuesName(c)) {
        addToken(lower(c));
        return;
      }
      openTag();
      step(c);
      return;

    case State::EndTagName:
      if (c == '>' || c == '<') {
        closeTag(token_);
        if (c == '<') step(c);
      } else if (!continuesName(c)) {
        matched_ = 1;  // the name is complete
      } else if (matched_ == 0) {
        addToken(lower(c));
      }
      return;

    case State::Attributes:
      if (c == '>' || c == '<') {
        finishTag();
        if (c == '<') step(c);
      } else if (c == '/') {
        slash_ = true;
      } else if (startsName(c)) {
        slash_ = false;
        beginToken();
        addToken(lower(c));
        state_ = State::AttributeName;
      }
      return;

    case State::AttributeName:
      if (continuesName(c)) {
        addToken(lower(c));
        return;
      }
      beginAttribute();
      state_ = State::AfterAttributeName;
      step(c);
      return;

    case State::AfterAttributeName:
      if (isSpace(c)) return;
      if (c == '=') {
        state_ = State::BeforeValue;
        return;
      }
      if (!mute_) put("=\"\"");
      state_ = State::Attributes;
      step(c);
      return;

    case State::BeforeValue:
      if (isSpace(c)) return;
      quote_ = c == '"' || c == '\'' ? c : 0;
      if (!mute_) {
        put('=');
        put(quote_ ? quote_ : '"');
      }
      state_ = State::Value;
      if (!quote_) step(c);
      return;

    case State::Value:
      if (quote_ ? c == quote_ : (isSpace(c) || c == '>')) {
        if (!mute_) put(quote_ ? quote_ : '"');
        state_ = State::Attributes;
        if (!quote_) step(c);
      } else if (c == '&') {
        entityReturn_ = State::Value;
        state_ = State::Entity;
        beginToken();
        token_[0] = '\0';
      } else if (!mute_) {
        if (c == '<') {
          put("&lt;");
        } else if (c == '"' && !quote_) {
          put("&quot;");
        } else {
          put(c);
        }
      }
      return;

    case State::Bang:
      if (c == '>') {
        state_ = State::Text;
        return;
      }
      addToken(lower(c));
      if (strcmp(token_, "--") == 0) {
        state_ = State::Comment;
        matched_ = 0;
      } else if (strcmp(token_, "[cdata[") == 0) {
        ensureRoot(false);
        put("<![CDATA[");
        state_ = State::Cdata;
        matched_ = 0;
      } else if (c == '[' && !rootSeen_ && strncmp(token_, "doctype", 7) == 0) {
        matched_ = 0;
        state_ = State::Declaration;
      }
      return;

    case State::Comment:  // until -->
      if (c == '>' && matched_ >= 2) {
        state_ = State::Text;
      } else {
        matched_ = c == '-' ? static_cast<uint8_t>(std::min(matched_ + 1, 2)) : 0;
      }
      return;

    case State::Cdata:  // until ]]>
      put(c);
      if (c == '>' && matched_ >= 2) {
        state_ = State::Text;
      } else {
        matched_ = c == ']' ? static_cast<uint8_t>(std::min(matched_ + 1, 2)) : 0;
      }
      return;

    case State::Declaration:  // [ ... ]>, or the first element when the ] is missing
      if (c == ']') {
        matched_ = 1;
      } else if (c == '>' && matched_ == 1) {
        state_ = State::Text;
      } else if (matched_ == 2 && startsName(c)) {
        state_ = State::Lt;
        step(c);
      } else if (!isSpace(c)) {
        matched_ = c == '<' ? 2 : 0;
      }
      return;

    case State::Instruction: {  // <?xml ... ?>
      if (c != '>') {
        addToken(lower(c));
        return;
      }
      state_ = State::Text;
      singleByte_ = strncmp(token_, "xml", 3) == 0 &&
                    (strstr(token_, "iso-8859-1") || strstr(token_, "windows-1252") || strstr(token_, "latin1"));
      return;
    }

    case State::RawText: {  // until </script or </style
      const char* const name = tagName_;
      const char expected = matched_ == 0 ? '<' : (matched_ == 1 ? '/' : name[matched_ - 2]);
      if (lower(c) != expected) {
        matched_ = c == '<' ? 1 : 0;
        return;
      }
      matched_++;
      if (matched_ < 2 + strlen(name)) return;
      beginToken();
      for (const char* p = name; *p; ++p) addToken(*p);
      matched_ = 0;
      state_ = State::EndTagName;
      return;
    }

    case State::Done:
      return;
  }
}
