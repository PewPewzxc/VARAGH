#include "WordListExport.h"

#include <Epub/BookMetadataCache.h>
#include <Epub/BookText.h>
#include <HalStorage.h>
#include <Logging.h>
#include <Utf8.h>

#include <set>
#include <string>
#include <vector>

#include "CrossPointSettings.h"
#include "Dictionary.h"
#include "DictionaryRegistry.h"
#include "LookupHistory.h"

namespace {
constexpr char CSV_PATH[] = "/lookups.csv";
constexpr char CSV_TEMP_PATH[] = "/lookups.csv.tmp";
constexpr char BOOKS_DIR[] = "/.crosspoint";
constexpr int MAX_WORDS_PER_BOOK = 500;
constexpr uint32_t MAX_MEANING_BYTES = 1200;

// A dictionary entry without its HTML, on one line.
class MeaningText final : public ChapterTextReader {
 public:
  std::string text;

 protected:
  void onText(const uint32_t codepoint, uint32_t) override {
    if (codepoint > ' ') {
      utf8AppendCodepoint(codepoint, text);
    } else {
      space();
    }
  }
  void onTag(const std::string_view name, bool, bool, std::string_view) override {
    if (isBlock(name)) space();
  }

 private:
  void space() {
    if (!text.empty() && text.back() != ' ') text += ' ';
  }
};

// others: the dictionaries a lookup would also have asked ("Try Other Dictionaries").
std::string meaningOf(const std::string& word, const std::string& cachePath,
                      const std::vector<DictionaryEntry>& others) {
  DictLocation place = Dictionary::locateWithStemVariants(word, nullptr, {}, cachePath.c_str());
  for (size_t i = 0; i < others.size() && !place.found; ++i) {
    Dictionary::setLookupDictPathOverride(others[i].basePath.c_str());
    place = Dictionary::locateWithStemVariants(word, nullptr, {}, cachePath.c_str());
    Dictionary::clearLookupDictPathOverride();
  }
  if (!place.found) return "";
  const std::string html = Dictionary::readLocatedDefinition(place, MAX_MEANING_BYTES);
  MeaningText reader;
  reader.write(reinterpret_cast<const uint8_t*>(html.data()), html.size());
  return std::move(reader.text);
}

void appendCell(std::string& row, const std::string& value) {
  if (!row.empty()) row += ',';
  row += '"';
  for (const char c : value) {
    if (c == '"') row += '"';
    row += c;
  }
  row += '"';
}

std::vector<std::string> foldersWithLookups() {
  std::vector<std::string> folders;
  auto root = Storage.open(BOOKS_DIR);
  if (!root || !root.isDirectory()) return folders;
  char name[128];
  for (auto entry = root.openNextFile(); entry; entry = root.openNextFile()) {
    entry.getName(name, sizeof(name));
    const bool folder = entry.isDirectory();
    entry.close();
    const std::string path = std::string(BOOKS_DIR) + "/" + name;
    if (folder && Storage.exists((path + "/dictionary_history.txt").c_str())) folders.push_back(path);
  }
  root.close();
  return folders;
}
}  // namespace

int WordListExport::writeCsv() {
  HalFile file;
  if (!Storage.openFileForWrite("WORDS", CSV_TEMP_PATH, file)) return -1;
  // The mark at the start makes Excel read Persian and German letters correctly.
  const std::string header = "\xEF\xBB\xBFword,meaning,book\r\n";
  bool ok = file.write(header.c_str(), header.size()) == header.size();
  int words = 0;
  DictionaryRegistry installed;
  if (SETTINGS.lookInOtherDictionaries) installed.discover();
  for (const std::string& folder : foldersWithLookups()) {
    std::string title;
    {
      BookMetadataCache book(folder);
      if (book.load()) title = book.coreMetadata.title;
    }
    std::set<std::string> written;
    for (const auto& entry : LookupHistory::load(folder, MAX_WORDS_PER_BOOK)) {
      if (!ok) break;
      if (entry.status == LookupHistory::Status::NotFound || !written.insert(entry.word).second) continue;
      std::string row;
      appendCell(row, entry.word);
      appendCell(row, meaningOf(entry.word, folder, installed.getEntries()));
      appendCell(row, title);
      row += "\r\n";
      ok = file.write(row.c_str(), row.size()) == row.size();
      ++words;
    }
  }
  file.flush();
  file.close();
  if (ok && Storage.exists(CSV_PATH)) ok = Storage.remove(CSV_PATH);
  if (!ok || !Storage.rename(CSV_TEMP_PATH, CSV_PATH)) {
    LOG_ERR("WORDS", "Could not write %s", CSV_PATH);
    return -1;
  }
  return words;
}
