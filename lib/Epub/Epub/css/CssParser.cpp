#include "CssParser.h"

#include <Arduino.h>
#include <Arena.h>
#include <ArenaVector.h>
#include <Logging.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstring>
#include <string_view>

namespace {

// Stack-allocated string buffer to avoid heap reallocations during parsing
// Provides string-like interface with fixed capacity
struct StackBuffer {
  static constexpr size_t CAPACITY = 1024;
  char data[CAPACITY];
  size_t len = 0;

  void push_back(char c) {
    if (len < CAPACITY - 1) {
      data[len++] = c;
    }
  }

  void clear() { len = 0; }
  bool empty() const { return len == 0; }
  size_t size() const { return len; }

  // Get string view of current content (zero-copy)
  std::string_view view() const { return std::string_view(data, len); }
  operator std::string_view() const noexcept { return view(); }
};

// Buffer size for reading CSS files
constexpr size_t READ_BUFFER_SIZE = 512;

// Maximum number of CSS rules to store in the selector map
// Prevents unbounded memory growth from pathological CSS files
constexpr size_t MAX_RULES = 1500;

// Maximum number of two-part descendant rules (ancestor subject) to store
constexpr size_t MAX_DESCENDANT_RULES = CssParser::MAX_DESCENDANT_RULES;

// Growing the selector containers uses throwing STL allocators. With firmware
// exceptions disabled, allocation failure aborts instead of returning an
// error, so stop early and let the caller persist a usable partial CSS cache.
constexpr size_t MIN_FREE_HEAP_FOR_RULE_GROWTH = 64 * 1024;
constexpr size_t MIN_LARGEST_BLOCK_FOR_RULE_GROWTH = 8 * 1024;


// Hydrating cached CSS rules is an optimization, not a requirement. Keep a
// larger heap floor than basic CSS application so low-memory books can still
// fall back to the disk-backed selector index.
constexpr size_t MIN_FREE_HEAP_FOR_CSS_RULE_ARENA = 96 * 1024;
constexpr size_t CSS_RULE_ARENA_MIN_FREE_AFTER_ALLOC = 80 * 1024;
constexpr size_t CSS_RULE_ARENA_EXTRA_BYTES = 1024;

// Maximum length for a single selector string
// Prevents parsing of extremely long or malformed selectors
constexpr size_t MAX_SELECTOR_LENGTH = 256;
constexpr size_t CSS_LENGTH_FIELD_COUNT = 12;
constexpr size_t CSS_LENGTH_BYTES = sizeof(float) + sizeof(uint8_t);
constexpr size_t CSS_FIXED_STYLE_BYTES = 6 * sizeof(uint8_t) + (CSS_LENGTH_FIELD_COUNT * CSS_LENGTH_BYTES) +
                                         4 * sizeof(uint8_t) + 3 * sizeof(uint8_t) + sizeof(uint32_t) +
                                         4 * 2 * sizeof(uint8_t) + 4 * sizeof(uint8_t);  // borders, shade, drop cap
static_assert(CSS_FIXED_STYLE_BYTES == 89,
              "CssStyle cache payload changed; update read/writeCssStylePayload and bump CSS_CACHE_VERSION");

// Check if character is CSS whitespace
constexpr bool isCssWhitespace(const char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

constexpr std::string_view trimCssWhitespace(std::string_view s) {
  while (!s.empty() && isCssWhitespace(s.front())) s.remove_prefix(1);
  while (!s.empty() && isCssWhitespace(s.back())) s.remove_suffix(1);
  return s;
}

constexpr char asciiToLower(const char c) { return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c; }

// Case-insensitive equality on ASCII. lowercaseKeyword MUST already be
// lowercase; CSS keywords are ASCII by spec so byte-wise tolower is safe.
constexpr bool iequalsAscii(std::string_view value, std::string_view lowercaseKeyword) {
  return std::equal(value.begin(), value.end(), lowercaseKeyword.begin(), lowercaseKeyword.end(),
                    [](char a, char b) { return asciiToLower(a) == b; });
}

// Walk s and invoke fn(token) for each non-empty run between delimiters.
// Tokens are boundary-trimmed and yielded as string_views into s; no
// allocation. Runs of consecutive delimiters coalesce — no empty tokens are
// emitted. `isDelimiter` is invoked once per character.
template <typename Pred, typename F>
void forEachDelimitedToken(std::string_view s, Pred isDelimiter, F&& fn) {
  size_t start = 0;
  for (size_t i = 0; i <= s.size(); ++i) {
    if (i == s.size() || isDelimiter(s[i])) {
      const std::string_view trimmed = trimCssWhitespace(s.substr(start, i - start));
      if (!trimmed.empty()) {
        fn(trimmed);
      }
      start = i + 1;
    }
  }
}

// FNV-1a per Fowler/Noll/Vo, sized to match size_t on the target. The firmware
// runs on a 32-bit core where size_t is 32 bits, so naively using the 64-bit
// constants would silently truncate FNV_PRIME to a non-prime and wreck hash
// distribution. The selection below picks the canonical 32- or 64-bit
// constants at compile time so the same source works in a 64-bit host
// simulator. `fnv1aMix` is the per-byte mix step; callers apply any
// byte-level transform (e.g. asciiToLower) first.
static_assert(sizeof(size_t) == 4 || sizeof(size_t) == 8, "FNV constants are only defined for 32- or 64-bit size_t");
constexpr size_t FNV_OFFSET_BASIS =
    sizeof(size_t) == 8 ? static_cast<size_t>(14695981039346656037ULL) : static_cast<size_t>(2166136261U);
constexpr size_t FNV_PRIME =
    sizeof(size_t) == 8 ? static_cast<size_t>(1099511628211ULL) : static_cast<size_t>(16777619U);

constexpr size_t fnv1aMix(size_t hash, unsigned char byte) { return (hash ^ byte) * FNV_PRIME; }

// Parse the entirety of s as a number into `out`. Accepts an optional leading
// '+' (which std::from_chars rejects by spec) so callers can pass CSS-style
// signed numbers without manual trimming. Returns false on empty input, a
// non-numeric suffix, or any from_chars error.
template <typename T>
bool tryParseNumber(std::string_view s, T& out) {
  const char* begin = s.data();
  const char* end = s.data() + s.size();
  if (begin < end && *begin == '+') ++begin;
  const auto r = std::from_chars(begin, end, out);
  return r.ec == std::errc{} && r.ptr == end;
}

// Collect up to 4 whitespace-separated tokens for a CSS edge-value shorthand
// (margin, padding, and the border-* family). Returns the number of tokens
// written; extras are silently dropped. Callers apply the 1/2/3/4-value
// fallback rule using the returned count.
size_t collectEdgeValueTokens(std::string_view s, std::string_view (&out)[4]) {
  size_t count = 0;
  forEachDelimitedToken(s, isCssWhitespace, [&](std::string_view tok) {
    if (count < 4) out[count++] = tok;
  });
  return count;
}

std::string_view stripTrailingImportant(std::string_view value) {
  constexpr std::string_view IMPORTANT = "!important";

  while (!value.empty() && isCssWhitespace(value.back())) {
    value.remove_suffix(1);
  }

  if (value.size() < IMPORTANT.size()) {
    return value;
  }

  const size_t suffixPos = value.size() - IMPORTANT.size();
  if (!iequalsAscii(value.substr(suffixPos), IMPORTANT)) {
    return value;
  }

  value.remove_suffix(IMPORTANT.size());
  while (!value.empty() && isCssWhitespace(value.back())) {
    value.remove_suffix(1);
  }
  return value;
}

bool tryInterpretCssPageBreak(std::string_view value, bool& out) {
  value = trimCssWhitespace(stripTrailingImportant(value));
  if (iequalsAscii(value, "always") || iequalsAscii(value, "page") || iequalsAscii(value, "left") ||
      iequalsAscii(value, "right")) {
    out = true;
    return true;
  }
  if (iequalsAscii(value, "auto") || iequalsAscii(value, "avoid") || iequalsAscii(value, "avoid-page")) {
    out = false;
    return true;
  }
  return false;
}

bool tryInterpretBackgroundBlack(std::string_view value, bool& out) {
  value = stripTrailingImportant(value);
  value = trimCssWhitespace(value);

  if (value.empty()) {
    return false;
  }

  bool sawExplicitNonBlack = false;
  size_t tokenStart = 0;
  for (size_t i = 0; i <= value.size(); ++i) {
    if (i == value.size() || isCssWhitespace(value[i])) {
      if (i > tokenStart) {
        const std::string_view token = value.substr(tokenStart, i - tokenStart);
        if (iequalsAscii(token, "black") || token == "#000" || token == "#000000") {
          out = true;
          return true;
        }
        if (iequalsAscii(token, "white") || token == "#fff" || token == "#ffffff" ||
            iequalsAscii(token, "transparent") || iequalsAscii(token, "none")) {
          sawExplicitNonBlack = true;
        }
      }
      tokenStart = i + 1;
    }
  }

  std::string compact;
  compact.reserve(value.size());
  for (const char c : value) {
    if (!isCssWhitespace(c)) {
      compact.push_back(asciiToLower(c));
    }
  }

  if (compact == "rgb(0,0,0)" || compact == "rgba(0,0,0,1)" || compact == "rgba(0,0,0,1.0)" ||
      compact.find("rgb(0,0,0)") != std::string::npos || compact.find("rgba(0,0,0,1)") != std::string::npos ||
      compact.find("rgba(0,0,0,1.0)") != std::string::npos) {
    out = true;
    return true;
  }

  if (sawExplicitNonBlack || compact == "transparent" || compact == "none") {
    out = false;
    return true;
  }

  return false;
}


// CSS pixels for a border width token (thin/medium/thick or a length); false if not a width.
bool interpretBorderWidth(const std::string_view token, uint8_t& out) {
  static constexpr std::string_view KEYWORDS[] = {"thin", "medium", "thick"};
  for (uint8_t i = 0; i < std::size(KEYWORDS); ++i) {
    if (iequalsAscii(token, KEYWORDS[i])) {
      out = i + 1;
      return true;
    }
  }
  size_t unitStart = token.size();
  for (size_t i = 0; i < token.size(); ++i) {
    if (!std::isdigit(static_cast<unsigned char>(token[i])) && token[i] != '.') {
      unitStart = i;
      break;
    }
  }
  float number = 0;
  if (unitStart == 0 || !tryParseNumber(token.substr(0, unitStart), number)) return false;
  const std::string_view unit = token.substr(unitStart);
  if (iequalsAscii(unit, "pt")) {
    number = number * 4.0f / 3.0f;
  } else if (iequalsAscii(unit, "em") || iequalsAscii(unit, "rem")) {
    number *= 16.0f;
  } else if (!unit.empty() && !iequalsAscii(unit, "px")) {
    return false;
  }
  // Hairlines stay visible; very thick borders are capped.
  out = number <= 0 ? 0 : static_cast<uint8_t>(std::clamp(number + 0.5f, 1.0f, 16.0f));
  return true;
}

bool interpretBorderStyle(const std::string_view token, CssBorderStyle& out) {
  if (iequalsAscii(token, "none") || iequalsAscii(token, "hidden")) {
    out = CssBorderStyle::None;
  } else if (iequalsAscii(token, "solid") || iequalsAscii(token, "groove") || iequalsAscii(token, "ridge") ||
             iequalsAscii(token, "inset") || iequalsAscii(token, "outset")) {
    out = CssBorderStyle::Solid;
  } else if (iequalsAscii(token, "double")) {
    out = CssBorderStyle::Double;
  } else if (iequalsAscii(token, "dotted")) {
    out = CssBorderStyle::Dotted;
  } else if (iequalsAscii(token, "dashed")) {
    out = CssBorderStyle::Dashed;
  } else {
    return false;
  }
  return true;
}

// "1px solid #000" -> width and style; colors are ignored (borders draw black).
CssBorderSide interpretBorderShorthand(const std::string_view value) {
  CssBorderSide side;
  bool hasWidth = false;
  forEachDelimitedToken(value, isCssWhitespace, [&](const std::string_view token) {
    uint8_t width = 0;
    CssBorderStyle style = CssBorderStyle::None;
    if (interpretBorderWidth(token, width)) {
      side.width = width;
      hasWidth = true;
    } else if (interpretBorderStyle(token, style)) {
      side.style = style;
    }
  });
  if (!hasWidth) side.width = 2;  // medium
  return side;
}

int hexNibble(const char c) {
  if (c >= '0' && c <= '9') return c - '0';
  const char lower = asciiToLower(c);
  return lower >= 'a' && lower <= 'f' ? lower - 'a' + 10 : -1;
}

// Perceived brightness (0-255) of the first color in a background value, or -1.
int colorLuminance(const std::string_view value) {
  const auto luminance = [](const int r, const int g, const int b) { return (r * 299 + g * 587 + b * 114) / 1000; };
  const size_t rgb = value.find("rgb");
  if (rgb != std::string_view::npos) {
    int channels[3] = {};
    int count = 0;
    int current = -1;
    for (size_t i = value.find('(', rgb); i != std::string_view::npos && i < value.size() && count < 3; ++i) {
      if (std::isdigit(static_cast<unsigned char>(value[i]))) {
        current = (current < 0 ? 0 : current * 10) + (value[i] - '0');
      } else if (current >= 0) {
        channels[count++] = value[i] == '%' ? current * 255 / 100 : std::min(current, 255);
        current = -1;
      }
    }
    return count == 3 ? luminance(channels[0], channels[1], channels[2]) : -1;
  }

  int result = -1;
  forEachDelimitedToken(value, isCssWhitespace, [&](const std::string_view token) {
    if (result >= 0) return;
    if (token.size() > 1 && token[0] == '#') {
      const std::string_view hex = token.substr(1);
      int c[3] = {-1, -1, -1};
      if (hex.size() == 3 || hex.size() == 4) {
        for (int i = 0; i < 3; ++i) c[i] = hexNibble(hex[i]) * 17;
      } else if (hex.size() == 6 || hex.size() == 8) {
        for (int i = 0; i < 3; ++i) c[i] = hexNibble(hex[2 * i]) * 16 + hexNibble(hex[2 * i + 1]);
      }
      if (c[0] >= 0 && c[1] >= 0 && c[2] >= 0) result = luminance(c[0], c[1], c[2]);
      return;
    }
    struct Named {
      std::string_view name;
      int luminance;
    };
    static constexpr Named NAMED[] = {
        {"white", 255},   {"whitesmoke", 245}, {"gainsboro", 220},   {"lightgray", 211}, {"lightgrey", 211},
        {"silver", 192},  {"darkgray", 169},   {"darkgrey", 169},    {"gray", 128},      {"grey", 128},
        {"dimgray", 105}, {"dimgrey", 105},    {"black", 0},         {"ivory", 254},     {"beige", 243},
        {"linen", 244},   {"lavender", 235},   {"transparent", 255},
    };
    for (const Named& named : NAMED) {
      if (iequalsAscii(token, named.name)) {
        result = named.luminance;
        return;
      }
    }
  });
  return result;
}

// Light backgrounds shade the box; white is invisible on paper, and dark ones
// are skipped because the text inside would stay black.
bool interpretShade(const std::string_view value) {
  const int luminance = colorLuminance(value);
  return luminance >= 128 && luminance < 240;
}

void parseBorderDeclaration(const std::string_view name, const std::string_view value, CssStyle& style) {
  CssBorderSide* sides[4] = {&style.borderTop, &style.borderRight, &style.borderBottom, &style.borderLeft};
  const auto markDefined = [&style](const size_t side, const bool width, const bool borderStyle) {
    if (width) style.borderWidthsDefined |= 1u << side;
    if (borderStyle) style.borderStylesDefined |= 1u << side;
    if (side == 0) style.defined.borderTop = 1;
    if (side == 1) style.defined.borderRight = 1;
    if (side == 2) style.defined.borderBottom = 1;
    if (side == 3) style.defined.borderLeft = 1;
  };
  static constexpr std::string_view SIDE_NAMES[] = {"top", "right", "bottom", "left"};

  if (iequalsAscii(name, "border")) {
    const CssBorderSide side = interpretBorderShorthand(value);
    for (size_t i = 0; i < 4; ++i) {
      *sides[i] = side;
      markDefined(i, true, true);
    }
    return;
  }

  // border-width / border-style take 1-4 edge values (top, right, bottom, left).
  const bool edgeWidths = iequalsAscii(name, "border-width");
  if (edgeWidths || iequalsAscii(name, "border-style")) {
    std::string_view tokens[4];
    const size_t count = collectEdgeValueTokens(value, tokens);
    if (count == 0) return;
    const size_t source[4] = {0, count >= 2 ? 1u : 0u, count >= 3 ? 2u : 0u, count >= 4 ? 3u : (count >= 2 ? 1u : 0u)};
    for (size_t i = 0; i < 4; ++i) {
      const std::string_view token = tokens[source[i]];
      if (edgeWidths ? interpretBorderWidth(token, sides[i]->width) : interpretBorderStyle(token, sides[i]->style)) {
        markDefined(i, edgeWidths, !edgeWidths);
      }
    }
    return;
  }

  // border-<side>, border-<side>-width, border-<side>-style
  if (name.size() <= 7 || name[6] != '-') return;
  const std::string_view prefix = name.substr(7);  // after "border-"
  for (size_t i = 0; i < 4; ++i) {
    if (prefix.size() < SIDE_NAMES[i].size() || !iequalsAscii(prefix.substr(0, SIDE_NAMES[i].size()), SIDE_NAMES[i])) {
      continue;
    }
    const std::string_view suffix = prefix.substr(SIDE_NAMES[i].size());
    if (suffix.empty()) {
      *sides[i] = interpretBorderShorthand(value);
      markDefined(i, true, true);
    } else if (iequalsAscii(suffix, "-width")) {
      if (interpretBorderWidth(trimCssWhitespace(value), sides[i]->width)) markDefined(i, true, false);
    } else if (iequalsAscii(suffix, "-style")) {
      if (interpretBorderStyle(trimCssWhitespace(value), sides[i]->style)) markDefined(i, false, true);
    }
    return;
  }
}

bool tryInterpretFontSize(std::string_view val, CssLength& out) {
  val = trimCssWhitespace(stripTrailingImportant(val));

  struct Keyword {
    std::string_view name;
    float scale;
    CssUnit unit;
  };
  static constexpr Keyword KEYWORDS[] = {
      {"xx-small", 0.6f, CssUnit::Rem}, {"x-small", 0.75f, CssUnit::Rem},  {"small", 0.89f, CssUnit::Rem},
      {"medium", 1.0f, CssUnit::Rem},   {"large", 1.2f, CssUnit::Rem},     {"x-large", 1.5f, CssUnit::Rem},
      {"xx-large", 2.0f, CssUnit::Rem}, {"xxx-large", 3.0f, CssUnit::Rem}, {"smaller", 0.83f, CssUnit::Em},
      {"larger", 1.2f, CssUnit::Em},
  };
  for (const Keyword& keyword : KEYWORDS) {
    if (iequalsAscii(val, keyword.name)) {
      out = CssLength{keyword.scale, keyword.unit};
      return true;
    }
  }

  size_t unitStart = val.size();
  for (size_t i = 0; i < val.size(); ++i) {
    if (!std::isdigit(static_cast<unsigned char>(val[i])) && val[i] != '.' && val[i] != '+' && val[i] != '-') {
      unitStart = i;
      break;
    }
  }
  float number = 0;
  if (!tryParseNumber(val.substr(0, unitStart), number) || !(number > 0)) return false;

  // Absolute sizes resolve against the CSS default body size: 16px = 12pt = 1rem.
  const std::string_view unit = val.substr(unitStart);
  if (unit.empty() || iequalsAscii(unit, "px")) {
    out = CssLength{number / 16.0f, CssUnit::Rem};
  } else if (iequalsAscii(unit, "pt")) {
    out = CssLength{number / 12.0f, CssUnit::Rem};
  } else if (iequalsAscii(unit, "rem")) {
    out = CssLength{number, CssUnit::Rem};
  } else if (iequalsAscii(unit, "em")) {
    out = CssLength{number, CssUnit::Em};
  } else if (unit == "%") {
    out = CssLength{number / 100.0f, CssUnit::Em};
  } else if (iequalsAscii(unit, "ex") || iequalsAscii(unit, "ch")) {
    out = CssLength{number / 2.0f, CssUnit::Em};
  } else {
    return false;
  }
  return true;
}

constexpr uint8_t MAX_INITIAL_LETTER = 6;

}  // anonymous namespace

// Transparent case-insensitive hash/equal. Bodies live here (rather than
// inline in the header) so they can share the anonymous-namespace asciiToLower
// with the other ASCII helpers in this translation unit.

size_t CssParser::SvHash::operator()(std::string_view sv) const noexcept {
  size_t h = FNV_OFFSET_BASIS;
  for (char c : sv) h = fnv1aMix(h, asciiToLower(c));
  return h;
}

size_t CssParser::SvHash::operator()(const std::string& s) const noexcept { return operator()(std::string_view(s)); }

size_t CssParser::SvHash::operator()(CompositeKey k) const noexcept {
  // Hash the case-folded concatenation of every piece without materializing
  // it — the running hash continues across pieces as if they were one buffer.
  size_t h = FNV_OFFSET_BASIS;
  for (std::string_view piece : k.pieces) {
    for (char c : piece) h = fnv1aMix(h, asciiToLower(c));
  }
  return h;
}

bool CssParser::SvEqual::operator()(std::string_view a, std::string_view b) const noexcept {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (asciiToLower(a[i]) != asciiToLower(b[i])) return false;
  }
  return true;
}

bool CssParser::SvEqual::operator()(const std::string& a, std::string_view b) const noexcept {
  return operator()(std::string_view(a), b);
}

bool CssParser::SvEqual::operator()(std::string_view a, const std::string& b) const noexcept {
  return operator()(a, std::string_view(b));
}

bool CssParser::SvEqual::operator()(const std::string& a, const std::string& b) const noexcept {
  return operator()(std::string_view(a), std::string_view(b));
}

bool CssParser::SvEqual::operator()(CompositeKey k, std::string_view sv) const noexcept {
  size_t total = 0;
  for (std::string_view piece : k.pieces) total += piece.size();
  if (total != sv.size()) return false;
  size_t i = 0;
  for (std::string_view piece : k.pieces) {
    for (char c : piece) {
      if (asciiToLower(c) != asciiToLower(sv[i++])) return false;
    }
  }
  return true;
}

bool CssParser::SvEqual::operator()(std::string_view sv, CompositeKey k) const noexcept { return operator()(k, sv); }

// Property value interpreters

CssTextAlign CssParser::interpretAlignment(std::string_view val) {
  val = trimCssWhitespace(val);

  if (iequalsAscii(val, "left") || iequalsAscii(val, "start")) return CssTextAlign::Left;
  if (iequalsAscii(val, "right") || iequalsAscii(val, "end")) return CssTextAlign::Right;
  if (iequalsAscii(val, "center")) return CssTextAlign::Center;
  if (iequalsAscii(val, "justify")) return CssTextAlign::Justify;

  return CssTextAlign::Left;
}

CssFontStyle CssParser::interpretFontStyle(std::string_view val) {
  val = trimCssWhitespace(val);

  if (iequalsAscii(val, "inherit")) return CssFontStyle::Inherit;
  if (iequalsAscii(val, "italic") || iequalsAscii(val, "oblique")) return CssFontStyle::Italic;
  return CssFontStyle::Normal;
}

CssFontWeight CssParser::interpretFontWeight(std::string_view val) {
  val = trimCssWhitespace(val);

  if (iequalsAscii(val, "inherit")) return CssFontWeight::Inherit;
  // Named values
  if (iequalsAscii(val, "bold") || iequalsAscii(val, "bolder")) return CssFontWeight::Bold;
  if (iequalsAscii(val, "normal") || iequalsAscii(val, "lighter")) return CssFontWeight::Normal;

  // Numeric values: 100-900
  // CSS spec: 400 = normal, 700 = bold
  // We use: 0-400 = normal, 700+ = bold, 500-600 = normal (conservative)
  long numericWeight = 0;
  if (tryParseNumber(val, numericWeight)) {
    return numericWeight >= 700 ? CssFontWeight::Bold : CssFontWeight::Normal;
  }
  return CssFontWeight::Normal;
}

CssFontVariantCaps CssParser::interpretFontVariantCaps(std::string_view val) {
  val = trimCssWhitespace(stripTrailingImportant(val));

  CssFontVariantCaps result = CssFontVariantCaps::Normal;
  forEachDelimitedToken(val, isCssWhitespace, [&](const std::string_view token) {
    if (iequalsAscii(token, "small-caps")) {
      result = CssFontVariantCaps::SmallCaps;
    } else if (iequalsAscii(token, "normal")) {
      result = CssFontVariantCaps::Normal;
    }
  });
  return result;
}

CssTextDecoration CssParser::interpretDecoration(std::string_view val) {
  // text-decoration can have multiple space-separated values. Compare whole tokens
  // so malformed values like "notunderline" do not accidentally enable a line.
  CssTextDecoration result = CssTextDecoration::None;
  bool explicitNone = false;
  forEachDelimitedToken(val, isCssWhitespace, [&](const std::string_view token) {
    if (iequalsAscii(token, "none")) {
      explicitNone = true;
    } else if (iequalsAscii(token, "underline")) {
      result = result | CssTextDecoration::Underline;
    } else if (iequalsAscii(token, "line-through")) {
      result = result | CssTextDecoration::LineThrough;
    }
  });
  return explicitNone ? CssTextDecoration::None : result;
}

CssLength CssParser::interpretLength(std::string_view val) {
  CssLength result;
  tryInterpretLength(val, result);
  return result;
}

bool CssParser::tryInterpretLength(std::string_view val, CssLength& out) {
  val = trimCssWhitespace(val);
  if (val.empty()) {
    out = CssLength{};
    return false;
  }

  size_t unitStart = val.size();
  for (size_t i = 0; i < val.size(); ++i) {
    const char c = val[i];
    if (!std::isdigit(c) && c != '.' && c != '-' && c != '+') {
      unitStart = i;
      break;
    }
  }

  float numericValue;
  if (!tryParseNumber(val.substr(0, unitStart), numericValue)) {
    out = CssLength{};
    return false;  // No number parsed (e.g. auto, inherit, initial)
  }

  const std::string_view unitPart = val.substr(unitStart);
  auto unit = CssUnit::Pixels;
  if (iequalsAscii(unitPart, "em")) {
    unit = CssUnit::Em;
  } else if (iequalsAscii(unitPart, "rem")) {
    unit = CssUnit::Rem;
  } else if (iequalsAscii(unitPart, "pt")) {
    unit = CssUnit::Points;
  } else if (unitPart == "%") {
    unit = CssUnit::Percent;
  }

  out = CssLength{numericValue, unit};
  return true;
}

// Declaration parsing

void CssParser::parseDeclarationIntoStyle(std::string_view decl, CssStyle& style) {
  const size_t colonPos = decl.find(':');
  if (colonPos == std::string_view::npos || colonPos == 0) return;

  const std::string_view name = trimCssWhitespace(decl.substr(0, colonPos));
  const std::string_view value = trimCssWhitespace(decl.substr(colonPos + 1));

  if (name.empty() || value.empty()) return;

  if (iequalsAscii(name, "text-align")) {
    style.textAlign = interpretAlignment(value);
    style.defined.textAlign = 1;
  } else if (iequalsAscii(name, "font-style")) {
    style.fontStyle = interpretFontStyle(value);
    style.defined.fontStyle = 1;
  } else if (iequalsAscii(name, "font-weight")) {
    style.fontWeight = interpretFontWeight(value);
    style.defined.fontWeight = 1;
  } else if (iequalsAscii(name, "text-transform")) {
    const std::string_view transform = stripTrailingImportant(value);
    if (iequalsAscii(transform, "uppercase")) {
      style.textTransform = CssTextTransform::Uppercase;
    } else if (iequalsAscii(transform, "lowercase")) {
      style.textTransform = CssTextTransform::Lowercase;
    } else if (iequalsAscii(transform, "capitalize")) {
      style.textTransform = CssTextTransform::Capitalize;
    } else if (iequalsAscii(transform, "none")) {
      style.textTransform = CssTextTransform::None;
    }
  } else if (iequalsAscii(name, "font-variant") || iequalsAscii(name, "font-variant-caps")) {
    style.fontVariantCaps = interpretFontVariantCaps(value);
    style.defined.fontVariantCaps = 1;
  } else if (iequalsAscii(name, "text-decoration") || iequalsAscii(name, "text-decoration-line")) {
    style.textDecoration = interpretDecoration(value);
    style.defined.textDecoration = 1;
  } else if (iequalsAscii(name, "text-indent")) {
    style.textIndent = interpretLength(value);
    style.defined.textIndent = 1;
  } else if (iequalsAscii(name, "margin-top")) {
    style.marginTop = interpretLength(value);
    style.defined.marginTop = 1;
  } else if (iequalsAscii(name, "margin-bottom")) {
    style.marginBottom = interpretLength(value);
    style.defined.marginBottom = 1;
  } else if (iequalsAscii(name, "margin-left")) {
    style.marginLeft = interpretLength(value);
    style.defined.marginLeft = 1;
  } else if (iequalsAscii(name, "margin-right")) {
    style.marginRight = interpretLength(value);
    style.defined.marginRight = 1;
  } else if (iequalsAscii(name, "margin")) {
    std::string_view margins[4];
    const size_t count = collectEdgeValueTokens(value, margins);
    if (count > 0) {
      style.marginTop = interpretLength(margins[0]);
      style.marginRight = count >= 2 ? interpretLength(margins[1]) : style.marginTop;
      style.marginBottom = count >= 3 ? interpretLength(margins[2]) : style.marginTop;
      style.marginLeft = count >= 4 ? interpretLength(margins[3]) : style.marginRight;
      style.defined.marginTop = style.defined.marginRight = style.defined.marginBottom = style.defined.marginLeft = 1;
    }
  } else if (iequalsAscii(name, "padding-top")) {
    style.paddingTop = interpretLength(value);
    style.defined.paddingTop = 1;
  } else if (iequalsAscii(name, "padding-bottom")) {
    style.paddingBottom = interpretLength(value);
    style.defined.paddingBottom = 1;
  } else if (iequalsAscii(name, "padding-left")) {
    style.paddingLeft = interpretLength(value);
    style.defined.paddingLeft = 1;
  } else if (iequalsAscii(name, "padding-right")) {
    style.paddingRight = interpretLength(value);
    style.defined.paddingRight = 1;
  } else if (iequalsAscii(name, "padding")) {
    std::string_view paddings[4];
    const size_t count = collectEdgeValueTokens(value, paddings);
    if (count > 0) {
      style.paddingTop = interpretLength(paddings[0]);
      style.paddingRight = count >= 2 ? interpretLength(paddings[1]) : style.paddingTop;
      style.paddingBottom = count >= 3 ? interpretLength(paddings[2]) : style.paddingTop;
      style.paddingLeft = count >= 4 ? interpretLength(paddings[3]) : style.paddingRight;
      style.defined.paddingTop = style.defined.paddingRight = style.defined.paddingBottom = style.defined.paddingLeft =
          1;
    }
  } else if (iequalsAscii(name, "height")) {
    CssLength len;
    if (tryInterpretLength(value, len)) {
      style.imageHeight = len;
      style.defined.imageHeight = 1;
    }
  } else if (iequalsAscii(name, "width")) {
    CssLength len;
    if (tryInterpretLength(value, len)) {
      style.imageWidth = len;
      style.defined.imageWidth = 1;
    }
  } else if (iequalsAscii(name, "display")) {
    const std::string_view displayValue = stripTrailingImportant(value);
    style.display = iequalsAscii(displayValue, "none")     ? CssDisplay::None
                    : iequalsAscii(displayValue, "inline") ? CssDisplay::Inline
                                                           : CssDisplay::Block;
    style.defined.display = 1;
  } else if (iequalsAscii(name, "background") || iequalsAscii(name, "background-color")) {
    bool backgroundBlack = false;
    if (tryInterpretBackgroundBlack(value, backgroundBlack)) {
      style.backgroundBlack = backgroundBlack;
      style.defined.backgroundBlack = 1;
    }
    style.shaded = interpretShade(value);
    style.defined.shaded = 1;
  } else if (name.size() >= 6 && iequalsAscii(name.substr(0, 6), "border")) {
    parseBorderDeclaration(name, stripTrailingImportant(value), style);
  } else if (iequalsAscii(name, "font-size")) {
    CssLength size;
    if (tryInterpretFontSize(value, size)) {
      style.fontSize = size;
      style.defined.fontSize = 1;
    }
  } else if (iequalsAscii(name, "float")) {
    style.floatLeft = iequalsAscii(stripTrailingImportant(value), "left");
    style.defined.floatLeft = 1;
  } else if (iequalsAscii(name, "initial-letter")) {
    uint32_t lines = 0;
    forEachDelimitedToken(value, isCssWhitespace, [&](const std::string_view token) {
      float number = 0;
      if (lines == 0 && tryParseNumber(token, number) && number >= 1) lines = static_cast<uint32_t>(number + 0.5f);
    });
    style.initialLetter = static_cast<uint8_t>(std::min<uint32_t>(lines, MAX_INITIAL_LETTER));
    style.defined.initialLetter = 1;
  } else if (iequalsAscii(name, "direction")) {
    const std::string_view directionValue = stripTrailingImportant(value);
    if (iequalsAscii(directionValue, "rtl")) {
      style.direction = CssTextDirection::Rtl;
      style.defined.direction = 1;
    } else if (iequalsAscii(directionValue, "ltr")) {
      style.direction = CssTextDirection::Ltr;
      style.defined.direction = 1;
    }
  } else if (iequalsAscii(name, "vertical-align")) {
    if (iequalsAscii(value, "super")) {
      style.verticalAlign = CssVerticalAlign::Super;
      style.defined.verticalAlign = 1;
    } else if (iequalsAscii(value, "sub")) {
      style.verticalAlign = CssVerticalAlign::Sub;
      style.defined.verticalAlign = 1;
    }
  } else if (iequalsAscii(name, "list-style-type")) {
    const std::string_view listStyleValue = stripTrailingImportant(value);
    style.listStyleType = iequalsAscii(listStyleValue, "none") ? CssListStyleType::None : CssListStyleType::Disc;
    style.defined.listStyleType = 1;
  } else if (iequalsAscii(name, "page-break-before") || iequalsAscii(name, "break-before")) {
    bool pageBreakBefore = false;
    if (tryInterpretCssPageBreak(value, pageBreakBefore)) {
      style.pageBreakBefore = pageBreakBefore;
      style.defined.pageBreakBefore = 1;
    }
  } else if (iequalsAscii(name, "page-break-after") || iequalsAscii(name, "break-after")) {
    bool pageBreakAfter = false;
    if (tryInterpretCssPageBreak(value, pageBreakAfter)) {
      style.pageBreakAfter = pageBreakAfter;
      style.defined.pageBreakAfter = 1;
    }
  }
}

CssStyle CssParser::parseDeclarations(std::string_view declBlock) {
  CssStyle style;

  size_t start = 0;
  for (size_t i = 0; i <= declBlock.size(); ++i) {
    if (i == declBlock.size() || declBlock[i] == ';') {
      if (i > start) {
        parseDeclarationIntoStyle(declBlock.substr(start, i - start), style);
      }
      start = i + 1;
    }
  }

  return style;
}

// Returns true if a simple selector (tag, .class, or tag.class) matches the element.
// Matching is ASCII case-insensitive; class tokens are read without allocation.
bool CssParser::selectorMatchesElement(std::string_view selector, std::string_view tag, std::string_view classAttr) {
  if (selector.empty()) return false;

  const size_t dotPos = selector.find('.');
  if (dotPos == std::string::npos) {
    return iequalsAscii(selector, tag);
  }

  const std::string_view selectorTag(selector.data(), dotPos);
  const std::string_view selectorClass(selector.data() + dotPos + 1, selector.size() - dotPos - 1);

  if (!selectorTag.empty() && !iequalsAscii(selectorTag, tag)) return false;

  if (classAttr.empty()) return false;
  bool matched = false;
  forEachDelimitedToken(classAttr, isCssWhitespace, [&](std::string_view cls) {
    if (iequalsAscii(cls, selectorClass)) matched = true;
  });
  return matched;
}

// Rule processing

CssParser::ParsedRule* CssParser::findPsramParsedRule(const std::string_view selector) const {
  if (!parsedRuleBuckets_) return nullptr;
  const size_t bucket = SvHash{}(selector) % PARSED_RULE_BUCKETS;
  for (auto* rule = parsedRuleBuckets_[bucket]; rule; rule = rule->bucketNext) {
    if (SvEqual{}(rule->selector, selector)) return rule;
  }
  return nullptr;
}

bool CssParser::addPsramParsedRule(const std::string_view selector, const CssStyle& style) {
  if (!parsedRuleBuckets_) {
    if (!parsedRuleArena_.init(4096)) return false;  // Arena logs fallible allocation failures.
    parsedRuleBuckets_ = arenaNewArray<ParsedRule*>(parsedRuleArena_, PARSED_RULE_BUCKETS);
    if (!parsedRuleBuckets_) {
      LOG_ERR("CSS", "Failed to allocate PSRAM rule buckets");
      return false;
    }
  }
  const auto checkpoint = parsedRuleArena_.save();
  auto* key = static_cast<char*>(parsedRuleArena_.alloc(selector.size(), alignof(char)));
  auto* rule = arenaNew<ParsedRule>(parsedRuleArena_);
  if (!key || !rule) {
    parsedRuleArena_.restore(checkpoint);
    LOG_ERR("CSS", "Failed to allocate PSRAM CSS rule (%u existing)", static_cast<unsigned>(psramParsedRuleCount_));
    return false;
  }
  memcpy(key, selector.data(), selector.size());
  rule->selector = {key, selector.size()};
  rule->style = style;
  const size_t bucket = SvHash{}(selector) % PARSED_RULE_BUCKETS;
  rule->bucketNext = parsedRuleBuckets_[bucket];
  rule->next = parsedRuleHead_;
  parsedRuleBuckets_[bucket] = parsedRuleHead_ = rule;
  ++psramParsedRuleCount_;
  return true;
}

bool CssParser::processRuleBlockWithStyle(std::string_view selectorGroup, const CssStyle& style) {
  // Skip rules that don't define any supported properties to save RAM.
  if (!style.defined.anySet() && !style.hasTextTransform()) {
    return true;
  }

  // Check if we've reached the rule limit before processing
  if (parsedRuleCount() >= MAX_RULES) {
    LOG_ERR("CSS", "Reached max rules limit (%zu), treating CSS parse as incomplete", MAX_RULES);
    return false;
  }

  // Walk comma-separated selectors in place — no vector allocation. Selectors
  // with unsupported syntax (combinators, attributes, pseudo, etc.) are skipped
  // silently; the only heap allocation per kept selector is the std::string
  // map key, which is unavoidable since the map owns its keys.
  bool limitReached = false;
  auto hasHeapForRuleGrowth = [&]() {
    const size_t freeHeap = ESP.getFreeHeap();
    const size_t largestBlock = ESP.getMaxAllocHeap();
    if (freeHeap >= MIN_FREE_HEAP_FOR_RULE_GROWTH && largestBlock >= MIN_LARGEST_BLOCK_FOR_RULE_GROWTH) {
      return true;
    }
    LOG_ERR("CSS", "Stopping CSS parse before rule allocation (free=%u maxAlloc=%u rules=%u)",
            static_cast<unsigned>(freeHeap), static_cast<unsigned>(largestBlock),
            static_cast<unsigned>(parsedRuleCount()));
    return false;
  };
  forEachDelimitedToken(
      selectorGroup, [](char c) { return c == ','; },
      [&](std::string_view sel) {
        if (limitReached) return;

        if (sel.size() > MAX_SELECTOR_LENGTH) {
          LOG_DBG("CSS", "Selector too long (%zu > %zu), skipping", sel.size(), MAX_SELECTOR_LENGTH);
          return;
        }

        // "p::first-letter" / ".dc:first-letter" (drop caps) store as "!p" / "!.dc".
        std::array<char, MAX_SELECTOR_LENGTH + 1> firstLetterKey{};
        for (const std::string_view pseudo : {std::string_view("::first-letter"), std::string_view(":first-letter")}) {
          if (sel.size() <= pseudo.size() || !iequalsAscii(sel.substr(sel.size() - pseudo.size()), pseudo)) continue;
          const std::string_view base = trimCssWhitespace(sel.substr(0, sel.size() - pseudo.size()));
          if (base.empty() || base.size() + 1 > MAX_SELECTOR_LENGTH ||
              base.find_first_of(" \t\n\r\f") != std::string_view::npos) {
            return;
          }
          firstLetterKey[0] = FIRST_LETTER_PREFIX;
          memcpy(firstLetterKey.data() + 1, base.data(), base.size());
          sel = std::string_view(firstLetterKey.data(), base.size() + 1);
          break;
        }

        constexpr std::string_view kUnsupportedSelectorChars = "+>[:#~*";
        if (sel.find_first_of(kUnsupportedSelectorChars) != std::string_view::npos) return;

        const bool isDescendantSelector = sel.find_first_of(" \t\n\r\f") != std::string_view::npos;
        if (isDescendantSelector) {
          if (descendantRules_.size() >= MAX_DESCENDANT_RULES) return;

          std::string_view parts[2];
          size_t partCount = 0;
          forEachDelimitedToken(sel, isCssWhitespace, [&](std::string_view part) {
            if (partCount < 2) parts[partCount] = part;
            ++partCount;
          });
          if (partCount != 2) return;

          auto isSimpleSelector = [](std::string_view s) -> bool {
            int dotCount = 0;
            for (const char c : s) {
              if (c == '#' || c == ':' || c == '[' || c == '+' || c == '~' || c == '>' || c == '*') return false;
              if (c == '.') ++dotCount;
            }
            return dotCount <= 1;
          };
          if (!isSimpleSelector(parts[0]) || !isSimpleSelector(parts[1])) return;

          auto it = std::find_if(descendantRules_.begin(), descendantRules_.end(), [&](const DescendantRule& rule) {
            return iequalsAscii(rule.ancestorSelector, parts[0]) && iequalsAscii(rule.subjectSelector, parts[1]);
          });
          if (it != descendantRules_.end()) {
            it->style.applyOver(style);
          } else {
            if (!hasHeapForRuleGrowth()) {
              limitReached = true;
              return;
            }
            descendantRules_.push_back({std::string(parts[0]), std::string(parts[1]), style});
          }
          return;
        }

        // Skip if this would exceed the rule limit
        if (parsedRuleCount() >= MAX_RULES) {
          LOG_ERR("CSS", "Reached max rules limit, treating CSS parse as incomplete");
          limitReached = true;
          return;
        }

        // Store or merge with existing. Hash/equal are case-insensitive, so two
        // selectors that differ only in ASCII case collide on insert and merge.
        if (usePsramParsedRules_) {
          if (auto* existing = findPsramParsedRule(sel)) {
            existing->style.applyOver(style);
          } else if (!hasHeapForRuleGrowth() || !addPsramParsedRule(sel, style)) {
            limitReached = true;
          }
          return;
        }
        auto it = rulesBySelector_.find(sel);
        if (it != rulesBySelector_.end()) {
          it->second.applyOver(style);
        } else {
          if (!hasHeapForRuleGrowth()) {
            limitReached = true;
            return;
          }
          rulesBySelector_.emplace(std::string(sel), style);
        }
      });
  return !limitReached;
}

// Main parsing entry point

bool CssParser::loadFromStream(FsFile& source) {
  if (!source) {
    LOG_ERR("CSS", "Cannot read from invalid file");
    return false;
  }

  size_t totalRead = 0;

  // Use stack-allocated buffers for parsing to avoid heap reallocations
  StackBuffer selector;
  StackBuffer declBuffer;

  bool inComment = false;
  bool maybeSlash = false;
  bool prevStar = false;

  bool inAtRule = false;
  int atDepth = 0;
  std::string atName;

  int bodyDepth = 0;
  bool skippingRule = false;
  bool stopParsing = false;
  CssStyle currentStyle;

  auto handleChar = [&](const char c) {
    if (inAtRule) {
      if (atName.size() < 6) {
        atName.push_back(static_cast<char>(c | 0x20));
        if (atName == "import") sawImport_ = true;
      }
      if (c == '{') {
        ++atDepth;
      } else if (c == '}') {
        if (atDepth > 0) --atDepth;
        if (atDepth == 0) inAtRule = false;
      } else if (c == ';' && atDepth == 0) {
        inAtRule = false;
      }
      return;
    }

    if (bodyDepth == 0) {
      if (selector.empty() && isCssWhitespace(c)) {
        return;
      }
      if (c == '@' && selector.empty()) {
        inAtRule = true;
        atDepth = 0;
        atName.clear();
        return;
      }
      if (c == '{') {
        bodyDepth = 1;
        currentStyle = CssStyle{};
        declBuffer.clear();
        if (selector.size() > MAX_SELECTOR_LENGTH * 4) {
          skippingRule = true;
        }
        return;
      }
      selector.push_back(c);
      return;
    }

    // bodyDepth > 0
    if (c == '{') {
      ++bodyDepth;
      return;
    }
    if (c == '}') {
      --bodyDepth;
      if (bodyDepth == 0) {
        if (!skippingRule && !declBuffer.empty()) {
          parseDeclarationIntoStyle(declBuffer, currentStyle);
        }
        if (!skippingRule) {
          stopParsing = !processRuleBlockWithStyle(selector, currentStyle);
        }
        selector.clear();
        declBuffer.clear();
        skippingRule = false;
        return;
      }
      return;
    }
    if (bodyDepth > 1) {
      return;
    }
    if (!skippingRule) {
      if (c == ';') {
        if (!declBuffer.empty()) {
          parseDeclarationIntoStyle(declBuffer, currentStyle);
          declBuffer.clear();
        }
      } else {
        declBuffer.push_back(c);
      }
    }
  };

  char buffer[READ_BUFFER_SIZE];
  while (!stopParsing && source.available()) {
    int bytesRead = source.read(buffer, sizeof(buffer));
    if (bytesRead <= 0) break;

    totalRead += static_cast<size_t>(bytesRead);

    for (int i = 0; i < bytesRead && !stopParsing; ++i) {
      const char c = buffer[i];

      if (inComment) {
        if (prevStar && c == '/') {
          inComment = false;
          prevStar = false;
          continue;
        }
        prevStar = c == '*';
        continue;
      }

      if (maybeSlash) {
        if (c == '*') {
          inComment = true;
          maybeSlash = false;
          prevStar = false;
          continue;
        }
        handleChar('/');
        maybeSlash = false;
        // fall through to process current char
      }

      if (c == '/') {
        maybeSlash = true;
        continue;
      }

      handleChar(c);
    }
  }

  if (!stopParsing && maybeSlash) {
    handleChar('/');
  }

  if (stopParsing) {
    LOG_ERR("CSS", "CSS parse stopped after %zu bytes with %zu selector rules and %zu descendant rules loaded",
            totalRead, parsedRuleCount(), descendantRules_.size());
    return false;
  }

  return true;
}

// Style resolution

CssStyle CssParser::resolveStyle(std::string_view tagName, std::string_view classAttr,
                                 const std::vector<CssAncestorEntry>& ancestors) const {
  // CrossPoint #4032: lookup borrows the stored rules without allocating, so it runs at any free heap
  // (skipping it under low memory dropped book styling, mostly on the X3).
  CssStyle result;

  // 1. Apply element-level style (lowest priority).
  CssStyle matchedStyle;
  if (lookupRule(tagName, matchedStyle)) {
    result.applyOver(matchedStyle);
  }

  // 2. Apply two-part descendant rules — higher specificity than bare element, lower than class.
  if (!ancestors.empty() && !descendantRules_.empty()) {
    for (const auto& rule : descendantRules_) {
      if (!selectorMatchesElement(rule.subjectSelector, tagName, classAttr)) continue;
      for (const auto& anc : ancestors) {
        if (selectorMatchesElement(rule.ancestorSelector, anc.tag, anc.classAttr)) {
          result.applyOver(rule.style);
          break;
        }
      }
    }
  }

  if (classAttr.empty()) return result;

  // TODO: Support combinations of classes (e.g. style on .class1.class2)
  // 2. Apply class styles (medium priority).
  forEachDelimitedToken(classAttr, isCssWhitespace, [&](std::string_view cls) {
    if (cls.size() + 1 > MAX_SELECTOR_LENGTH) return;
    std::array<char, MAX_SELECTOR_LENGTH> selector{};
    selector[0] = '.';
    memcpy(selector.data() + 1, cls.data(), cls.size());
    if (lookupRule(std::string_view(selector.data(), cls.size() + 1), matchedStyle)) {
      result.applyOver(matchedStyle);
    }
  });

  // TODO: Support combinations of classes (e.g. style on p.class1.class2)
  // 3. Apply element.class styles (higher priority).
  forEachDelimitedToken(classAttr, isCssWhitespace, [&](std::string_view cls) {
    if (tagName.size() + 1 + cls.size() > MAX_SELECTOR_LENGTH) return;
    std::array<char, MAX_SELECTOR_LENGTH> selector{};
    memcpy(selector.data(), tagName.data(), tagName.size());
    selector[tagName.size()] = '.';
    memcpy(selector.data() + tagName.size() + 1, cls.data(), cls.size());
    if (lookupRule(std::string_view(selector.data(), tagName.size() + 1 + cls.size()), matchedStyle)) {
      result.applyOver(matchedStyle);
    }
  });

  return result;
}

CssStyle CssParser::resolveFirstLetterStyle(const std::string_view tagName, const std::string_view classAttr) const {
  CssStyle result;
  std::array<char, MAX_SELECTOR_LENGTH + 1> selector{};
  selector[0] = FIRST_LETTER_PREFIX;
  CssStyle matched;
  const auto lookup = [&](const size_t len) {
    if (lookupRule(std::string_view(selector.data(), len), matched)) result.applyOver(matched);
  };
  if (tagName.size() + 1 <= MAX_SELECTOR_LENGTH) {
    memcpy(selector.data() + 1, tagName.data(), tagName.size());
    lookup(tagName.size() + 1);
  }
  forEachDelimitedToken(classAttr, isCssWhitespace, [&](const std::string_view cls) {
    if (cls.size() + 2 > MAX_SELECTOR_LENGTH) return;
    selector[1] = '.';
    memcpy(selector.data() + 2, cls.data(), cls.size());
    lookup(cls.size() + 2);
  });
  forEachDelimitedToken(classAttr, isCssWhitespace, [&](const std::string_view cls) {
    if (tagName.size() + cls.size() + 2 > MAX_SELECTOR_LENGTH) return;
    memcpy(selector.data() + 1, tagName.data(), tagName.size());
    selector[tagName.size() + 1] = '.';
    memcpy(selector.data() + tagName.size() + 2, cls.data(), cls.size());
    lookup(tagName.size() + cls.size() + 2);
  });
  return result;
}

// Inline style parsing (static - doesn't need rule database)

CssStyle CssParser::parseInlineStyle(std::string_view styleValue) { return parseDeclarations(styleValue); }

// Cache serialization

// Cache file name (magic + version identify Crossink-owned CSS rule caches)
constexpr char rulesCache[] = "/css_rules.cache";
constexpr char rulesCacheTmp[] = "/css_rules.cache.tmp";
constexpr char rulesCacheBackup[] = "/css_rules.cache.bak";

uint32_t CssParser::selectorHash(std::string_view selector) {
  uint32_t h = 2166136261U;
  for (char c : selector) {
    h ^= static_cast<uint8_t>(asciiToLower(c));
    h *= 16777619U;
  }
  return h;
}

uint32_t CssParser::selectorSecondaryHash(std::string_view selector) {
  uint32_t h = 5381U;
  for (char c : selector) {
    h = ((h << 5U) + h) ^ static_cast<uint8_t>(asciiToLower(c));
  }
  return h;
}

bool CssParser::writeCssStylePayload(FsFile& file, const CssStyle& style) {
  auto writeBytes = [&file](const void* data, const size_t len) -> bool {
    return len == 0 || file.write(reinterpret_cast<const uint8_t*>(data), len) == len;
  };
  auto writeByte = [&writeBytes](const uint8_t value) -> bool { return writeBytes(&value, sizeof(value)); };
  auto writeLength = [&writeBytes, &writeByte](const CssLength& len) -> bool {
    return writeBytes(&len.value, sizeof(len.value)) && writeByte(static_cast<uint8_t>(len.unit));
  };

  if (!writeByte(static_cast<uint8_t>(style.textAlign)) || !writeByte(static_cast<uint8_t>(style.fontStyle)) ||
      !writeByte(static_cast<uint8_t>(style.fontWeight)) || !writeByte(static_cast<uint8_t>(style.textDecoration)) ||
      !writeByte(static_cast<uint8_t>(style.fontVariantCaps)) ||
      !writeByte(static_cast<uint8_t>(style.textTransform)) || !writeLength(style.textIndent) ||
      !writeLength(style.marginTop) || !writeLength(style.marginBottom) || !writeLength(style.marginLeft) ||
      !writeLength(style.marginRight) || !writeLength(style.paddingTop) || !writeLength(style.paddingBottom) ||
      !writeLength(style.paddingLeft) || !writeLength(style.paddingRight) || !writeLength(style.imageHeight) ||
      !writeLength(style.imageWidth) || !writeByte(static_cast<uint8_t>(style.display)) ||
      !writeByte(static_cast<uint8_t>(style.backgroundBlack ? 1 : 0)) ||
      !writeByte(static_cast<uint8_t>(style.verticalAlign)) || !writeByte(static_cast<uint8_t>(style.direction)) ||
      !writeByte(static_cast<uint8_t>(style.pageBreakBefore ? 1 : 0)) ||
      !writeByte(static_cast<uint8_t>(style.pageBreakAfter ? 1 : 0)) ||
      !writeByte(static_cast<uint8_t>(style.listStyleType)) || !writeLength(style.fontSize)) {
    return false;
  }
  for (const CssBorderSide* side : {&style.borderTop, &style.borderRight, &style.borderBottom, &style.borderLeft}) {
    if (!writeByte(side->width) || !writeByte(static_cast<uint8_t>(side->style))) return false;
  }
  if (!writeByte(static_cast<uint8_t>(style.borderWidthsDefined | (style.borderStylesDefined << 4))) ||
      !writeByte(style.shaded ? 1 : 0) || !writeByte(style.floatLeft ? 1 : 0) || !writeByte(style.initialLetter)) {
    return false;
  }

  uint32_t definedBits = 0;
  if (style.defined.textAlign) definedBits |= 1 << 0;
  if (style.defined.fontStyle) definedBits |= 1 << 1;
  if (style.defined.fontWeight) definedBits |= 1 << 2;
  if (style.defined.textDecoration) definedBits |= 1 << 3;
  if (style.defined.textIndent) definedBits |= 1 << 4;
  if (style.defined.marginTop) definedBits |= 1 << 5;
  if (style.defined.marginBottom) definedBits |= 1 << 6;
  if (style.defined.marginLeft) definedBits |= 1 << 7;
  if (style.defined.marginRight) definedBits |= 1 << 8;
  if (style.defined.paddingTop) definedBits |= 1 << 9;
  if (style.defined.paddingBottom) definedBits |= 1 << 10;
  if (style.defined.paddingLeft) definedBits |= 1 << 11;
  if (style.defined.paddingRight) definedBits |= 1 << 12;
  if (style.defined.imageHeight) definedBits |= 1 << 13;
  if (style.defined.imageWidth) definedBits |= 1 << 14;
  if (style.defined.display) definedBits |= 1 << 15;
  if (style.defined.backgroundBlack) definedBits |= 1 << 16;
  if (style.defined.verticalAlign) definedBits |= 1 << 17;
  if (style.defined.direction) definedBits |= 1 << 18;
  if (style.defined.listStyleType) definedBits |= 1 << 19;
  if (style.defined.pageBreakBefore) definedBits |= 1 << 20;
  if (style.defined.pageBreakAfter) definedBits |= 1 << 21;
  if (style.defined.fontVariantCaps) definedBits |= 1 << 22;
  if (style.defined.fontSize) definedBits |= 1 << 23;
  if (style.defined.borderTop) definedBits |= 1 << 24;
  if (style.defined.borderRight) definedBits |= 1 << 25;
  if (style.defined.borderBottom) definedBits |= 1 << 26;
  if (style.defined.borderLeft) definedBits |= 1 << 27;
  if (style.defined.shaded) definedBits |= 1 << 28;
  if (style.defined.floatLeft) definedBits |= 1 << 29;
  if (style.defined.initialLetter) definedBits |= 1 << 30;
  return writeBytes(&definedBits, sizeof(definedBits));
}

bool CssParser::readCssStylePayload(FsFile& file, CssStyle& style) {
  auto readLength = [&file](CssLength& len) -> bool {
    if (file.read(&len.value, sizeof(len.value)) != sizeof(len.value)) return false;
    uint8_t unitVal;
    if (file.read(&unitVal, 1) != 1) return false;
    len.unit = static_cast<CssUnit>(unitVal);
    return true;
  };

  uint8_t enumVal;
  if (file.read(&enumVal, 1) != 1) return false;
  style.textAlign = static_cast<CssTextAlign>(enumVal);
  if (file.read(&enumVal, 1) != 1) return false;
  style.fontStyle = static_cast<CssFontStyle>(enumVal);
  if (file.read(&enumVal, 1) != 1) return false;
  style.fontWeight = static_cast<CssFontWeight>(enumVal);
  if (file.read(&enumVal, 1) != 1) return false;
  style.textDecoration = static_cast<CssTextDecoration>(enumVal & CSS_TEXT_DECORATION_MASK);
  if (file.read(&enumVal, 1) != 1) return false;
  style.fontVariantCaps = static_cast<CssFontVariantCaps>(enumVal);
  if (file.read(&enumVal, 1) != 1 || enumVal > static_cast<uint8_t>(CssTextTransform::Unset)) return false;
  style.textTransform = static_cast<CssTextTransform>(enumVal);
  if (!readLength(style.textIndent) || !readLength(style.marginTop) || !readLength(style.marginBottom) ||
      !readLength(style.marginLeft) || !readLength(style.marginRight) || !readLength(style.paddingTop) ||
      !readLength(style.paddingBottom) || !readLength(style.paddingLeft) || !readLength(style.paddingRight) ||
      !readLength(style.imageHeight) || !readLength(style.imageWidth)) {
    return false;
  }
  uint8_t displayVal;
  if (file.read(&displayVal, 1) != 1) return false;
  style.display = static_cast<CssDisplay>(displayVal);
  uint8_t backgroundBlackVal = 0;
  if (file.read(&backgroundBlackVal, 1) != 1) return false;
  style.backgroundBlack = backgroundBlackVal != 0;
  uint8_t verticalAlignVal = 0;
  if (file.read(&verticalAlignVal, 1) != 1) return false;
  style.verticalAlign = static_cast<CssVerticalAlign>(verticalAlignVal);
  uint8_t directionVal = 0;
  if (file.read(&directionVal, 1) != 1) return false;
  style.direction = static_cast<CssTextDirection>(directionVal);
  uint8_t pageBreakVal = 0;
  if (file.read(&pageBreakVal, 1) != 1) return false;
  style.pageBreakBefore = pageBreakVal != 0;
  if (file.read(&pageBreakVal, 1) != 1) return false;
  style.pageBreakAfter = pageBreakVal != 0;
  uint8_t listStyleTypeVal = 0;
  if (file.read(&listStyleTypeVal, 1) != 1 || listStyleTypeVal > static_cast<uint8_t>(CssListStyleType::None)) {
    return false;
  }
  style.listStyleType = static_cast<CssListStyleType>(listStyleTypeVal);
  if (!readLength(style.fontSize)) return false;
  for (CssBorderSide* side : {&style.borderTop, &style.borderRight, &style.borderBottom, &style.borderLeft}) {
    uint8_t borderStyle = 0;
    if (file.read(&side->width, 1) != 1 || file.read(&borderStyle, 1) != 1) return false;
    if (borderStyle > static_cast<uint8_t>(CssBorderStyle::Dashed)) return false;
    side->style = static_cast<CssBorderStyle>(borderStyle);
  }
  uint8_t extras[4] = {};
  if (file.read(extras, sizeof(extras)) != sizeof(extras)) return false;
  if (extras[1] > 1 || extras[2] > 1 || extras[3] > MAX_INITIAL_LETTER) return false;
  style.borderWidthsDefined = extras[0] & 0x0f;
  style.borderStylesDefined = extras[0] >> 4;
  style.shaded = extras[1] != 0;
  style.floatLeft = extras[2] != 0;
  style.initialLetter = extras[3];

  uint32_t definedBits = 0;
  if (file.read(&definedBits, sizeof(definedBits)) != sizeof(definedBits)) return false;
  style.defined.textAlign = (definedBits & 1 << 0) != 0;
  style.defined.fontStyle = (definedBits & 1 << 1) != 0;
  style.defined.fontWeight = (definedBits & 1 << 2) != 0;
  style.defined.textDecoration = (definedBits & 1 << 3) != 0;
  style.defined.textIndent = (definedBits & 1 << 4) != 0;
  style.defined.marginTop = (definedBits & 1 << 5) != 0;
  style.defined.marginBottom = (definedBits & 1 << 6) != 0;
  style.defined.marginLeft = (definedBits & 1 << 7) != 0;
  style.defined.marginRight = (definedBits & 1 << 8) != 0;
  style.defined.paddingTop = (definedBits & 1 << 9) != 0;
  style.defined.paddingBottom = (definedBits & 1 << 10) != 0;
  style.defined.paddingLeft = (definedBits & 1 << 11) != 0;
  style.defined.paddingRight = (definedBits & 1 << 12) != 0;
  style.defined.imageHeight = (definedBits & 1 << 13) != 0;
  style.defined.imageWidth = (definedBits & 1 << 14) != 0;
  style.defined.display = (definedBits & 1 << 15) != 0;
  style.defined.backgroundBlack = (definedBits & 1 << 16) != 0;
  style.defined.verticalAlign = (definedBits & 1 << 17) != 0;
  style.defined.direction = (definedBits & 1 << 18) != 0;
  style.defined.listStyleType = (definedBits & 1 << 19) != 0;
  style.defined.pageBreakBefore = (definedBits & 1 << 20) != 0;
  style.defined.pageBreakAfter = (definedBits & 1 << 21) != 0;
  style.defined.fontVariantCaps = (definedBits & 1 << 22) != 0;
  style.defined.fontSize = (definedBits & 1 << 23) != 0;
  style.defined.borderTop = (definedBits & 1 << 24) != 0;
  style.defined.borderRight = (definedBits & 1 << 25) != 0;
  style.defined.borderBottom = (definedBits & 1 << 26) != 0;
  style.defined.borderLeft = (definedBits & 1 << 27) != 0;
  style.defined.shaded = (definedBits & 1 << 28) != 0;
  style.defined.floatLeft = (definedBits & 1 << 29) != 0;
  style.defined.initialLetter = (definedBits & 1 << 30) != 0;
  return true;
}

bool CssParser::readRuleFromDiskAtOffset(const uint32_t ruleOffset, std::string_view selector,
                                         CssStyle& outStyle) const {
  FsFile file;
  if (!Storage.openFileForRead("CSS", cachePath + rulesCache, file)) {
    return false;
  }

  char selectorBuf[MAX_SELECTOR_LENGTH];
  uint16_t selectorLen = 0;
  bool ok = file.seek(ruleOffset) && file.read(&selectorLen, sizeof(selectorLen)) == sizeof(selectorLen) &&
            selectorLen == selector.size() && selectorLen <= MAX_SELECTOR_LENGTH &&
            file.read(selectorBuf, selectorLen) == selectorLen &&
            SvEqual{}(std::string_view(selectorBuf, selectorLen), selector) && readCssStylePayload(file, outStyle);
  file.close();
  return ok;
}

bool CssParser::lookupArenaRule(std::string_view selector, CssStyle& outStyle) const {
  if (!cachedRules_ || cachedRuleTableCount_ == 0 || selector.empty() || selector.size() > MAX_SELECTOR_LENGTH) {
    return false;
  }

  const uint32_t h = selectorHash(selector);
  const uint32_t secondaryHash = selectorSecondaryHash(selector);
  auto* begin = cachedRules_;
  auto* end = cachedRules_ + cachedRuleTableCount_;
  auto* it =
      std::lower_bound(begin, end, h, [](const CachedRule& rule, const uint32_t key) { return rule.hash < key; });
  for (; it != end && it->hash == h; ++it) {
    if (it->secondaryHash == secondaryHash && it->selectorLen == selector.size()) {
      outStyle = it->style;
      return true;
    }
  }
  return false;
}

bool CssParser::lookupRule(std::string_view selector, CssStyle& outStyle) const {
  if (const auto* rule = findPsramParsedRule(selector)) {
    outStyle = rule->style;
    return true;
  }
  if (auto it = rulesBySelector_.find(selector); it != rulesBySelector_.end()) {
    outStyle = it->second;
    return true;
  }
  if (selector.empty() || selector.size() > MAX_SELECTOR_LENGTH || !cacheIndexLoaded_) {
    return false;
  }

  if (lookupArenaRule(selector, outStyle)) {
    return true;
  }
  if (cachedRuleTableCount_ == cachedRuleCount_) {
    return false;
  }

  const uint32_t h = selectorHash(selector);
  auto it = std::lower_bound(cacheRuleOffsets_.begin(), cacheRuleOffsets_.end(), h,
                             [](const SelectorEntry& e, const uint32_t key) { return e.hash < key; });
  for (; it != cacheRuleOffsets_.end() && it->hash == h; ++it) {
    if (readRuleFromDiskAtOffset(it->offset, selector, outStyle)) {
      return true;
    }
  }
  return false;
}

bool CssParser::hasCache() const { return Storage.exists((cachePath + rulesCache).c_str()); }

CssParser::CacheStatus CssParser::inspectCache() const {
  if (cachePath.empty() || !hasCache()) {
    return CacheStatus::Missing;
  }

  FsFile file;
  if (!Storage.openFileForRead("CSS", cachePath + rulesCache, file)) {
    return CacheStatus::Invalid;
  }
  struct FileGuard {
    FsFile& file;
    ~FileGuard() {
      if (file.isOpen()) file.close();
    }
  } fileGuard{file};

  const auto readExact = [&file](void* out, const size_t size) { return file.read(out, size) == size; };
  const auto skipBytes = [&file](const size_t size) {
    if (static_cast<size_t>(file.available()) < size) return false;
    return file.seek(file.position() + size);
  };

  uint32_t magic = 0;
  uint8_t version = 0;
  uint8_t flags = 0;
  uint16_t ruleCount = 0;
  if (!readExact(&magic, sizeof(magic)) || magic != CSS_CACHE_MAGIC || !readExact(&version, sizeof(version)) ||
      version != CSS_CACHE_VERSION || !readExact(&flags, sizeof(flags)) || (flags & ~CSS_CACHE_FLAG_PARTIAL) != 0 ||
      !readExact(&ruleCount, sizeof(ruleCount)) || ruleCount > MAX_RULES) {
    return CacheStatus::Invalid;
  }

  if (!skipBytes(static_cast<size_t>(ruleCount) * sizeof(SelectorEntry))) {
    return CacheStatus::Invalid;
  }
  for (uint16_t i = 0; i < ruleCount; ++i) {
    uint16_t selectorLen = 0;
    if (!readExact(&selectorLen, sizeof(selectorLen)) || selectorLen == 0 || selectorLen > MAX_SELECTOR_LENGTH ||
        !skipBytes(static_cast<size_t>(selectorLen) + CSS_FIXED_STYLE_BYTES)) {
      return CacheStatus::Invalid;
    }
  }

  uint16_t descendantCount = 0;
  if (!readExact(&descendantCount, sizeof(descendantCount)) || descendantCount > MAX_DESCENDANT_RULES) {
    return CacheStatus::Invalid;
  }
  for (uint16_t i = 0; i < descendantCount; ++i) {
    for (uint8_t selectorIndex = 0; selectorIndex < 2; ++selectorIndex) {
      uint16_t selectorLen = 0;
      if (!readExact(&selectorLen, sizeof(selectorLen)) || selectorLen == 0 || selectorLen > MAX_SELECTOR_LENGTH ||
          !skipBytes(selectorLen)) {
        return CacheStatus::Invalid;
      }
    }
    if (!skipBytes(CSS_FIXED_STYLE_BYTES)) {
      return CacheStatus::Invalid;
    }
  }

  return (flags & CSS_CACHE_FLAG_PARTIAL) != 0 ? CacheStatus::Partial : CacheStatus::Complete;
}

void CssParser::deleteCache() const {
  if (hasCache()) Storage.remove((cachePath + rulesCache).c_str());
  Storage.remove((cachePath + rulesCacheTmp).c_str());
  Storage.remove((cachePath + rulesCacheBackup).c_str());
}

bool CssParser::saveToCache(const bool complete) const {
  if (cachePath.empty()) {
    return false;
  }

  const std::string finalPath = cachePath + rulesCache;
  const std::string tmpPath = cachePath + rulesCacheTmp;
  const std::string backupPath = cachePath + rulesCacheBackup;

  Storage.remove(tmpPath.c_str());

  FsFile file;
  if (!Storage.openFileForWrite("CSS", tmpPath, file)) {
    return false;
  }

  bool writeOk = true;
  auto writeBytes = [&file, &writeOk](const void* data, const size_t len) -> bool {
    if (!writeOk) return false;
    if (len == 0) return true;
    if (file.write(reinterpret_cast<const uint8_t*>(data), len) != len) {
      writeOk = false;
    }
    return writeOk;
  };
  auto writeByte = [&writeBytes](const uint8_t value) -> bool { return writeBytes(&value, sizeof(value)); };

  // Write header
  const uint32_t magic = CssParser::CSS_CACHE_MAGIC;
  writeBytes(&magic, sizeof(magic));
  writeByte(CssParser::CSS_CACHE_VERSION);
  writeByte(static_cast<uint8_t>(complete ? 0 : CSS_CACHE_FLAG_PARTIAL));

  // Write rule count
  const auto ruleCount = static_cast<uint16_t>(parsedRuleCount());
  writeBytes(&ruleCount, sizeof(ruleCount));

  Arena indexArena;
  if (!indexArena.init(4096)) {
    LOG_ERR("CSS", "Failed to allocate selector index arena");
    file.close();
    Storage.remove(tmpPath.c_str());
    return false;
  }
  ArenaVector<SelectorEntry> indexEntries(indexArena);
  if (!indexEntries.reserve(ruleCount)) {
    LOG_ERR("CSS", "Failed to reserve selector index (%u rules)", ruleCount);
    file.close();
    Storage.remove(tmpPath.c_str());
    return false;
  }
  const SelectorEntry zeroEntry{0, 0};
  for (uint16_t i = 0; i < ruleCount; ++i) {
    writeBytes(&zeroEntry, sizeof(zeroEntry));
  }

  // Write each simple rule: selector string + CssStyle fields
  auto writeRule = [&](const std::string_view selector, const CssStyle& style) {
    const uint32_t ruleOffset = file.position();
    const auto selectorLen = static_cast<uint16_t>(selector.size());
    if (!writeBytes(&selectorLen, sizeof(selectorLen)) || !writeBytes(selector.data(), selectorLen) ||
        !writeCssStylePayload(file, style)) {
      writeOk = false;
      return;
    }
    if (!indexEntries.push_back({selectorHash(selector), ruleOffset})) {
      writeOk = false;
    }
  };
  for (const auto& pair : rulesBySelector_) {
    writeRule(pair.first, pair.second);
    if (!writeOk) break;
  }
  for (const auto* rule = parsedRuleHead_; rule && writeOk; rule = rule->next) {
    writeRule(rule->selector, rule->style);
  }

  // Write descendant rules: count, then (ancestorSelector, subjectSelector, CssStyle) per entry
  const auto descendantCount = static_cast<uint16_t>(descendantRules_.size());
  writeBytes(&descendantCount, sizeof(descendantCount));
  for (const auto& rule : descendantRules_) {
    const auto ancLen = static_cast<uint16_t>(rule.ancestorSelector.size());
    if (!writeBytes(&ancLen, sizeof(ancLen)) || !writeBytes(rule.ancestorSelector.data(), ancLen)) {
      writeOk = false;
      break;
    }
    const auto subLen = static_cast<uint16_t>(rule.subjectSelector.size());
    if (!writeBytes(&subLen, sizeof(subLen)) || !writeBytes(rule.subjectSelector.data(), subLen) ||
        !writeCssStylePayload(file, rule.style)) {
      writeOk = false;
      break;
    }
  }

  if (!writeOk) {
    LOG_ERR("CSS", "Failed to write temporary CSS cache");
    file.close();
    Storage.remove(tmpPath.c_str());
    return false;
  }

  std::sort(indexEntries.begin(), indexEntries.end(),
            [](const SelectorEntry& a, const SelectorEntry& b) { return a.hash < b.hash; });
  if (!file.seek(sizeof(uint32_t) + sizeof(uint8_t) + sizeof(uint8_t) + sizeof(uint16_t))) {
    LOG_ERR("CSS", "Failed to seek CSS index placeholder");
    file.close();
    Storage.remove(tmpPath.c_str());
    return false;
  }
  for (const auto& entry : indexEntries) {
    if (!writeBytes(&entry, sizeof(entry))) {
      break;
    }
  }
  if (!writeOk) {
    LOG_ERR("CSS", "Failed to patch CSS index");
    file.close();
    Storage.remove(tmpPath.c_str());
    return false;
  }

  file.close();

  Storage.remove(backupPath.c_str());
  const bool hadExistingCache = Storage.exists(finalPath.c_str());
  if (hadExistingCache && !Storage.rename(finalPath.c_str(), backupPath.c_str())) {
    LOG_ERR("CSS", "Failed to backup existing CSS cache before replace");
    Storage.remove(tmpPath.c_str());
    return false;
  }

  if (!Storage.rename(tmpPath.c_str(), finalPath.c_str())) {
    LOG_ERR("CSS", "Failed to promote temporary CSS cache");
    Storage.remove(tmpPath.c_str());
    if (hadExistingCache) {
      Storage.rename(backupPath.c_str(), finalPath.c_str());
    }
    return false;
  }

  if (hadExistingCache) {
    Storage.remove(backupPath.c_str());
  }

  return true;
}

bool CssParser::loadFromCache() {
  if (cachePath.empty()) {
    return false;
  }

  FsFile file;
  if (!Storage.openFileForRead("CSS", cachePath + rulesCache, file)) {
    return false;
  }
  struct FileGuard {
    FsFile& f;
    explicit FileGuard(FsFile& f) : f(f) {}
    // Ensure we only close an open file.
    ~FileGuard() {
      if (f.isOpen()) f.close();
    }
  } fileGuard(file);

  // Clear existing rules
  clear();
  cachePartial_ = false;

  // Read and verify header
  uint32_t magic = 0;
  if (file.read(&magic, sizeof(magic)) != sizeof(magic) || magic != CssParser::CSS_CACHE_MAGIC) {
    LOG_DBG("CSS", "Cache magic mismatch, removing stale cache for rebuild");
    file.close();
    Storage.remove((cachePath + rulesCache).c_str());
    return false;
  }

  uint8_t version = 0;
  if (file.read(&version, 1) != 1 || version != CssParser::CSS_CACHE_VERSION) {
    LOG_DBG("CSS", "Cache version mismatch (got %u, expected %u), removing stale cache for rebuild", version,
            CssParser::CSS_CACHE_VERSION);
    // Explicitly close() file before calling Storage.remove()
    file.close();
    Storage.remove((cachePath + rulesCache).c_str());
    return false;
  }

  uint8_t flags = 0;
  if (file.read(&flags, 1) != 1) {
    LOG_DBG("CSS", "Cache flags missing, removing stale cache for rebuild");
    file.close();
    Storage.remove((cachePath + rulesCache).c_str());
    return false;
  }
  if ((flags & ~CSS_CACHE_FLAG_PARTIAL) != 0) {
    LOG_DBG("CSS", "Unsupported CSS cache flags 0x%02X, removing stale cache for rebuild", flags);
    file.close();
    Storage.remove((cachePath + rulesCache).c_str());
    return false;
  }
  cachePartial_ = (flags & CSS_CACHE_FLAG_PARTIAL) != 0;

  // Read rule count
  uint16_t ruleCount = 0;
  if (file.read(&ruleCount, sizeof(ruleCount)) != sizeof(ruleCount)) {
    return false;
  }

  if (ruleCount > MAX_RULES) {
    LOG_DBG("CSS", "Invalid cache rule count (%u > %zu)", ruleCount, MAX_RULES);
    rulesBySelector_.clear();
    return false;
  }

  // Size the bucket array up front to avoid incremental rehashes while loading rules.
  rulesBySelector_.reserve(ruleCount);

  auto hasRemainingBytes = [&file](const size_t neededBytes) -> bool {
    return static_cast<size_t>(file.available()) >= neededBytes;
  };

  cacheRuleOffsets_.reserve(ruleCount);
  for (uint16_t i = 0; i < ruleCount; ++i) {
    SelectorEntry entry{};
    if (file.read(&entry, sizeof(entry)) != sizeof(entry)) {
      LOG_DBG("CSS", "Truncated CSS cache while reading selector index");
      cacheRuleOffsets_.clear();
      return false;
    }
    cacheRuleOffsets_.push_back(entry);
  }
  cacheIndexLoaded_ = true;
  cachedRuleCount_ = cacheRuleOffsets_.size();

  bool hydrateSimpleRules = false;
  size_t hydratedRuleCount = 0;
  const size_t freeHeapBeforeHydrate = ESP.getFreeHeap();
  const size_t arenaBytes = (static_cast<size_t>(ruleCount) * sizeof(CachedRule)) + CSS_RULE_ARENA_EXTRA_BYTES;
  const bool external = psramHeapAvailable();
  // The index and descendant/STL containers remain internal. Only remove the
  // arena payload from their budget, never their existing 80 KiB reserve.
  const bool admitted = external ? MemoryBudget::canAllocateInternal(0, CSS_RULE_ARENA_MIN_FREE_AFTER_ALLOC,
                                                                     MIN_LARGEST_BLOCK_FOR_RULE_GROWTH)
                                 : freeHeapBeforeHydrate >= MIN_FREE_HEAP_FOR_CSS_RULE_ARENA &&
                                       freeHeapBeforeHydrate >= arenaBytes + CSS_RULE_ARENA_MIN_FREE_AFTER_ALLOC;
  if (ruleCount > 0 && admitted) {
    if (cachedRuleArena_.init(arenaBytes)) {
      cachedRules_ = arenaNewArray<CachedRule>(cachedRuleArena_, ruleCount);
      hydrateSimpleRules = cachedRules_ != nullptr;
      if (!hydrateSimpleRules) {
        cachedRuleArena_.release();
        cachedRules_ = nullptr;
      }
    }
  }
  if (ruleCount > 0) {
    LOG_DBG("CSS", "Rule arena: bytes=%u pool=%s psramReserve=%u; %s", unsigned(arenaBytes),
            memoryPoolName(cachedRuleArena_.head ? cachedRuleArena_.head->pool : MemoryPool::None),
            unsigned(MemoryBudget::EPUB_PSRAM_RESERVE), hydrateSimpleRules ? "hydrated" : "disk index");
  }

  // Read each simple rule payload. When heap allows, hydrate into an arena-backed
  // table so resolveStyle() can stay in RAM instead of seeking the SD cache for
  // every selector lookup during page building. Selector text is only needed
  // while computing the compact lookup fingerprints, so it stays on the stack.
  char selectorBuf[MAX_SELECTOR_LENGTH];
  for (uint16_t i = 0; i < ruleCount; ++i) {
    const uint32_t recordStart = file.position();
    uint16_t selectorLen = 0;
    if (!hasRemainingBytes(sizeof(selectorLen)) ||
        file.read(&selectorLen, sizeof(selectorLen)) != sizeof(selectorLen)) {
      cacheRuleOffsets_.clear();
      return false;
    }
    if (selectorLen == 0 || selectorLen > MAX_SELECTOR_LENGTH ||
        !hasRemainingBytes(static_cast<size_t>(selectorLen) + CSS_FIXED_STYLE_BYTES)) {
      LOG_DBG("CSS", "Invalid selector length in cache: %u", selectorLen);
      cacheRuleOffsets_.clear();
      return false;
    }
    const uint32_t nextRecord = recordStart + sizeof(selectorLen) + selectorLen + CSS_FIXED_STYLE_BYTES;

    if (hydrateSimpleRules) {
      CssStyle style;
      if (file.read(selectorBuf, selectorLen) != selectorLen || !readCssStylePayload(file, style)) {
        LOG_DBG("CSS", "Truncated CSS cache while hydrating selector rule");
        cacheRuleOffsets_.clear();
        cachedRuleArena_.release();
        cachedRules_ = nullptr;
        cachedRuleTableCount_ = 0;
        return false;
      }
      const std::string_view selectorView(selectorBuf, selectorLen);
      cachedRules_[hydratedRuleCount++] = {selectorHash(selectorView), selectorSecondaryHash(selectorView), selectorLen,
                                           style};
    } else {
      if (!file.seek(nextRecord)) {
        cacheRuleOffsets_.clear();
        return false;
      }
    }
  }
  if (hydrateSimpleRules) {
    cachedRuleTableCount_ = hydratedRuleCount;
    std::sort(cachedRules_, cachedRules_ + cachedRuleTableCount_, [](const CachedRule& a, const CachedRule& b) {
      if (a.hash != b.hash) return a.hash < b.hash;
      if (a.secondaryHash != b.secondaryHash) return a.secondaryHash < b.secondaryHash;
      return a.selectorLen < b.selectorLen;
    });
    for (size_t i = 1; i < cachedRuleTableCount_; ++i) {
      const auto& prev = cachedRules_[i - 1];
      const auto& current = cachedRules_[i];
      if (prev.hash == current.hash && prev.secondaryHash == current.secondaryHash &&
          prev.selectorLen == current.selectorLen) {
        LOG_DBG("CSS", "CSS rule fingerprint collision; using disk-backed selector lookup");
        cachedRuleArena_.release();
        cachedRules_ = nullptr;
        cachedRuleTableCount_ = 0;
        break;
      }
    }
  }

  // Read descendant rules
  uint16_t descendantCount = 0;
  if (file.available() > 0) {
    if (file.read(&descendantCount, sizeof(descendantCount)) != sizeof(descendantCount)) {
      LOG_DBG("CSS", "Truncated CSS cache reading descendant count");
      rulesBySelector_.clear();
      return false;
    }
    if (descendantCount > MAX_DESCENDANT_RULES) {
      LOG_DBG("CSS", "Invalid descendant rule count (%u > %zu)", descendantCount, MAX_DESCENDANT_RULES);
      rulesBySelector_.clear();
      return false;
    }
    descendantRules_.reserve(descendantCount);
    for (uint16_t i = 0; i < descendantCount; ++i) {
      auto readStr = [&](std::string& out) -> bool {
        uint16_t len = 0;
        if (file.read(&len, sizeof(len)) != sizeof(len)) return false;
        if (len == 0 || len > MAX_SELECTOR_LENGTH || !hasRemainingBytes(len)) return false;
        out.resize(len);
        return file.read(&out[0], len) == len;
      };
      DescendantRule rule;
      if (!readStr(rule.ancestorSelector) || !readStr(rule.subjectSelector)) {
        LOG_DBG("CSS", "Truncated CSS cache reading descendant rule selectors");
        rulesBySelector_.clear();
        descendantRules_.clear();
        return false;
      }
      if (!hasRemainingBytes(CSS_FIXED_STYLE_BYTES) || !readCssStylePayload(file, rule.style)) {
        LOG_DBG("CSS", "Truncated CSS cache reading descendant rule style");
        rulesBySelector_.clear();
        descendantRules_.clear();
        return false;
      }
      descendantRules_.push_back(std::move(rule));
    }
  }

  LOG_DBG("CSS", "Loaded %u indexed rules + %u descendant rules from %s cache", static_cast<unsigned>(cachedRuleCount_),
          descendantCount, cachePartial_ ? "partial" : "complete");
  return true;
}
