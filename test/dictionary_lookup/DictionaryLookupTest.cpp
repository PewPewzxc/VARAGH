#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

#include "Dictionary.h"
#include "HalStorage.h"

namespace {
using Bytes = std::string;

void append32(Bytes& out, const uint32_t value, const bool bigEndian) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<char>(value >> 8 * (bigEndian ? 3 - i : i)));
}

bool foldedLess(const std::string& a, const std::string& b) {
  const auto fold = [](std::string s) {
    for (char& c : s) {
      if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    }
    return s;
  };
  const std::string fa = fold(a), fb = fold(b);
  return fa != fb ? fa < fb : a < b;
}

class DictionaryLookup : public ::testing::Test {
 protected:
  // Headwords (each means itself) and word form -> headword.
  std::vector<std::string> words;
  std::map<std::string, std::string> forms;
  std::string lang = "en-en";

  void SetUp() override {
    // ctest runs the tests side by side.
    testRoot = (std::filesystem::temp_directory_path() / "varagh-dictionary-lookup-").string() +
               ::testing::UnitTest::GetInstance()->current_test_info()->name();
    std::filesystem::remove_all(testRoot);
    std::filesystem::create_directories(testRoot + "/.crosspoint");
    Dictionary::saveGlobalDictPath("/d");
    Dictionary::setBookLanguage("");
  }
  void TearDown() override { std::filesystem::remove_all(testRoot); }

  static void put(const std::string& name, const Bytes& data) {
    std::ofstream(testRoot + name, std::ios::binary).write(data.data(), static_cast<std::streamsize>(data.size()));
  }
  static Bytes get(const std::string& name) {
    std::ifstream in(testRoot + name, std::ios::binary);
    return Bytes(std::istreambuf_iterator<char>(in), {});
  }

  // The prepared files of scripts/dictionary_tools.py.
  static void putSamples(const std::string& name, const std::vector<std::pair<std::string, uint32_t>>& entries,
                         const uint32_t size, const bool prefixes) {
    Bytes oft(38, 'x'), cspt("CSPT\x01\x10\x10\x00", 8);
    append32(cspt, static_cast<uint32_t>((entries.size() + 15) / 16), false);
    for (size_t i = 0; i < entries.size(); ++i) {
      if (i > 0 && i % 32 == 0) append32(oft, entries[i].second, false);
      if (i % 16 != 0) continue;
      Bytes prefix = entries[i].first.substr(0, 16);
      prefix.resize(16);
      cspt += prefix;
      append32(cspt, entries[i].second, false);
    }
    append32(oft, size, false);
    put(name + ".oft", oft);
    if (prefixes) put(name + ".oft.cspt", cspt);
  }

  enum Samples { NoSamples, Oft, OftAndCspt };
  void write(const Samples samples) {
    std::sort(words.begin(), words.end(), foldedLess);
    words.erase(std::unique(words.begin(), words.end()), words.end());
    Bytes idx, dict, syn;
    std::vector<std::pair<std::string, uint32_t>> idxEntries, synEntries;
    for (const std::string& word : words) {
      idxEntries.emplace_back(word, idx.size());
      idx += word + '\0';
      append32(idx, static_cast<uint32_t>(dict.size()), true);
      append32(idx, static_cast<uint32_t>(word.size()), true);
      dict += word;
    }
    std::vector<std::string> sortedForms;
    for (const auto& [form, word] : forms) sortedForms.push_back(form);
    std::sort(sortedForms.begin(), sortedForms.end(), foldedLess);
    for (const std::string& form : sortedForms) {
      synEntries.emplace_back(form, syn.size());
      syn += form + '\0';
      const auto at = std::find(words.begin(), words.end(), forms[form]);
      append32(syn, static_cast<uint32_t>(at - words.begin()), true);
    }
    put("/d.idx", idx);
    put("/d.dict", dict);
    if (!forms.empty()) put("/d.syn", syn);
    put("/d.ifo", "StarDict's dict ifo file\nversion=2.4.2\nbookname=Test\nsametypesequence=m\nlang=" + lang + "\n");
    if (samples == NoSamples) return;
    putSamples("/d.idx", idxEntries, static_cast<uint32_t>(idx.size()), samples == OftAndCspt);
    if (!forms.empty()) putSamples("/d.syn", synEntries, static_cast<uint32_t>(syn.size()), samples == OftAndCspt);
  }

  // The headword a lookup ends at, "" when there is none; the entry's text must be that word.
  static std::string look(const std::string& word) {
    const DictLocation at = Dictionary::locateWithStemVariants(word, nullptr);
    if (!at.found) return at.readError ? "(read error)" : "";
    EXPECT_EQ(Dictionary::readLocatedDefinition(at, 1000), at.headword);
    return at.headword;
  }

  void fill(const int count) {
    for (int i = 0; i < count; ++i) {
      std::string number = std::to_string(i);
      number.insert(0, 5 - number.size(), '0');
      words.push_back("Wort" + number);
      // Longer than the 16 letters a prepared sample keeps.
      words.push_back("gemeinsameranfang" + number);
      forms["form" + number] = "Wort" + number;
      forms["gemeinsamerformanfang" + number] = "gemeinsameranfang" + number;
    }
  }
  void expectAllFound() {
    // Every 7th entry: near, at and between the samples.
    for (size_t i = 0; i < words.size(); i += 7) ASSERT_EQ(look(words[i]), words[i]);
    size_t n = 0;
    for (const auto& [form, word] : forms) {
      if (n++ % 7 == 0) ASSERT_EQ(look(form), word);
    }
    for (const char* missing : {"a", "gemeinsameranfang", "gemeinsameranfang99999x", "zzz"}) ASSERT_EQ(look(missing), "");
  }
};

TEST_F(DictionaryLookup, EveryWordIsFoundWhateverIndexIsThere) {
  fill(200);
  for (const Samples samples : {OftAndCspt, Oft}) {
    write(samples);
    expectAllFound();
    std::filesystem::remove(testRoot + "/d.idx.oft.cspt");
    std::filesystem::remove(testRoot + "/d.syn.oft.cspt");
  }
}

TEST_F(DictionaryLookup, ReaderBuildsItsOwnIndexForBothLists) {
  fill(400);
  write(NoSamples);
  EXPECT_EQ(look("Wort00221"), "Wort00221");
  EXPECT_TRUE(Dictionary::findSimilar("Wort00221x", 3).empty());
  ASSERT_TRUE(Dictionary::prepareQuickIndex());
  EXPECT_TRUE(std::filesystem::exists(testRoot + "/d.qidx"));
  EXPECT_TRUE(std::filesystem::exists(testRoot + "/d.syn.qidx"));
  expectAllFound();
  EXPECT_EQ(Dictionary::findSimilar("Wort00221x", 3).front(), "Wort00221");

  // A changed list makes the old index useless; it is built again.
  words.push_back("Zusatz");
  write(NoSamples);
  ASSERT_TRUE(Dictionary::prepareQuickIndex());
  EXPECT_EQ(look("Zusatz"), "Zusatz");
}

TEST_F(DictionaryLookup, WordFormsAndCapitals) {
  words = {"cat", "CATS", "Kamen", "kommen", "d'accord", "accord"};
  forms = {{"cats", "cat"}, {"kamen", "kommen"}};
  write(OftAndCspt);
  EXPECT_EQ(look("cats"), "cat");
  EXPECT_EQ(look("CATS"), "CATS");
  EXPECT_EQ(look("kamen"), "kommen");
  EXPECT_EQ(look("Kamen"), "Kamen");
  EXPECT_EQ(look("Cat"), "cat");
  EXPECT_EQ(look("d'accord"), "d'accord");
}

TEST_F(DictionaryLookup, OtherSpellings) {
  words = {"été", "il", "école", "don't", "dog", "Brien", "Geschwindigkeit", "homme", "tree"};
  forms = {{"hommes", "homme"}, {"ete", "été"}};
  write(OftAndCspt);
  EXPECT_EQ(look("l'été"), "été");
  EXPECT_EQ(look("L’École"), "école");
  EXPECT_EQ(look("École"), "école");
  EXPECT_EQ(look("qu’il"), "il");
  EXPECT_EQ(look("d’hommes"), "homme");  // through the list of word forms
  EXPECT_EQ(look("don’t"), "don't");
  EXPECT_EQ(look("dog’s"), "dog");
  EXPECT_EQ(look("trees'"), "tree");
  EXPECT_EQ(look("Geschwin-digkeit"), "Geschwindigkeit");
  EXPECT_EQ(look("O'Brien"), "");
}

TEST_F(DictionaryLookup, PersianSpellings) {
  lang = "fa-fa";
  words = {"کتاب", "کتاب خانه", "رفتن", "خانه"};
  forms = {{"کتابی", "کتاب"}};
  write(OftAndCspt);
  EXPECT_EQ(look("كتابي"), "کتاب");  // Arabic kaf and yeh, through the list of word forms
  EXPECT_EQ(look("کِتاب"), "کتاب");
  EXPECT_EQ(look("کتاب‌خانه"), "کتاب خانه");
  EXPECT_EQ(look("کتاب‌ها"), "کتاب");
  EXPECT_EQ(look("خانهٔ"), "خانه");
  EXPECT_EQ(look("می‌روم"), "رفتن");
}

TEST_F(DictionaryLookup, GermanForms) {
  lang = "de-en";
  words = {"Haus", "aufstehen", "gehen", "Straße", "hinausgehen", "müssen"};
  forms = {{"musste", "müssen"}};
  write(OftAndCspt);
  EXPECT_EQ(look("Häuser"), "Haus");
  EXPECT_EQ(look("Hauses"), "Haus");
  EXPECT_EQ(look("aufzustehen"), "aufstehen");
  EXPECT_EQ(look("hinausgegangen"), "");
  EXPECT_EQ(look("hinauszugehen"), "hinausgehen");
  EXPECT_EQ(look("mußte"), "müssen");
  EXPECT_EQ(look("geht's"), "gehen");
}

TEST_F(DictionaryLookup, HalfCopiedFilesNeverCrash) {
  fill(300);
  write(OftAndCspt);
  for (const char* name : {"/d.idx", "/d.dict", "/d.syn", "/d.ifo", "/d.idx.oft", "/d.idx.oft.cspt", "/d.syn.oft",
                           "/d.syn.oft.cspt"}) {
    const Bytes whole = get(name);
    for (const size_t kept : {size_t{0}, size_t{5}, size_t{50}, whole.size() / 2, whole.size() - 3}) {
      put(name, whole.substr(0, kept));
      std::filesystem::remove(testRoot + "/d.qidx");
      std::filesystem::remove(testRoot + "/d.syn.qidx");
      Dictionary::prepareQuickIndex();
      for (const char* word : {"Wort00010", "form00290"}) {
        const DictLocation at = Dictionary::locateWithStemVariants(word, nullptr);
        if (at.found) Dictionary::readLocatedDefinition(at, 1000);
        Dictionary::findSimilar(word, 6);
      }
      // What the undamaged first half holds is still found.
      if (std::string(name) == "/d.idx" && kept == whole.size() / 2) {
        EXPECT_EQ(look("gemeinsameranfang00010"), "gemeinsameranfang00010");
      }
      // A damaged index beside whole lists costs time, never words.
      if (std::string(name).find(".oft") != std::string::npos) {
        EXPECT_EQ(look("Wort00290"), "Wort00290");
        EXPECT_EQ(look("form00290"), "Wort00290");
      }
    }
    put(name, whole);
  }
}

TEST_F(DictionaryLookup, SlightlyUnsortedListStillAnswers) {
  words = {"aaa", "bbb", "ccc", "ddd"};
  write(NoSamples);
  Bytes idx;
  for (const char* word : {"aaa", "ccc", "bbb", "ddd"}) {
    idx += std::string(word) + '\0';
    append32(idx, 0, true);
    append32(idx, 3, true);
  }
  put("/d.idx", idx);
  ASSERT_TRUE(Dictionary::prepareQuickIndex());
  EXPECT_TRUE(Dictionary::locate("bbb").found);
}

TEST_F(DictionaryLookup, MissingDictionaryGivesWayToTheNextChoice) {
  words = {"cat"};
  write(NoSamples);
  put("/.crosspoint/dictionary-de.bin", "/gone");
  Dictionary::setBookLanguage("de");
  EXPECT_EQ(Dictionary::readDictPath(), "/d");
  EXPECT_TRUE(Dictionary::isValidDictionary());
  put("/.crosspoint/dictionary.bin", "/gone");
  EXPECT_FALSE(Dictionary::isValidDictionary());
  EXPECT_EQ(Dictionary::readDictPath(), "");
}

TEST_F(DictionaryLookup, InfoWithoutClosingLineEnd) {
  put("/d.ifo", "StarDict's dict ifo file\nbookname=X\nidxoffsetbits=64");
  EXPECT_EQ(Dictionary::readInfo("/d").idxoffsetbits, 64u);
}
}  // namespace
