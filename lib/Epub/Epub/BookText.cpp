#include "BookText.h"

#include <Utf8.h>

#include <algorithm>
#include <cstdlib>

#include "htmlEntities.h"

namespace {

constexpr size_t MAX_TAG_BYTES = 512;
constexpr size_t MAX_ENTITY_BYTES = 16;

template <size_t N>
bool anyOf(const std::string_view name, const std::string_view (&names)[N]) {
  return std::find(std::begin(names), std::end(names), name) != std::end(names);
}

bool isHidden(const std::string_view name) {
  static constexpr std::string_view names[] = {"head", "script", "style", "rp"};
  return anyOf(name, names);
}

bool isVoid(const std::string_view name) {
  static constexpr std::string_view names[] = {"br", "hr", "img", "col", "input", "link", "meta", "wbr"};
  return anyOf(name, names);
}

// The value of id (or name, the older way to mark a link target) in "a class='x' id='y'".
std::string_view idOf(const std::string_view tag) {
  size_t pos = 0;
  while ((pos = tag.find('=', pos)) != std::string_view::npos) {
    size_t nameEnd = pos;
    while (nameEnd > 0 && tag[nameEnd - 1] <= ' ') --nameEnd;
    size_t nameStart = nameEnd;
    while (nameStart > 0 && tag[nameStart - 1] > ' ') --nameStart;
    size_t open = pos + 1;
    while (open < tag.size() && tag[open] <= ' ') ++open;
    if (open >= tag.size() || (tag[open] != '"' && tag[open] != '\'')) {
      ++pos;
      continue;
    }
    const size_t close = tag.find(tag[open], open + 1);
    if (close == std::string_view::npos) return {};
    const std::string_view attribute = tag.substr(nameStart, nameEnd - nameStart);
    if (attribute == "id" || attribute == "xml:id" || attribute == "name") {
      return tag.substr(open + 1, close - open - 1);
    }
    pos = close + 1;
  }
  return {};
}

bool isSpace(const uint32_t cp) { return cp <= ' ' || cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x3000; }

}  // namespace

bool ChapterTextReader::isBlock(const std::string_view name) {
  static constexpr std::string_view names[] = {
      "p",  "div", "li", "ul", "ol", "dl", "dt", "dd", "h1",    "h2",     "h3",         "h4",     "h5",
      "h6", "hr",  "br", "tr", "td", "th", "table", "aside", "section", "blockquote", "figure", "body"};
  return anyOf(name, names);
}

size_t ChapterTextReader::write(const uint8_t* data, const size_t size) {
  for (size_t i = 0; i < size; ++i) {
    if (done_) return i;
    consume(static_cast<char>(data[i]));
  }
  return done_ ? 0 : size;
}

void ChapterTextReader::consume(const char c) {
  if (state_ == State::Tag) {
    const bool comment = pending_.compare(0, 3, "!--") == 0;
    if (c == '>' && quote_ == 0 && (!comment || (pending_.size() >= 5 && pending_.compare(pending_.size() - 2, 2, "--") == 0))) {
      state_ = State::Text;
      finishTag();
      return;
    }
    if (comment) {
      // Only its last two characters matter: they tell where it ends.
      if (pending_.size() >= 6) pending_.erase(3, 1);
    } else if (quote_ != 0) {
      if (c == quote_) quote_ = 0;
    } else if (c == '"' || c == '\'') {
      quote_ = c;
    }
    if (pending_.size() < MAX_TAG_BYTES) pending_ += c;
    return;
  }
  if (state_ == State::Entity) {
    pending_ += c;
    if (c == ';' || c == '<' || pending_.size() >= MAX_ENTITY_BYTES) {
      state_ = State::Text;
      finishEntity();
    }
    return;
  }
  const uint8_t byte = static_cast<uint8_t>(c);
  if (c == '<' || c == '&') {
    codepointBytes_ = 0;
    quote_ = 0;
    state_ = c == '<' ? State::Tag : State::Entity;
    pending_.clear();
    if (c == '&') pending_ = c;
  } else if (byte < 0x80) {
    codepointBytes_ = 0;
    if (c != '\r') text(byte);  // the XML parser turns CR LF into LF
  } else if ((byte & 0xC0) != 0x80) {
    codepointBytes_ = byte >= 0xF0 ? 3 : byte >= 0xE0 ? 2 : 1;
    codepoint_ = byte & (0x3F >> codepointBytes_);
  } else if (codepointBytes_ > 0) {
    codepoint_ = (codepoint_ << 6) | (byte & 0x3F);
    if (--codepointBytes_ == 0) text(codepoint_);
  }
}

void ChapterTextReader::text(const uint32_t codepoint) {
  if (hiddenDepth_ == 0) onText(codepoint, offset_++);
}

void ChapterTextReader::finishTag() {
  std::string_view tag(pending_);
  if (tag.empty() || tag[0] == '!' || tag[0] == '?') return;
  const bool closing = tag[0] == '/';
  if (closing) tag.remove_prefix(1);
  size_t nameLength = 0;
  while (nameLength < tag.size() && tag[nameLength] > ' ' && tag[nameLength] != '/') ++nameLength;
  std::string name(tag.substr(0, nameLength));
  for (char& c : name) {
    if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  }
  const bool empty = !closing && ((!tag.empty() && tag.back() == '/') || isVoid(name));
  if (isHidden(name) && !empty) {
    if (!closing) {
      ++hiddenDepth_;
    } else if (hiddenDepth_ > 0) {
      --hiddenDepth_;
    }
  }
  onTag(name, closing, empty, closing ? std::string_view{} : idOf(tag));
}

void ChapterTextReader::finishEntity() {
  const std::string entity = pending_;
  if (entity.back() == ';') {
    if (const char* resolved = lookupHtmlEntity(entity.c_str(), entity.size())) {
      const auto* p = reinterpret_cast<const unsigned char*>(resolved);
      while (*p) text(utf8NextCodepoint(&p));
      return;
    }
    if (entity.size() > 3 && entity[1] == '#') {
      const bool hex = entity[2] == 'x' || entity[2] == 'X';
      char* end = nullptr;
      const unsigned long codepoint = std::strtoul(entity.c_str() + (hex ? 3 : 2), &end, hex ? 16 : 10);
      if (*end == ';' && codepoint > 0 && codepoint <= 0x10FFFF) {
        text(static_cast<uint32_t>(codepoint));
        return;
      }
    }
  }
  // Not an entity after all: a plain '&' in the text.
  text('&');
  for (size_t i = 1; i < entity.size() && !done_; ++i) consume(entity[i]);
}

ChapterTextSearch::ChapterTextSearch(const std::string_view query, const int spineIndex,
                                     std::vector<BookTextMatch>& matches, const size_t maxMatches)
    : spineIndex_(spineIndex), matches_(matches), maxMatches_(maxMatches) {
  const std::string text(query);
  const auto* p = reinterpret_cast<const unsigned char*>(text.c_str());
  while (*p && query_.size() < MAX_QUERY) {
    const uint32_t folded = fold(utf8NextCodepoint(&p));
    if (folded == 0 || (folded == ' ' && (query_.empty() || query_.back() == ' '))) continue;
    query_.push_back(folded);
  }
  while (!query_.empty() && query_.back() == ' ') query_.pop_back();
  done_ = query_.empty() || matches_.size() >= maxMatches_;
}

uint32_t ChapterTextSearch::fold(const uint32_t codepoint) {
  if (isSpace(codepoint)) return ' ';
  switch (codepoint) {
    case 0x00AD:  // soft hyphen
    case 0x200B:
    case 0x200C:  // the half space of Persian words
    case 0x200D:
    case 0xFEFF:
      return 0;
    case 0x2018:
    case 0x2019:
      return '\'';
    case 0x201C:
    case 0x201D:
      return '"';
    case 0x0643:
      return 0x06A9;  // Arabic kaf -> Persian kaf
    case 0x064A:
      return 0x06CC;  // Arabic ye -> Persian ye
    default:
      if (codepoint >= 0x064B && codepoint <= 0x0652) return 0;  // Persian vowel marks
      return utf8ToLower(codepoint);
  }
}

void ChapterTextSearch::onText(const uint32_t codepoint, const uint32_t offset) { add(codepoint, offset); }

void ChapterTextSearch::onTag(const std::string_view name, bool, bool, std::string_view) {
  // Words of two paragraphs do not belong together.
  if (isBlock(name)) add(' ', count_ > 0 ? seen(0).offset : 0);
}

void ChapterTextSearch::add(const uint32_t codepoint, const uint32_t offset) {
  const uint32_t folded = fold(codepoint);
  if (folded == ' ' && (count_ == 0 || seen(0).folded == ' ')) return;
  history_[count_ % HISTORY] = {folded == ' ' ? ' ' : codepoint, folded, offset};
  ++count_;

  if (stillToAdd_ > 0) {
    utf8AppendCodepoint(history_[(count_ - 1) % HISTORY].raw, matches_.back().snippet);
    if (--stillToAdd_ == 0) {
      matches_.back().snippet += "\xE2\x80\xA6";
      if (matches_.size() >= maxMatches_) {
        done_ = true;
        return;
      }
    }
  }
  if (folded != query_.back() || matches_.size() >= maxMatches_) return;

  size_t back = 0;
  const size_t available = std::min(count_, HISTORY);
  for (size_t q = query_.size(); q > 0; ++back) {
    if (back >= available) return;
    const uint32_t have = seen(back).folded;
    if (have == 0) continue;
    if (have != query_[q - 1]) return;
    --q;
  }

  // `back` is now one past the first letter of the match.
  if (stillToAdd_ > 0) matches_.back().snippet += "\xE2\x80\xA6";
  BookTextMatch match;
  match.spineIndex = spineIndex_;
  match.offset = seen(back - 1).offset;
  size_t first = std::min(available, back + BEFORE);
  const bool cut = first < count_;
  // Start at a word.
  while (cut && first > back && seen(first - 1).folded != ' ') --first;
  if (cut && first > back) --first;
  if (cut) match.snippet = "\xE2\x80\xA6";
  while (first > 0) utf8AppendCodepoint(seen(--first).raw, match.snippet);
  matches_.push_back(std::move(match));
  stillToAdd_ = AFTER;
}

void ChapterTextSearch::finish() {
  if (stillToAdd_ > 0 && matches_.back().snippet.back() == ' ') matches_.back().snippet.pop_back();
  stillToAdd_ = 0;
}

void FootnoteTextReader::onText(const uint32_t codepoint, uint32_t) {
  if (!found_) return;
  if (isSpace(codepoint)) {
    spacePending_ = true;
    return;
  }
  if (!text_.empty() && (breakPending_ || spacePending_)) text_ += breakPending_ ? '\n' : ' ';
  breakPending_ = spacePending_ = false;
  utf8AppendCodepoint(codepoint, text_);
  // A note's number and its back arrow are not the note.
  hasLetters_ |= (codepoint >= 'A' && codepoint <= 'Z') || (codepoint >= 'a' && codepoint <= 'z') ||
                 (codepoint >= 0xC0 && (codepoint < 0x2000 || codepoint >= 0x3040));
  if (text_.size() >= MAX_BYTES) {
    text_ += "\xE2\x80\xA6";
    done_ = true;
  }
}

void FootnoteTextReader::onTag(const std::string_view name, const bool closing, const bool empty,
                               const std::string_view id) {
  if (closing) {
    if (found_ && elementDepth_ != 0 && depth_ <= elementDepth_) {
      if (hasLetters_) {
        done_ = true;
      } else {
        elementDepth_ = 0;  // only a number in it: the text is in the next element
      }
    }
    --depth_;
  } else if (!empty) {
    ++depth_;
  }
  if (found_) {
    if (!isBlock(name)) return;
    breakPending_ = true;
    if (elementDepth_ == 0 && hasLetters_) done_ = true;
    return;
  }
  if (id.empty() || id != anchor_) return;
  found_ = true;
  if (isBlock(name) && !empty) elementDepth_ = depth_;
}

std::string FootnoteTextReader::take() { return hasLetters_ ? std::move(text_) : std::string{}; }
