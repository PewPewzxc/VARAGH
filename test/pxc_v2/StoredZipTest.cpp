#include <InflateStream.h>
#include <ZipFile.h>

#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>
#define CHECK(x)                                             \
  do {                                                       \
    if (!(x)) {                                              \
      fprintf(stderr, "Failed line %d: %s\n", __LINE__, #x); \
      exit(1);                                               \
    }                                                        \
  } while (0)
struct Output : Print {
  size_t count = 0, limit = 99999;
  size_t write(uint8_t) override {
    if (count == limit) return 0;
    ++count;
    return 1;
  }
};
int main() {
  std::ifstream f(GOLDEN_DIR "/stored-vs-deflated.zip", std::ios::binary);
  CHECK(f.good());
  Storage.put("test.epub", {std::istreambuf_iterator<char>(f), {}});
  Output stored;
  CHECK(ZipFile("test.epub").readStoredFileToStream("stored.pxc2", stored));
  CHECK(stored.count > 32);
  Output deflated;
  CHECK(!ZipFile("test.epub").readStoredFileToStream("deflated.pxc2", deflated));
  CHECK(deflated.count == 0);
  CHECK(InflateStream::initCalls == 0);
  Output failed;
  failed.limit = 19;
  CHECK(!ZipFile("test.epub").readStoredFileToStream("stored.pxc2", failed));
  CHECK(!ZipFile("test.epub").readStoredFileToStream("absent.pxc2", failed));

  // Directory lookups: names are matched in full, from any starting point, and wrap around once.
  std::vector<std::string> names;
  const std::string path = "test.epub";
  ZipFile zip(path);
  CHECK(zip.enumerateFilePaths([&names](std::string_view name) { names.emplace_back(name); }));
  CHECK(names.size() >= 2);
  CHECK(zip.open());
  size_t size = 0;
  CHECK(zip.getInflatedFileSize(names.back().c_str(), &size));
  CHECK(zip.getInflatedFileSize(names.front().c_str(), &size));
  CHECK(!zip.getInflatedFileSize("stored", &size));
  CHECK(!zip.getInflatedFileSize("stored.pxc2x", &size));
  CHECK(zip.getInflatedFileSize("stored.pxc2", &size) && size == stored.count);
  zip.close();
  const std::string wanted = "stored.pxc2";
  const uint64_t hash = ZipFile::fnvHash64(wanted.data(), wanted.size());
  const ZipFile::SizeTarget sizeTarget = {hash, static_cast<uint16_t>(wanted.size()), 0};
  uint32_t filled = 0;
  CHECK(zip.fillUncompressedSizes(&sizeTarget, 1, &filled, 1) == 1 && filled == stored.count);
  const ZipFile::EntryTarget entryTarget = {hash, static_cast<uint16_t>(wanted.size()), 0, wanted.c_str()};
  ZipFile::EntryIdentity identity;
  CHECK(zip.fillEntryIdentities(&entryTarget, 1, &identity, 1) == 1 && identity.found);
  CHECK(identity.uncompressedSize == stored.count);
  puts("Stored-only ZIP rejects deflated PXC2 without initializing an inflater");
}
