#pragma once
#include <Print.h>
#include <expat.h>

#include <cstddef>
#include <string>

// Catalogs send pages of up to about 60 entries (calibre-web). What does not fit is left out.
#ifdef BOARD_HAS_PSRAM
constexpr size_t MAX_OPDS_FEED_ENTRIES = 200;
#else
constexpr size_t MAX_OPDS_FEED_ENTRIES = 64;
#endif

/**
 * Type of OPDS entry.
 */
enum class OpdsEntryType {
  NAVIGATION,  // Link to another catalog
  BOOK         // Downloadable book
};

enum class OpdsParserError { NONE, NO_ENTRY_BUFFER, INVALID_INPUT, PARSER_MEMORY, BUFFER_MEMORY, XML_PARSE };

/**
 * Represents an entry from an OPDS feed (either a navigation link or a book).
 */
struct OpdsEntry {
  OpdsEntryType type = OpdsEntryType::NAVIGATION;
  std::string title;
  std::string author;  // Only for books
  std::string href;    // Navigation URL or epub download URL
};

/**
 * Parser for OPDS (Open Publication Distribution System) Atom feeds.
 * Uses the Expat XML parser to parse OPDS catalog entries.
 *
 * Usage:
 *   OpdsEntry entries[MAX_OPDS_FEED_ENTRIES];
 *   OpdsParser parser(entries);
 *   if (parser.parse(xmlData, xmlLength)) {
 *     for (size_t i = 0; i < parser.getEntryCount(); ++i) {
 *       if (entry.type == OpdsEntryType::BOOK) {
 *         // Downloadable book
 *       } else {
 *         // Navigation link to another catalog
 *       }
 *     }
 *   }
 */
class OpdsParser final : public Print {
 public:
  OpdsParser(OpdsEntry* entries, size_t entryCapacity);
  template <size_t N>
  explicit OpdsParser(OpdsEntry (&entries)[N]) : OpdsParser(entries, N) {}
  ~OpdsParser();

  // Disable copy
  const std::string& getSearchTemplate() const { return searchTemplate; }
  const std::string& getNextPageUrl() const { return nextPageUrl; }
  const std::string& getPrevPageUrl() const { return prevPageUrl; }
  OpdsParser(const OpdsParser&) = delete;
  OpdsParser& operator=(const OpdsParser&) = delete;

  size_t write(uint8_t) override;
  size_t write(const uint8_t*, size_t) override;

  void flush() override;
  bool parse(const uint8_t* xmlData, size_t length);
  bool parse(const char* xmlData, size_t length) { return parse(reinterpret_cast<const uint8_t*>(xmlData), length); }

  bool error() const;
  OpdsParserError getErrorReason() const { return errorReason; }

  operator bool() const { return !error(); }

  size_t getEntryCount() const { return entryCount; }
  const OpdsEntry* getEntry(size_t index) const {
    if (!entries || index >= entryCount) return nullptr;
    return &entries[index];
  }
  bool wasTruncated() const { return truncated; }

  /**
   * Clear all parsed entries.
   */
  void clear();

 private:
  // Expat callbacks
  static void XMLCALL startElement(void* userData, const XML_Char* name, const XML_Char** atts);
  static void XMLCALL endElement(void* userData, const XML_Char* name);
  static void XMLCALL characterData(void* userData, const XML_Char* s, int len);
  bool resetXmlParser();

  std::string searchTemplate;
  std::string nextPageUrl;
  std::string prevPageUrl;
  // Helper to find attribute value
  static const char* findAttribute(const XML_Char** atts, const char* name);
  static void assignBounded(std::string& target, const char* value, size_t maxLen);
  static void appendBounded(std::string& target, const char* value, size_t len, size_t maxLen);

  XML_Parser parser = nullptr;
  OpdsEntry* entries = nullptr;
  size_t entryCapacity = 0;
  size_t entryCount = 0;
  OpdsEntry currentEntry;
  std::string currentText;

  // Parser state
  bool inEntry = false;
  bool inTitle = false;
  bool inAuthor = false;
  bool inAuthorName = false;

  bool errorOccured = false;
  OpdsParserError errorReason = OpdsParserError::NONE;
  bool truncated = false;
};
