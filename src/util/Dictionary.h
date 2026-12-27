#pragma once
#include <HalStorage.h>

#include <cstdint>
#include <string>
#include <vector>

// Helper for constructing dictionary file paths from a folder base path.
struct DictPaths {
  const std::string& folder;
  explicit DictPaths(const std::string& f) : folder(f) {}

  std::string idx() const { return folder + ".idx"; }
  std::string dict() const { return folder + ".dict"; }
  std::string syn() const { return folder + ".syn"; }
  std::string ifo() const { return folder + ".ifo"; }
  std::string idxOft() const { return folder + ".idx.oft"; }
  std::string idxOftCspt() const { return folder + ".idx.oft.cspt"; }
  std::string quickIdx() const { return folder + ".qidx"; }
};

// Lets another task stop a running lookup.
struct DictLookupCallbacks {
  void* ctx = nullptr;
  bool (*shouldCancel)(void* ctx) = nullptr;
};

// Metadata parsed from a StarDict .ifo file.
struct DictInfo {
  char bookname[128] = "";
  char sametypesequence[16] = "";
  uint32_t idxoffsetbits = 32;
  char lang[32] = "";  // e.g. "en-en", "el-el"
  bool valid = false;
};

// Result of an index search — file location of a definition without reading it.
struct DictLocation {
  std::string folderPath;  // dictionary base path (e.g. /dictionary/dict-en-en/dict-data)
  std::string headword;    // matched .idx spelling, including the dictionary's capitalization
  uint32_t offset = 0;     // byte offset in .dict file
  uint32_t size = 0;       // byte length in .dict file
  bool found = false;
  // The index could not be opened, sought, or read to a complete entry. This
  // is not a genuine dictionary miss and must not be presented as one.
  bool readError = false;
  // locateWithStemVariants(): found through the .syn list of word forms ("nodes" -> "node").
  bool matchedAltForm = false;
  // The headword has exactly the word's capitals (not only a case-folded match).
  bool exactCase = false;
};

struct DictDefinitionSlice {
  std::string folderPath;
  uint32_t offset = 0;
  uint32_t size = 0;
  char type = 'm';
  bool isHtml = false;
  bool found = false;
};

class Dictionary {
 public:
  static constexpr unsigned long LONG_PRESS_MS = 600;

  // Returns the active dictionary folder base path. A temporary lookup override
  // takes priority; otherwise resolves the per-book/global dictionary.bin files.
  // Returns empty string if no dictionary is configured or the file cannot be read.
  static std::string readDictPath(const char* cachePath = nullptr);

  // Returns the persisted per-book/global dictionary path without applying a
  // temporary lookup override.
  static std::string readConfiguredDictPath(const char* cachePath = nullptr);

  // Temporarily overrides dictionary resolution for the active lookup flow.
  // This is memory-only; callers must clear it when the lookup activity exits.
  static void setLookupDictPathOverride(const char* folderPath);
  static void clearLookupDictPathOverride();
  static bool hasLookupDictPathOverride();

  // VARAGH 1.3.0: a dictionary per language ("en", "de", "fa"), kept in
  // /.crosspoint/dictionary-<lang>.bin. Empty = none chosen for that language.
  static std::string readLanguageDictPath(const char* lang);
  static void saveLanguageDictPath(const char* lang, const char* folderPath);
  // The open book's language (memory only): its dictionary comes before the
  // general one when the book has no dictionary of its own. "" = none.
  static void setBookLanguage(const char* lang);

  // Writes folderPath to /.crosspoint/dictionary.bin (global setting).
  // Pass empty string to clear the global dictionary.
  static void saveGlobalDictPath(const char* folderPath);

  // Keep a dictionary chosen with "Switch Dictionary" as the default for later
  // lookups: in the book's own dictionary.bin when the book has one, otherwise
  // in the global setting.
  static void rememberSelectedDictPath(const char* folderPath, const char* cachePath);

  // Returns true when /.crosspoint/dictionary.bin exists, even if it is empty
  // because the user explicitly selected "None".
  static bool hasGlobalDictPathFile();

  // Returns true if a dictionary is configured and all required files exist.
  static bool exists(const char* cachePath = nullptr);

  // Validates the dictionary path stored in /.crosspoint/dictionary.bin against the SD card.
  // If the path is missing or the required files are gone, clears the file. Returns true if valid.
  static bool isValidDictionary();

  // Parse the .ifo file in folderPath and return metadata.
  static DictInfo readInfo(const char* folderPath);

  // Build a small sampled .qidx (and .syn.qidx) sidecar when the active dictionary has no
  // desktop-generated .cspt/.oft accelerator. Failure is recoverable: callers
  // can continue to locate(), which falls back to scanning the full list.
  static bool prepareQuickIndex(const DictLookupCallbacks& cbs = {}, const char* cachePath = nullptr);

  // Search .idx via .cspt, .oft, or .qidx when present. Returns file location without reading content.
  static DictLocation locate(const std::string& word, const DictLookupCallbacks& cbs = {},
                             const char* cachePath = nullptr);

  // Search the exact word, then the .syn list of word forms, then other spellings ("l'été" -> "été")
  // and guessed base forms (smallest change first), reusing one open index/accelerator session.
  // matchedStem is set only when one of those last two matched.
  static DictLocation locateWithStemVariants(const std::string& word, bool* matchedStem,
                                             const DictLookupCallbacks& cbs = {}, const char* cachePath = nullptr);

  // Resolve the displayable text field inside a StarDict .dict entry. Some
  // dictionaries store typed multi-field entries, so the raw .idx byte range can
  // include type bytes, null terminators, or binary resources that must not be
  // rendered as text.
  static DictDefinitionSlice resolveDefinitionSlice(const DictLocation& location, const DictInfo& info);

  // Raw text of a located entry's definition field, at most maxBytes (used to
  // save a meaning onto a flashcard). Empty when the entry cannot be read.
  static std::string readLocatedDefinition(const DictLocation& location, uint32_t maxBytes);

  static std::string cleanWord(const std::string& word);

  // Returns up to maxResults words from .idx that are close in edit distance to word.
  // Empty without a sampled index beside the .idx.
  static std::vector<std::string> findSimilar(const std::string& word, int maxResults, const char* cachePath = nullptr);
};
