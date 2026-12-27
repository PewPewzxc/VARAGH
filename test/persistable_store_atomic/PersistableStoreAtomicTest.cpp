#include <HalStorage.h>
#include <PersistableStore.h>
#include <gtest/gtest.h>

namespace {
constexpr char STORE_PATH[] = "/.crosspoint/recent.json";
constexpr char OLD_JSON[] = R"({"path":"/old.epub"})";
constexpr char NEW_JSON[] = R"({"path":"/new.epub"})";

class PathStore : public PersistableStore<PathStore> {
 public:
  static const char* getFilePath() { return STORE_PATH; }
  void toJson(JsonDocument& doc) const { doc["path"] = path; }
  bool fromJson(JsonVariantConst doc) {
    path = doc["path"] | "";
    return true;
  }
  std::string path;
};

class PersistableStoreAtomicTest : public testing::Test {
 protected:
  void SetUp() override { Storage.reset(); }
  PathStore store;
};
}  // namespace

TEST_F(PersistableStoreAtomicTest, ReplacesStoreAndLeavesNoTemporaryFile) {
  Storage.files[STORE_PATH] = OLD_JSON;
  store.path = "/new.epub";
  EXPECT_TRUE(store.saveToFile());
  EXPECT_EQ(Storage.files.size(), 1u);
  EXPECT_EQ(Storage.files[STORE_PATH], NEW_JSON);
}

TEST_F(PersistableStoreAtomicTest, FullCardOrFailedReplacementKeepsThePreviousFile) {
  store.path = "/new.epub";
  for (const bool fullCard : {true, false}) {
    Storage.reset();
    Storage.files[STORE_PATH] = OLD_JSON;
    if (fullCard) Storage.freeBytes = 5;
    Storage.failReplace = !fullCard;
    EXPECT_FALSE(store.saveToFile());
    EXPECT_EQ(Storage.files.size(), 1u);
    EXPECT_EQ(Storage.files[STORE_PATH], OLD_JSON);
  }
}

TEST_F(PersistableStoreAtomicTest, ReadsTheBackupOfAnInterruptedSave) {
  Storage.files[std::string(STORE_PATH) + ".bak"] = OLD_JSON;
  EXPECT_TRUE(store.loadFromFile());
  EXPECT_EQ(store.path, "/old.epub");
}

TEST_F(PersistableStoreAtomicTest, DamagedFileIsKeptAside) {
  for (const char* content : {R"({"path":"/old.ep)", "\x01\x02garbage", ""}) {
    Storage.reset();
    Storage.files[STORE_PATH] = content;
    EXPECT_FALSE(store.loadFromFile());
    EXPECT_EQ(Storage.files[std::string(STORE_PATH) + ".damaged"], content);
    EXPECT_TRUE(store.saveToFile());
  }
}

TEST_F(PersistableStoreAtomicTest, UnreadableFileIsNeverOverwritten) {
  Storage.files[STORE_PATH] = OLD_JSON;
  Storage.readLimit = 0;
  EXPECT_FALSE(store.loadFromFile());
  store.path = "/new.epub";
  EXPECT_FALSE(store.saveToFile());
  EXPECT_EQ(Storage.files[STORE_PATH], OLD_JSON);

  // The next use of the store tries again.
  Storage.readLimit = SIZE_MAX;
  store.ensureLoaded();
  EXPECT_EQ(store.path, "/old.epub");
  EXPECT_TRUE(store.saveToFile());
}
