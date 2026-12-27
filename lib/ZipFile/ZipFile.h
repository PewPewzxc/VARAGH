#pragma once
#include <HalStorage.h>

#include <cstring>
#include <string>
#include <string_view>

class ZipFile {
 public:
  struct FileStatSlim {
    uint16_t method;             // Compression method
    uint32_t compressedSize;     // Compressed size
    uint32_t uncompressedSize;   // Uncompressed size
    uint32_t localHeaderOffset;  // Offset of local file header
  };

  struct ZipDetails {
    uint32_t centralDirOffset;
    bool isSet;
  };

  // Target for batch uncompressed size lookup (sorted by hash, then len)
  struct SizeTarget {
    uint64_t hash;   // FNV-1a 64-bit hash of normalized path
    uint16_t len;    // Length of path for collision reduction
    uint16_t index;  // Caller's index (e.g. spine index)
  };

  // Target and result for batch central-directory identity lookup. The full
  // path check prevents a hash collision from treating unrelated files as
  // byte-identical.
  struct EntryTarget {
    uint64_t hash;
    uint16_t len;
    uint16_t index;
    const char* path;
  };

  struct EntryIdentity {
    uint32_t crc32 = 0;
    uint32_t compressedSize = 0;
    uint32_t uncompressedSize = 0;
    bool found = false;
  };

  // FNV-1a 64-bit hash computed from char buffer (no std::string allocation)
  static uint64_t fnvHash64(const char* s, size_t len) {
    uint64_t hash = 14695981039346656037ull;
    for (size_t i = 0; i < len; i++) {
      hash ^= static_cast<uint8_t>(s[i]);
      hash *= 1099511628211ull;
    }
    return hash;
  }

 private:
  const std::string& filePath;
  HalFile file;
  ZipDetails zipDetails = {0, false};

  // Cursor for sequential central-dir scanning optimization
  uint32_t lastCentralDirPos = 0;
  bool lastCentralDirPosValid = false;
  // A size lookup is usually followed by a read of the same member.
  std::string lastLookupName;
  FileStatSlim lastLookupStat = {};

  // One central-directory record, fetched with a single read.
  struct CentralDirEntry {
    static constexpr size_t HEADER_BYTES = 46;
    static constexpr size_t MAX_NAME_BYTES = 255;
    uint8_t raw[HEADER_BYTES + MAX_NAME_BYTES + 1];
    uint16_t nameLen;  // 0 when the name is longer than MAX_NAME_BYTES
    uint32_t next;     // position of the following record

    const char* name() const { return reinterpret_cast<const char*>(raw + HEADER_BYTES); }
    uint16_t u16(const size_t at) const {
      uint16_t value;
      memcpy(&value, raw + at, sizeof(value));
      return value;
    }
    uint32_t u32(const size_t at) const {
      uint32_t value;
      memcpy(&value, raw + at, sizeof(value));
      return value;
    }
    uint32_t crc32() const { return u32(16); }
    FileStatSlim stat() const { return {u16(10), u32(20), u32(24), u32(42)}; }
  };

  // False at the end of the directory and on a read error.
  bool readCentralDirEntry(uint32_t pos, CentralDirEntry& entry);

  // Opens the archive if needed and calls callback(entry) for every record until it returns false.
  template <typename F>
  bool forEachCentralDirEntry(F&& callback) {
    const bool wasOpen = isOpen();
    if (!wasOpen && !open()) return false;
    const bool ok = loadZipDetails();
    if (ok) {
      CentralDirEntry entry;
      for (uint32_t pos = zipDetails.centralDirOffset; readCentralDirEntry(pos, entry); pos = entry.next) {
        if (entry.nameLen > 0 && !callback(entry)) break;
      }
    }
    if (!wasOpen) close();
    return ok;
  }

  bool loadFileStatSlim(const char* filename, FileStatSlim* fileStat);
  long getDataOffset(const FileStatSlim& fileStat);
  bool loadZipDetails();

 public:
  explicit ZipFile(const std::string& filePath) : filePath(filePath) {}
  ~ZipFile() = default;
  // Zip file can be opened and closed by hand in order to allow for quick calculation of inflated file size
  // It is NOT recommended to pre-open it for any kind of inflation due to memory constraints
  bool isOpen() const { return !!file; }
  bool open();
  bool close();
  // Start the next lookup at the first archive member, as a fresh open does.
  void restartMemberSearch() { lastCentralDirPosValid = false; }
  bool getInflatedFileSize(const char* filename, size_t* size);
  // Batch lookup: scan ZIP central dir once and fill sizes for matching targets.
  // targets must be sorted by (hash, len). sizes[target.index] receives uncompressedSize.
  // Returns number of targets matched.
  int fillUncompressedSizes(const SizeTarget* targets, size_t targetCount, uint32_t* sizes, size_t sizeCount);
  // Batch lookup for duplicate detection. Targets must be sorted by (hash,
  // len); identities[target.index] receives the ZIP entry's CRC and sizes.
  int fillEntryIdentities(const EntryTarget* targets, size_t targetCount, EntryIdentity* identities,
                          size_t identityCount);
  // Due to the memory required to run each of these, it is recommended to not preopen the zip file for multiple
  // These functions will open and close the zip as needed
  uint8_t* readFileToMemory(const char* filename, size_t* size = nullptr, bool trailingNullByte = false);
  bool readStoredFileToStream(const char* filename, Print& out);
  bool readFileToStream(const char* filename, Print& out, size_t chunkSize, bool allowEarlyStop = false);

  template <typename F>
  bool enumerateFilePaths(F&& callback) {
    return forEachCentralDirEntry([&callback](const CentralDirEntry& entry) {
      callback(std::string_view{entry.name(), entry.nameLen});
      return true;
    });
  }
};
