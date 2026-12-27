#include "Dictionary.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>
#include <Utf8.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <memory>
#include <string_view>
#include <utility>

#include "GermanStemmer.h"
#include "OnlineDictionaryText.h"
#include "WordForms.h"

namespace {
constexpr char DICT_BIN[] = "dictionary.bin";
std::string lookupDictPathOverride;
bool lookupDictPathOverrideActive = false;
char bookLanguage[3] = "";

// "en-US" -> "en"; only the reading languages the settings offer.
bool languageCode(const char* lang, char out[3]) {
  onlinedict::Lang known;
  if (!onlinedict::langFromCode(lang, known)) return false;
  memcpy(out, onlinedict::code(known), 3);
  return true;
}

std::string readSmallFile(const char* path) {
  HalFile f;
  if (!Storage.openFileForRead("DICT", path, f)) return "";
  // These files hold one path; a damaged directory entry must not ask for gigabytes.
  std::string result(std::min<size_t>(f.fileSize(), 1024), '\0');
  const int n = f.read(result.data(), result.size());
  result.resize(n > 0 ? static_cast<size_t>(n) : 0);
  return result;
}

bool writeSmallFile(const char* path, const char* text) {
  HalFile f;
  if (!Storage.openFileForWrite("DICT", path, f)) {
    LOG_ERR("DICT", "Could not write %s", path);
    return false;
  }
  const size_t length = text ? strlen(text) : 0;
  return length == 0 || f.write(text, length) == length;
}

constexpr char GLOBAL_DICT_DIR[] = "/.crosspoint";
constexpr char GLOBAL_DICT_FILE[] = "/.crosspoint/dictionary.bin";

bool isTextDefinitionType(char type) {
  switch (type) {
    case 'm':  // plain meaning
    case 'l':  // locale-specific plain text
    case 'g':  // Pango markup
    case 't':  // English phonetic text
    case 'x':  // XDXF XML
    case 'y':  // Chinese phonetic text
    case 'k':  // KingSoft PowerWord text
    case 'w':  // MediaWiki text
    case 'h':  // HTML
    case 'n':  // WordNet text
      return true;
    default:
      return false;
  }
}

bool isHtmlDefinitionType(char type) { return type == 'h' || type == 'g' || type == 'x'; }

uint8_t idxEntrySuffixBytes(const DictInfo& info) { return info.idxoffsetbits == 64 ? 12 : 8; }

uint32_t readBigEndian32(const uint8_t* data) {
  return (static_cast<uint32_t>(data[0]) << 24) | (static_cast<uint32_t>(data[1]) << 16) |
         (static_cast<uint32_t>(data[2]) << 8) | static_cast<uint32_t>(data[3]);
}

uint32_t readTextFieldSize(HalFile& file, uint32_t offset, uint32_t maxSize) {
  if (!file.seekSet(offset)) return 0;
  char chunk[128];
  uint32_t size = 0;
  while (size < maxSize) {
    const int n = file.read(chunk, std::min<uint32_t>(sizeof(chunk), maxSize - size));
    if (n <= 0) break;
    if (const void* end = memchr(chunk, 0, static_cast<size_t>(n))) {
      return size + static_cast<uint32_t>(static_cast<const char*>(end) - chunk);
    }
    size += static_cast<uint32_t>(n);
  }
  return size;
}

bool skipResourceField(HalFile& file, uint32_t* pos, uint32_t end) {
  uint8_t sizeBuf[4];
  if (end - *pos < 4 || !file.seekSet(*pos) || file.read(sizeBuf, 4) != 4) return false;
  const uint32_t size = readBigEndian32(sizeBuf);
  if (size > end - *pos - 4) return false;
  *pos += 4 + size;
  return true;
}
// ---------------------------------------------------------------------------
// Word lists
// ---------------------------------------------------------------------------

// StarDict lists are sorted without regard to ASCII case.
int compareFolded(const char* a, const char* b, size_t length = SIZE_MAX) {
  for (; length > 0; ++a, ++b, --length) {
    const int diff = std::tolower(static_cast<unsigned char>(*a)) - std::tolower(static_cast<unsigned char>(*b));
    if (diff != 0 || *a == '\0') return diff;
  }
  return 0;
}

// One sorted StarDict list (.idx: headword + offset + size, .syn: word form + entry number) and the
// samples beside it, which say where every n-th entry starts. Samples come from, best first:
//   .oft.cspt  every 16th entry with its first letters (made on a computer)
//   .oft       every 32nd entry; entry 0 is left out and the file size closes the list (computer)
//   .qidx      every 256th entry (made by the reader when there is nothing better)
// About 1.4 KB, so it lives on the heap for the time of one lookup.
class WordList {
 public:
  // The entry read last.
  char word[256] = "";
  uint8_t suffix[12] = {};

  bool open(const std::string& path, const uint8_t suffixBytes) {
    path_ = path;
    suffixBytes_ = suffixBytes;
    if (!Storage.openFileForRead("DICT", path, file_)) return false;
    size_ = static_cast<uint32_t>(file_.fileSize());
    // The prepared files are only ever made for 32-bit offsets.
    sampleKind_ = suffixBytes == 12 ? QUICK : CSPT;
    openSamples();
    return true;
  }

  uint32_t size() const { return size_; }
  uint32_t position() const { return position_; }
  bool atEnd() const { return position_ >= size_; }
  void seek(const uint32_t position) { position_ = position; }

  // Reads the entry at position(). False on a card error or an entry cut off by the end of the file.
  bool next() {
    size_t length = 0;
    for (bool ended = false; !ended;) {
      if (!fill()) return false;
      const char* from = window_ + (position_ - windowStart_);
      const size_t available = windowStart_ + windowLength_ - position_;
      const void* end = memchr(from, 0, available);
      const size_t part = end ? static_cast<const char*>(end) - from : available;
      const size_t kept = std::min(part, sizeof(word) - 1 - length);
      memcpy(word + length, from, kept);
      length += kept;
      ended = end != nullptr;
      position_ += static_cast<uint32_t>(part) + (ended ? 1 : 0);
    }
    word[length] = '\0';
    for (uint8_t i = 0; i < suffixBytes_; ++i) {
      if (!fill()) return false;
      suffix[i] = static_cast<uint8_t>(window_[position_++ - windowStart_]);
    }
    return true;
  }

  bool hasSamples() const { return sampleCount_ > 0; }
  uint32_t sampleCount() const { return sampleCount_; }
  uint32_t stride() const { return stride_; }

  bool sampleStart(const uint32_t sample, uint32_t* offset) {
    if (sampleKind_ == OFT && sample == 0) {
      *offset = 0;
      return true;
    }
    const uint32_t index = sampleKind_ == OFT ? sample - 1 : sample;
    return samples_.seekSet(samplesStart_ + index * (prefixBytes_ + 4) + prefixBytes_) &&
           samples_.read(offset, 4) == 4 && *offset < size_;
  }

  // The last sample that sorts before `target`, so a scan from there meets every spelling of it.
  bool lastSampleBefore(const char* target, uint32_t* sample) {
    uint32_t low = 0;
    uint32_t high = sampleCount_ - 1;
    while (low < high) {
      const uint32_t middle = low + (high - low + 1) / 2;
      int order = 0;
      if (!compareSample(middle, target, &order)) return false;
      if (order < 0) {
        low = middle;
      } else {
        high = middle - 1;
      }
    }
    *sample = low;
    return true;
  }

  // Puts position() where a scan for `target` starts. *end: the scan reads at least up to there, so a
  // list that is not perfectly sorted still answers.
  void seekNear(const char* target, uint32_t* end) {
    while (hasSamples()) {
      uint32_t sample = 0;
      uint32_t start = 0;
      *end = size_;
      if (lastSampleBefore(target, &sample) && sampleStart(sample, &start) &&
          (sample + 1 == sampleCount_ || sampleStart(sample + 1, end))) {
        seek(start);
        return;
      }
      LOG_ERR("DICT", "Damaged index beside %s", path_.c_str());
      ++sampleKind_;
      openSamples();
    }
    seek(0);
    *end = 0;
  }

  bool seekOrdinal(const uint32_t ordinal, const DictLookupCallbacks& cbs) {
    uint32_t skip = ordinal;
    uint32_t start = 0;
    if (hasSamples()) {
      const uint32_t sample = std::min(ordinal / stride_, sampleCount_ - 1);
      if (sampleStart(sample, &start)) {
        skip = ordinal - sample * stride_;
      } else {
        start = 0;
      }
    }
    seek(start);
    for (; skip > 0; --skip) {
      if (atEnd() || !next() || (cbs.shouldCancel && cbs.shouldCancel(cbs.ctx))) return false;
    }
    return !atEnd();
  }

  bool buildSamples(const DictLookupCallbacks& cbs) {
    const std::string temporaryPath = path_ + ".qidx.tmp";
    const std::string finalPath = quickPath();
    HalFile out;
    if (!Storage.openFileForWrite("DICT", temporaryPath, out)) return false;
    uint32_t header[5] = {};
    bool ok = out.write(header, sizeof(header)) == sizeof(header);
    uint32_t entries = 0;
    uint32_t samples = 0;
    for (seek(0); ok && !atEnd(); ++entries) {
      if (entries % QUICK_STRIDE == 0) {
        if (cbs.shouldCancel && cbs.shouldCancel(cbs.ctx)) {
          ok = false;
          break;
        }
        const uint32_t offset = position_;
        ok = out.write(&offset, sizeof(offset)) == sizeof(offset);
        ++samples;
      }
      // The cut-off last entry of a half-copied file is left out; the rest stays usable.
      if (ok && !next()) ok = atEnd();
    }
    if (ok) {
      const uint32_t finished[5] = {QUICK_MAGIC, QUICK_VERSION, QUICK_STRIDE, samples, size_};
      ok = samples > 0 && out.seekSet(0) && out.write(finished, sizeof(finished)) == sizeof(finished);
    }
    out.close();
    if (ok) {
      if (Storage.exists(finalPath.c_str())) Storage.remove(finalPath.c_str());
      ok = Storage.rename(temporaryPath.c_str(), finalPath.c_str());
    }
    if (!ok) Storage.remove(temporaryPath.c_str());
    LOG_INF("DICT", "Quick index of %lu entries: %s", static_cast<unsigned long>(entries), ok ? "ready" : "failed");
    return ok;
  }

 private:
  enum : uint8_t { CSPT, OFT, QUICK, NONE };
  static constexpr uint32_t OFT_HEADER_BYTES = 38;
  static constexpr uint32_t CSPT_HEADER_BYTES = 12;
  static constexpr uint32_t QUICK_MAGIC = 0x58444951U;  // QIDX, little-endian
  static constexpr uint32_t QUICK_VERSION = 1;
  static constexpr uint32_t QUICK_STRIDE = 256;
  static constexpr uint32_t SECTOR = 512;

  // <name>.qidx for the headwords (the name used since 1.0.0), <name>.syn.qidx for the word forms.
  std::string quickPath() const {
    return (path_.ends_with(".idx") ? path_.substr(0, path_.size() - 4) : path_) + ".qidx";
  }

  // The best samples from sampleKind_ on; sampleCount_ stays 0 when there are none.
  void openSamples() {
    for (sampleCount_ = 0; sampleKind_ < NONE; ++sampleKind_) {
      samples_ = HalFile();
      const std::string path = sampleKind_ == CSPT ? path_ + ".oft.cspt" : sampleKind_ == OFT ? path_ + ".oft" : quickPath();
      if (!Storage.openFileForRead("DICT", path, samples_)) continue;
      const uint32_t fileSize = static_cast<uint32_t>(samples_.fileSize());
      uint32_t count = 0;
      prefixBytes_ = 0;
      if (sampleKind_ == OFT) {
        samplesStart_ = OFT_HEADER_BYTES;
        stride_ = 32;
        // The closing file size is not a sample, the unwritten entry 0 is.
        count = fileSize > OFT_HEADER_BYTES ? (fileSize - OFT_HEADER_BYTES) / 4 : 0;
        uint32_t closing = 0;
        if (count == 0 || !samples_.seekSet(fileSize - 4) || samples_.read(&closing, 4) != 4) continue;
        if (closing < size_) ++count;  // written by a tool that leaves the file size out
      } else if (sampleKind_ == CSPT) {
        uint8_t header[CSPT_HEADER_BYTES];
        if (samples_.read(header, sizeof(header)) != sizeof(header)) continue;
        if (memcmp(header, "CSPT\x01", 5) != 0 || header[5] == 0 || header[5] > MAX_PREFIX) continue;
        uint16_t stride = 0;
        memcpy(&stride, header + 6, sizeof(stride));
        memcpy(&count, header + 8, sizeof(count));
        samplesStart_ = CSPT_HEADER_BYTES;
        prefixBytes_ = header[5];
        stride_ = stride;
      } else {
        uint32_t header[5];
        if (samples_.read(header, sizeof(header)) != sizeof(header)) continue;
        if (header[0] != QUICK_MAGIC || header[1] != QUICK_VERSION || header[4] != size_) continue;
        samplesStart_ = sizeof(header);
        stride_ = header[2];
        count = header[3];
      }
      if (stride_ == 0 || samplesStart_ + static_cast<uint64_t>(sampleKind_ == OFT ? count - 1 : count) *
                                              (prefixBytes_ + 4) > fileSize) {
        continue;
      }
      uint32_t last = 0;
      if (count == 0 || !sampleStart(count - 1, &last)) continue;
      // Made for another (shorter) list: the words after its last sample would never be found.
      if (sampleKind_ != QUICK && size_ - last > stride_ * (sizeof(word) + sizeof(suffix))) continue;
      sampleCount_ = count;
      return;
    }
    samples_ = HalFile();
  }

  bool compareSample(const uint32_t sample, const char* target, int* order) {
    uint32_t start = 0;
    if (prefixBytes_ > 0) {
      char prefix[MAX_PREFIX];
      if (!samples_.seekSet(samplesStart_ + sample * (prefixBytes_ + 4)) ||
          samples_.read(prefix, prefixBytes_) != prefixBytes_) {
        return false;
      }
      *order = compareFolded(prefix, target, prefixBytes_);
      // Long words share their first letters ("Arbeitsunfähig..."): only the list itself tells them apart.
      if (*order != 0 || prefix[prefixBytes_ - 1] == '\0') return true;
    }
    if (!sampleStart(sample, &start)) return false;
    seek(start);
    if (!next()) return false;
    *order = compareFolded(word, target);
    return true;
  }

  // Makes the window hold position().
  bool fill() {
    if (position_ >= windowStart_ && position_ - windowStart_ < windowLength_) return true;
    if (atEnd()) return false;
    windowStart_ = position_ - position_ % SECTOR;
    windowLength_ = 0;
    if (!file_.seekSet(windowStart_)) return false;
    const int read = file_.read(window_, std::min<uint32_t>(sizeof(window_), size_ - windowStart_));
    if (read > 0) windowLength_ = static_cast<uint32_t>(read);
    return position_ - windowStart_ < windowLength_;
  }

  static constexpr uint8_t MAX_PREFIX = 128;

  std::string path_;
  HalFile file_;
  HalFile samples_;
  uint32_t size_ = 0;
  uint32_t position_ = 0;
  uint32_t samplesStart_ = 0;
  uint32_t sampleCount_ = 0;
  uint32_t stride_ = 0;
  uint8_t prefixBytes_ = 0;
  uint8_t suffixBytes_ = 8;
  uint8_t sampleKind_ = NONE;
  uint32_t windowStart_ = 0;
  uint32_t windowLength_ = 0;
  char window_[2 * SECTOR];
};

// One dictionary opened for the probes of one lookup.
struct LookupSession {
  std::string folderPath;
  WordList idx;
  std::unique_ptr<WordList> syn;  // empty when the dictionary has no list of word forms
  uint8_t suffixBytes = 8;
  // Headwords are German, so stem with German rules instead of English ones.
  bool germanSource = false;
};

// Null: no dictionary chosen (*readError false), or its index cannot be opened (*readError true).
std::unique_ptr<LookupSession> openLookupSession(const char* cachePath, const bool wordForms, bool* readError) {
  const std::string folderPath = Dictionary::readDictPath(cachePath);
  *readError = !folderPath.empty();
  if (folderPath.empty()) return nullptr;

  auto session = makeUniqueNoThrow<LookupSession>();
  if (!session) {
    LOG_ERR("DICT", "OOM: lookup session");
    return nullptr;
  }
  session->folderPath = folderPath;
  const DictInfo info = Dictionary::readInfo(folderPath.c_str());
  session->suffixBytes = idxEntrySuffixBytes(info);
  session->germanSource = GermanStemmer::isGermanSource(info.lang, info.bookname, folderPath.c_str());
  const DictPaths paths(session->folderPath);
  if (!session->idx.open(paths.idx(), session->suffixBytes)) {
    LOG_ERR("DICT", "Failed to open index %s", paths.idx().c_str());
    return nullptr;
  }
  if (wordForms && Storage.exists(paths.syn().c_str())) {
    session->syn = makeUniqueNoThrow<WordList>();
    if (session->syn && !session->syn->open(paths.syn(), 4)) session->syn.reset();
  }
  *readError = false;
  return session;
}

// Finds `word`; an entry with the same capitals wins over one that only differs in them.
struct ListMatch {
  std::string word;
  uint8_t suffix[12] = {};
  bool found = false;
  bool exactCase = false;
  bool readError = false;
};

ListMatch findInList(WordList& list, const std::string& word, const DictLookupCallbacks& cbs) {
  ListMatch match;
  uint32_t end = 0;
  list.seekNear(word.c_str(), &end);
  while (!list.atEnd()) {
    if (cbs.shouldCancel && cbs.shouldCancel(cbs.ctx)) break;
    if (!list.next()) {
      LOG_ERR("DICT", "Damaged or unreadable word list");
      match.readError = !match.found;
      break;
    }
    const int order = compareFolded(list.word, word.c_str());
    if (order > 0 && list.position() >= end) break;
    if (order != 0) continue;
    const bool exactCase = word == list.word;
    if (match.found && !exactCase) continue;
    match.word = list.word;
    memcpy(match.suffix, list.suffix, sizeof(match.suffix));
    match.found = true;
    match.exactCase = exactCase;
    if (exactCase) break;
  }
  return match;
}

DictLocation entryLocation(const LookupSession& session, const char* headword, const uint8_t* suffix) {
  DictLocation result;
  const bool wide = session.suffixBytes == 12;
  if (wide && readBigEndian32(suffix) != 0) {
    LOG_ERR("DICT", "64-bit dictionary offset exceeds supported range");
    return result;
  }
  result.headword = headword;
  result.offset = readBigEndian32(suffix + (wide ? 4 : 0));
  result.size = readBigEndian32(suffix + (wide ? 8 : 4));
  result.found = true;
  return result;
}

DictLocation locateHeadword(LookupSession& session, const std::string& word, const DictLookupCallbacks& cbs) {
  const ListMatch match = findInList(session.idx, word, cbs);
  DictLocation result;
  if (match.found) result = entryLocation(session, match.word.c_str(), match.suffix);
  result.exactCase = match.exactCase;
  result.readError = match.readError;
  return result;
}

// The word itself, or the entry the dictionary's own list of word forms names for it: "nodes" is
// "node" and "ging" is "gehen". That list also wins over a headword with other capitals: "cats" is
// "cat", not the abbreviation "CATS", and "kamen" is "kommen", not the town "Kamen".
DictLocation locateWordOrForm(LookupSession& session, const std::string& word, const DictLookupCallbacks& cbs) {
  DictLocation result = locateHeadword(session, word, cbs);
  if ((result.found && result.exactCase) || result.readError || !session.syn) return result;
  const ListMatch form = findInList(*session.syn, word, cbs);
  if (!form.found || !session.idx.seekOrdinal(readBigEndian32(form.suffix), cbs) || !session.idx.next()) return result;
  if (word == session.idx.word) return result;
  DictLocation named = entryLocation(session, session.idx.word, session.idx.suffix);
  if (!named.found) return result;
  named.matchedAltForm = true;
  return named;
}

// Other ways the same word is written, tried before any guess about its base form.
std::vector<std::string> spellings(const std::string& word, const bool germanSource) {
  std::vector<std::string> out;
  const auto add = [&](std::string text) {
    if (!text.empty() && text != word && std::find(out.begin(), out.end(), text) == out.end()) {
      out.push_back(std::move(text));
    }
  };
  // "don’t" -> "don't": headwords use the ASCII apostrophe.
  std::string plain = word;
  for (const char* mark : {"\xE2\x80\x99", "\xE2\x80\x98", "\xCA\xBC"}) {
    for (size_t at = 0; (at = plain.find(mark, at)) != std::string::npos;) plain.replace(at, strlen(mark), 1, '\'');
  }
  add(plain);
  const bool ascii = std::none_of(word.begin(), word.end(), [](const unsigned char c) { return c >= 0x80; });
  // The lists fold A-Z only: "École" or "Привет" at the start of a sentence needs its lowercase form.
  // The German stemmer has its own rule for this.
  if (!ascii && !germanSource) add(utf8ToLower(plain));

  const size_t apostrophe = plain.find('\'');
  if (apostrophe != std::string::npos) {
    // "dog's" -> "dog"
    if (plain.ends_with("'s") || plain.ends_with("'")) add(plain.substr(0, plain.rfind('\'')));
    // French and Italian join a short word to the next one: "l'été" -> "été", "qu'il" -> "il".
    const std::string joined = utf8ToLower(plain.substr(0, apostrophe));
    for (const char* elided : {"l", "d", "j", "m", "n", "s", "t", "c", "qu", "jusqu", "lorsqu", "puisqu", "quoiqu",
                               "un", "all", "dell", "nell", "sull", "dall", "dev"}) {
      if (joined != elided) continue;
      add(plain.substr(apostrophe + 1));
      if (!ascii && !germanSource) add(utf8ToLower(plain.substr(apostrophe + 1)));
    }
  }
  // "Geschwin-digkeit": a word split across lines with a hyphen typed into the book text.
  std::string joined = plain;
  joined.erase(std::remove(joined.begin(), joined.end(), '-'), joined.end());
  add(std::move(joined));
  if (germanSource) {
    // Books from before 1996: "mußte" -> "musste".
    std::string reformed = plain;
    for (size_t at = 0; (at = reformed.find("ß", at)) != std::string::npos;) reformed.replace(at, strlen("ß"), "ss");
    add(std::move(reformed));
  }
  if (WordForms::isArabicScript(word)) {
    for (std::string& spelling : WordForms::persianSpellings(word)) add(std::move(spelling));
  }
  return out;
}

std::vector<std::string> baseForms(const std::string& word, const bool germanSource) {
  if (germanSource) return GermanStemmer::variants(word);
  if (WordForms::isArabicScript(word)) return WordForms::persian(word);
  return WordForms::english(word);
}

}  // namespace

// ---------------------------------------------------------------------------
// Path management
// ---------------------------------------------------------------------------

std::string Dictionary::readDictPath(const char* cachePath) {
  if (lookupDictPathOverrideActive) return lookupDictPathOverride;
  return readConfiguredDictPath(cachePath);
}

std::string Dictionary::readConfiguredDictPath(const char* cachePath) {
  // The book's own choice (an empty file means "Use Global"), then the dictionary of the book's language.
  // A dictionary that is no longer on the card gives way to the next choice.
  const auto usable = [](const std::string& path) {
    return !path.empty() && Storage.exists(DictPaths(path).idx().c_str());
  };
  if (cachePath && cachePath[0] != '\0') {
    std::string own = readSmallFile((std::string(cachePath) + "/" + DICT_BIN).c_str());
    if (usable(own)) return own;
  }
  if (bookLanguage[0] != '\0') {
    std::string byLanguage = readLanguageDictPath(bookLanguage);
    if (usable(byLanguage)) return byLanguage;
  }
  return readSmallFile(GLOBAL_DICT_FILE);
}

std::string Dictionary::readLanguageDictPath(const char* lang) {
  char code[3];
  if (!languageCode(lang, code)) return "";
  char binPath[128];
  snprintf(binPath, sizeof(binPath), "%s/dictionary-%s.bin", GLOBAL_DICT_DIR, code);
  return readSmallFile(binPath);
}

void Dictionary::saveLanguageDictPath(const char* lang, const char* folderPath) {
  char code[3];
  if (!languageCode(lang, code)) return;
  char binPath[128];
  snprintf(binPath, sizeof(binPath), "%s/dictionary-%s.bin", GLOBAL_DICT_DIR, code);
  if (!folderPath || folderPath[0] == '\0') {
    if (Storage.exists(binPath)) Storage.remove(binPath);
    return;
  }
  writeSmallFile(binPath, folderPath);
}

void Dictionary::setBookLanguage(const char* lang) {
  if (!languageCode(lang, bookLanguage)) bookLanguage[0] = '\0';
}

void Dictionary::setLookupDictPathOverride(const char* folderPath) {
  lookupDictPathOverride = folderPath ? folderPath : "";
  lookupDictPathOverrideActive = true;
}

void Dictionary::clearLookupDictPathOverride() {
  lookupDictPathOverrideActive = false;
  std::string().swap(lookupDictPathOverride);
}

bool Dictionary::hasLookupDictPathOverride() { return lookupDictPathOverrideActive; }

void Dictionary::saveGlobalDictPath(const char* folderPath) { writeSmallFile(GLOBAL_DICT_FILE, folderPath); }

bool Dictionary::hasGlobalDictPathFile() { return Storage.exists(GLOBAL_DICT_FILE); }

void Dictionary::rememberSelectedDictPath(const char* folderPath, const char* cachePath) {
  if (!folderPath || folderPath[0] == '\0') return;
  if (cachePath && cachePath[0] != '\0') {
    const std::string own = std::string(cachePath) + "/" + DICT_BIN;
    if (!readSmallFile(own.c_str()).empty()) {  // empty file means "Use Global"
      writeSmallFile(own.c_str(), folderPath);
      return;
    }
  }
  saveGlobalDictPath(folderPath);
}

// ---------------------------------------------------------------------------
// Validity checks
// ---------------------------------------------------------------------------

bool Dictionary::exists(const char* cachePath) {
  std::string folderPath = readDictPath(cachePath);
  if (folderPath.empty()) return false;
  DictPaths dp(folderPath);
  if (!Storage.exists(dp.idx().c_str())) return false;
  return Storage.exists(dp.dict().c_str());
}

bool Dictionary::isValidDictionary() {
  // The global choice itself, not the one that applies to the open book.
  const std::string folderPath = readSmallFile(GLOBAL_DICT_FILE);
  if (folderPath.empty()) return false;
  const DictPaths dp(folderPath);
  if (Storage.exists(dp.idx().c_str()) && Storage.exists(dp.dict().c_str())) return true;
  LOG_DBG("DICT", "Stored dictionary path no longer valid, resetting");
  saveGlobalDictPath("");
  return false;
}

// ---------------------------------------------------------------------------
// .ifo parsing
// ---------------------------------------------------------------------------

DictInfo Dictionary::readInfo(const char* folderPath) {
  DictInfo info;
  if (folderPath == nullptr || folderPath[0] == '\0') return info;

  HalFile file;
  if (!Storage.openFileForRead("DICT", (std::string(folderPath) + ".ifo").c_str(), file)) return info;

  // Validate header line byte by byte — no line buffer needed.
  static constexpr const char HEADER[] = "StarDict's dict ifo file";
  for (size_t i = 0; i < sizeof(HEADER) - 1; i++) {
    int b = file.read();
    if (b < 0 || static_cast<char>(b) != HEADER[i]) {
      LOG_ERR("DICT", "Invalid .ifo header in %s", folderPath);
      file.close();
      return info;
    }
  }
  // Skip remainder of header line.
  {
    int b;
    while ((b = file.read()) >= 0 && b != '\n') {
    }
  }

  // Serial key=value parse. State fits in ~50 bytes vs the old 512-byte slurp buffer.
  char keyBuf[24];  // longest key: "sametypesequence" = 16 chars
  int keyLen = 0;
  bool readingVal = false;
  char* valDst = nullptr;
  size_t valCap = 0;
  size_t valWritten = 0;
  bool isNumField = false;
  uint32_t numAccum = 0;

  while (file.available()) {
    int b = file.read();
    if (b < 0) break;
    const char c = static_cast<char>(b);

    if (c == '\r') continue;

    if (!readingVal) {
      if (c == '\n') {
        keyLen = 0;
      } else if (c == '=') {
        keyBuf[keyLen] = '\0';
        keyLen = 0;
        valDst = nullptr;
        valCap = 0;
        valWritten = 0;
        isNumField = false;
        numAccum = 0;
        if (strcmp(keyBuf, "bookname") == 0) {
          valDst = info.bookname;
          valCap = sizeof(info.bookname) - 1;
        } else if (strcmp(keyBuf, "sametypesequence") == 0) {
          valDst = info.sametypesequence;
          valCap = sizeof(info.sametypesequence) - 1;
        } else if (strcmp(keyBuf, "lang") == 0) {
          valDst = info.lang;
          valCap = sizeof(info.lang) - 1;
        } else if (strcmp(keyBuf, "idxoffsetbits") == 0) {
          isNumField = true;
        }
        readingVal = true;
      } else if (keyLen < static_cast<int>(sizeof(keyBuf) - 1)) {
        keyBuf[keyLen++] = c;
      }
    } else {
      if (c == '\n') {
        if (valDst) valDst[valWritten] = '\0';
        if (isNumField) info.idxoffsetbits = numAccum;
        readingVal = false;
        keyLen = 0;
      } else if (isNumField) {
        if (c >= '0' && c <= '9') numAccum = numAccum * 10 + static_cast<uint32_t>(c - '0');
      } else if (valDst && valWritten < valCap) {
        valDst[valWritten++] = c;
      }
    }
  }

  // The last line of a hand-made file often has no line end.
  if (readingVal && isNumField) info.idxoffsetbits = numAccum;
  if (info.idxoffsetbits != 64) info.idxoffsetbits = 32;

  info.valid = true;
  return info;
}

// ---------------------------------------------------------------------------
// Word cleaning
// ---------------------------------------------------------------------------

std::string Dictionary::cleanWord(const std::string& word) { return utf8CleanLookupWord(word); }

// ---------------------------------------------------------------------------
// Reading helpers
// ---------------------------------------------------------------------------

std::string Dictionary::readLocatedDefinition(const DictLocation& location, const uint32_t maxBytes) {
  if (!location.found || location.folderPath.empty()) return "";
  const DictInfo info = readInfo(location.folderPath.c_str());
  const DictDefinitionSlice slice = resolveDefinitionSlice(location, info);
  if (!slice.found) return "";
  HalFile dict;
  if (!Storage.openFileForRead("DICT", DictPaths(slice.folderPath).dict().c_str(), dict)) return "";
  const uint32_t size = std::min(slice.size, maxBytes);
  std::string def(size, '\0');
  const int bytesRead = dict.seekSet(slice.offset) ? dict.read(def.data(), size) : 0;
  def.resize(bytesRead > 0 ? static_cast<size_t>(bytesRead) : 0);
  return def;
}

DictDefinitionSlice Dictionary::resolveDefinitionSlice(const DictLocation& location, const DictInfo& info) {
  DictDefinitionSlice slice;
  slice.folderPath = location.folderPath;
  if (!location.found || location.folderPath.empty() || location.size == 0) return slice;

  HalFile dict;
  if (!Storage.openFileForRead("DICT", DictPaths(location.folderPath).dict().c_str(), dict)) return slice;
  // A half-copied .dict ends before the entry does.
  const uint32_t dictSize = static_cast<uint32_t>(dict.fileSize());
  if (location.offset >= dictSize) return slice;
  const uint32_t entryEnd = location.offset + std::min(location.size, dictSize - location.offset);

  auto setSlice = [&](uint32_t offset, uint32_t size, char type) {
    slice.offset = offset;
    slice.size = size;
    slice.type = type;
    slice.isHtml = isHtmlDefinitionType(type);
    slice.found = true;
  };

  if (info.valid && info.sametypesequence[0] != '\0') {
    uint32_t pos = location.offset;
    for (size_t i = 0; info.sametypesequence[i] != '\0' && pos < entryEnd; i++) {
      const char type = info.sametypesequence[i];
      if (isTextDefinitionType(type)) {
        uint32_t size = readTextFieldSize(dict, pos, entryEnd - pos);
        if (size == 0 && pos < entryEnd) size = entryEnd - pos;
        setSlice(pos, size, type);
        return slice;
      }
      if ((type == 'W' || type == 'P') && skipResourceField(dict, &pos, entryEnd)) continue;
      break;
    }
  } else if (info.valid) {
    uint32_t pos = location.offset;
    while (pos < entryEnd) {
      dict.seekSet(pos);
      const int typeRaw = dict.read();
      if (typeRaw < 0) break;
      const char type = static_cast<char>(typeRaw);
      pos++;

      if (isTextDefinitionType(type)) {
        const uint32_t size = readTextFieldSize(dict, pos, entryEnd - pos);
        setSlice(pos, size, type);
        return slice;
      }
      if ((type == 'W' || type == 'P') && skipResourceField(dict, &pos, entryEnd)) continue;
      break;
    }
  }

  // Fallback for dictionaries without usable .ifo metadata: preserve the old
  // behavior and render the raw range as plain text.
  setSlice(location.offset, entryEnd - location.offset, 'm');
  return slice;
}

// ---------------------------------------------------------------------------
// Lookup
// ---------------------------------------------------------------------------

bool Dictionary::prepareQuickIndex(const DictLookupCallbacks& cbs, const char* cachePath) {
  bool readError = false;
  const auto session = openLookupSession(cachePath, true, &readError);
  if (!session) return false;
  const bool idxReady = session->idx.hasSamples() || session->idx.buildSamples(cbs);
  const bool synReady = !session->syn || session->syn->hasSamples() || session->syn->buildSamples(cbs);
  return idxReady && synReady;
}

DictLocation Dictionary::locate(const std::string& word, const DictLookupCallbacks& cbs, const char* cachePath) {
  bool readError = false;
  DictLocation result;
  if (const auto session = openLookupSession(cachePath, false, &readError)) {
    result = locateHeadword(*session, word, cbs);
    result.folderPath = session->folderPath;
  } else {
    result.readError = readError;
  }
  return result;
}

DictLocation Dictionary::locateWithStemVariants(const std::string& word, bool* matchedStem,
                                                const DictLookupCallbacks& cbs, const char* cachePath) {
  // A Persian word goes to the Persian dictionary whatever the book's language
  // (a word chosen by hand with Switch Dictionary keeps its own override).
  if (!lookupDictPathOverrideActive && WordForms::isArabicScript(word)) {
    const std::string persian = readLanguageDictPath("fa");
    if (!persian.empty() && persian != readConfiguredDictPath(cachePath) &&
        Storage.exists(DictPaths(persian).idx().c_str())) {
      setLookupDictPathOverride(persian.c_str());
      DictLocation result = locateWithStemVariants(word, matchedStem, cbs, cachePath);
      clearLookupDictPathOverride();
      return result;
    }
  }
  if (matchedStem) *matchedStem = false;
  bool readError = false;
  const auto session = openLookupSession(cachePath, true, &readError);
  if (!session) {
    DictLocation result;
    result.readError = readError;
    return result;
  }

  const auto finished = [&cbs](const DictLocation& at) {
    return at.found || at.readError || (cbs.shouldCancel && cbs.shouldCancel(cbs.ctx));
  };
  DictLocation result = locateWordOrForm(*session, word, cbs);
  if (!finished(result)) {
    std::vector<std::string> tried = spellings(word, session->germanSource);
    for (const std::string& spelling : tried) {
      result = locateWordOrForm(*session, spelling, cbs);
      if (finished(result)) break;
    }
    tried.insert(tried.begin(), word);
    const size_t spellingCount = tried.size();
    for (size_t i = 0; i < spellingCount && !finished(result); ++i) {
      for (std::string& form : baseForms(tried[i], session->germanSource)) {
        if (std::find(tried.begin(), tried.end(), form) != tried.end()) continue;
        result = locateHeadword(*session, form, cbs);
        if (finished(result)) break;
        tried.push_back(std::move(form));
      }
    }
    if (matchedStem) *matchedStem = result.found;
  }
  result.folderPath = session->folderPath;
  return result;
}

// ---------------------------------------------------------------------------
// Similar words
// ---------------------------------------------------------------------------

namespace {
int editDistance(const std::string_view a, const std::string_view b, const int maxDist, int* dp) {
  const int m = static_cast<int>(a.size());
  const int n = static_cast<int>(b.size());
  if (std::abs(m - n) > maxDist) return maxDist + 1;
  for (int j = 0; j <= n; j++) dp[j] = j;
  for (int i = 1; i <= m; i++) {
    int prev = dp[0];
    dp[0] = i;
    int rowMin = dp[0];
    for (int j = 1; j <= n; j++) {
      const int above = dp[j];
      dp[j] = a[i - 1] == b[j - 1] ? prev : 1 + std::min({prev, dp[j], dp[j - 1]});
      prev = above;
      rowMin = std::min(rowMin, dp[j]);
    }
    if (rowMin > maxDist) return maxDist + 1;
  }
  return dp[n];
}
}  // namespace

std::vector<std::string> Dictionary::findSimilar(const std::string& word, int maxResults, const char* cachePath) {
  bool readError = false;
  const auto session = openLookupSession(cachePath, false, &readError);
  // This runs on the main task: without samples the whole list would have to be read, which takes
  // minutes on a large dictionary and looks like a freeze.
  if (!session || !session->idx.hasSamples()) return {};
  WordList& idx = session->idx;

  // About 256 entries on each side of where the word would be.
  uint32_t sample = 0;
  uint32_t start = 0;
  uint32_t end = idx.size();
  if (!idx.lastSampleBefore(word.c_str(), &sample)) return {};
  const uint32_t radius = std::max<uint32_t>(1, 256 / idx.stride());
  if (!idx.sampleStart(sample > radius ? sample - radius : 0, &start)) return {};
  if (sample + radius + 1 < idx.sampleCount() && !idx.sampleStart(sample + radius + 1, &end)) return {};

  const int maxDist = std::max(2, static_cast<int>(word.size()) / 3 + 1);
  const auto scratch = makeUniqueNoThrow<int[]>(word.size() + 1);
  if (!scratch) {
    LOG_ERR("DICT", "OOM: edit-distance scratch");
    return {};
  }

  // The closest words so far, best first.
  std::vector<std::pair<int, std::string>> best;
  best.reserve(static_cast<size_t>(maxResults) + 1);
  for (idx.seek(start); idx.position() < end && idx.next();) {
    if (idx.word[0] == '\0' || compareFolded(idx.word, word.c_str()) == 0) continue;
    const int limit = static_cast<int>(best.size()) < maxResults ? maxDist : best.back().first - 1;
    const int distance = editDistance(idx.word, word, limit, scratch.get());
    if (distance > limit) continue;
    const auto at = std::upper_bound(best.begin(), best.end(), distance,
                                     [](const int d, const auto& other) { return d < other.first; });
    best.emplace(at, distance, idx.word);
    if (static_cast<int>(best.size()) > maxResults) best.pop_back();
  }

  std::vector<std::string> results;
  results.reserve(best.size());
  for (auto& [distance, similar] : best) results.push_back(std::move(similar));
  return results;
}
