#include "ZipFile.h"

#include <Arduino.h>
#include <HalStorage.h>
#include <InflateStream.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>

struct ZipInflateCtx {
  HalFile* file = nullptr;
  size_t fileRemaining = 0;
  uint8_t* readBuf = nullptr;
  size_t readBufSize = 0;
};

namespace {
constexpr uint16_t ZIP_METHOD_STORED = 0;
constexpr uint16_t ZIP_METHOD_DEFLATED = 8;
constexpr size_t ONE_SHOT_DEFLATE_MAX_COMPRESSED_BYTES = 32768;

// RAII zip: opens the zip if not already open, closes on destruction only if
// it performed the open.  Removes the wasOpen/close boilerplate from every method.
class ScopedOpenClose final {
 public:
  [[nodiscard]] explicit ScopedOpenClose(ZipFile& zf) : zf(zf), needsClose(!zf.isOpen()) {
    if (needsClose) ok = zf.open();
  }
  ~ScopedOpenClose() {
    if (needsClose && ok) zf.close();
  }
  ScopedOpenClose(const ScopedOpenClose&) = delete;
  ScopedOpenClose& operator=(const ScopedOpenClose&) = delete;
  ScopedOpenClose(ScopedOpenClose&&) = delete;
  ScopedOpenClose& operator=(ScopedOpenClose&&) = delete;
  explicit operator bool() const { return ok || !needsClose; }

 private:
  ZipFile& zf;
  bool needsClose = false;
  bool ok = true;  // true when zip was already open (no open() call needed)
};

size_t zipFillCallback(void* vctx, const uint8_t** data) {
  auto* ctx = static_cast<ZipInflateCtx*>(vctx);
  if (ctx->fileRemaining == 0) return 0;

  const size_t toRead = ctx->fileRemaining < ctx->readBufSize ? ctx->fileRemaining : ctx->readBufSize;
  const int result = ctx->file->read(ctx->readBuf, toRead);
  if (result < 0) {
    LOG_ERR("ZIP", "Failed to read compressed data: %d", result);
    return 0;
  }
  const size_t bytesRead = static_cast<size_t>(result);
  ctx->fileRemaining -= bytesRead;

  *data = ctx->readBuf;
  return bytesRead;
}
}  // namespace

bool ZipFile::readCentralDirEntry(const uint32_t pos, CentralDirEntry& entry) {
  if (!file.seek(pos)) return false;
  const int got = file.read(entry.raw, sizeof(entry.raw) - 1);
  if (got < static_cast<int>(CentralDirEntry::HEADER_BYTES) || entry.u32(0) != 0x02014b50) return false;
  const uint16_t nameLen = entry.u16(28);
  entry.next = pos + CentralDirEntry::HEADER_BYTES + nameLen + entry.u16(30) + entry.u16(32);
  entry.nameLen = nameLen <= CentralDirEntry::MAX_NAME_BYTES ? nameLen : 0;
  if (got < static_cast<int>(CentralDirEntry::HEADER_BYTES + entry.nameLen)) return false;
  entry.raw[CentralDirEntry::HEADER_BYTES + entry.nameLen] = '\0';
  return true;
}

bool ZipFile::loadFileStatSlim(const char* filename, FileStatSlim* fileStat) {
  const ScopedOpenClose zip{*this};
  if (!zip) return false;

  if (!lastLookupName.empty() && lastLookupName == filename) {
    *fileStat = lastLookupStat;
    return true;
  }

  if (!loadZipDetails()) return false;

  // Members are usually asked for in archive order: start after the last hit, wrap around once.
  const size_t targetLen = strlen(filename);
  const uint32_t startPos = lastCentralDirPosValid ? lastCentralDirPos : zipDetails.centralDirOffset;
  uint32_t pos = startPos;
  bool wrapped = startPos == zipDetails.centralDirOffset;
  CentralDirEntry entry;
  while (true) {
    if (!readCentralDirEntry(pos, entry)) {
      if (wrapped) return false;
      wrapped = true;
      pos = zipDetails.centralDirOffset;
      continue;
    }
    if (entry.nameLen == targetLen && memcmp(entry.name(), filename, targetLen) == 0) break;
    pos = entry.next;
    if (wrapped && startPos != zipDetails.centralDirOffset && pos >= startPos) return false;
  }

  *fileStat = entry.stat();
  lastCentralDirPos = entry.next;
  lastCentralDirPosValid = true;
  lastLookupName = filename;
  lastLookupStat = *fileStat;
  return true;
}

long ZipFile::getDataOffset(const FileStatSlim& fileStat) {
  const ScopedOpenClose zip{*this};
  if (!zip) return -1;

  constexpr auto localHeaderSize = 30;

  uint8_t pLocalHeader[localHeaderSize];
  const uint64_t fileOffset = fileStat.localHeaderOffset;

  file.seek(fileOffset);
  const int readResult = file.read(pLocalHeader, localHeaderSize);

  if (readResult != localHeaderSize) {
    LOG_ERR("ZIP", "Something went wrong reading the local header: %d", readResult);
    return -1;
  }

  if (pLocalHeader[0] + (pLocalHeader[1] << 8) + (pLocalHeader[2] << 16) + (pLocalHeader[3] << 24) !=
      0x04034b50 /* ZIP local file header signature */) {
    LOG_ERR("ZIP", "Not a valid zip file header");
    return -1;
  }

  const uint16_t filenameLength = pLocalHeader[26] + (pLocalHeader[27] << 8);
  const uint16_t extraOffset = pLocalHeader[28] + (pLocalHeader[29] << 8);
  return fileOffset + localHeaderSize + filenameLength + extraOffset;
}

bool ZipFile::loadZipDetails() {
  if (zipDetails.isSet) {
    return true;
  }

  const ScopedOpenClose zip{*this};
  if (!zip) return false;

  const size_t fileSize = file.size();
  if (fileSize < 22) {
    LOG_ERR("ZIP", "File too small to be a valid zip");
    return false;  // Minimum EOCD size is 22 bytes
  }

  // We scan the last 1KB (or the whole file if smaller) for the EOCD signature
  // 0x06054b50 is stored as 0x50, 0x4b, 0x05, 0x06 in little-endian
  const int scanRange = fileSize > 1024 ? 1024 : fileSize;
  const auto buffer = static_cast<uint8_t*>(malloc(scanRange));
  if (!buffer) {
    LOG_ERR("ZIP", "Failed to allocate memory for EOCD scan buffer");
    return false;
  }

  if (!file.seek(fileSize - scanRange) || file.read(buffer, scanRange) != scanRange) {
    LOG_ERR("ZIP", "Failed to read the end of the zip file");
    free(buffer);
    return false;
  }

  // Scan backwards for the signature
  int foundOffset = -1;
  for (int i = scanRange - 22; i >= 0; i--) {
    constexpr uint32_t signature = 0x06054b50;
    uint32_t candidate = 0;
    memcpy(&candidate, buffer + i, sizeof(candidate));
    if (candidate == signature) {
      foundOffset = i;
      break;
    }
  }

  if (foundOffset == -1) {
    LOG_ERR("ZIP", "EOCD signature not found in zip file");
    free(buffer);
    return false;
  }

  // EOCD offset 16: start of the central directory (4 bytes)
  memcpy(&zipDetails.centralDirOffset, buffer + foundOffset + 16, sizeof(zipDetails.centralDirOffset));
  zipDetails.isSet = true;

  free(buffer);
  return true;
}

bool ZipFile::open() {
  if (!Storage.openFileForRead("ZIP", filePath, file)) {
    return false;
  }
  return true;
}

bool ZipFile::close() {
  if (file) {
    // Explicit close() required: member variable persists beyond function scope
    file.close();
  }
  lastCentralDirPos = 0;
  lastCentralDirPosValid = false;
  lastLookupName.clear();
  return true;
}

bool ZipFile::getInflatedFileSize(const char* filename, size_t* size) {
  FileStatSlim fileStat = {};
  if (!loadFileStatSlim(filename, &fileStat)) {
    return false;
  }

  *size = static_cast<size_t>(fileStat.uncompressedSize);
  return true;
}

int ZipFile::fillUncompressedSizes(const SizeTarget* targets, const size_t targetCount, uint32_t* sizes,
                                   const size_t sizeCount) {
  if (targets == nullptr || sizes == nullptr || targetCount == 0) {
    return 0;
  }

  int matched = 0;
  const SizeTarget* const targetEnd = targets + targetCount;
  forEachCentralDirEntry([&](const CentralDirEntry& entry) {
    const SizeTarget key = {fnvHash64(entry.name(), entry.nameLen), entry.nameLen, 0};
    auto it = std::lower_bound(targets, targetEnd, key, [](const SizeTarget& a, const SizeTarget& b) {
      return a.hash < b.hash || (a.hash == b.hash && a.len < b.len);
    });
    for (; it != targetEnd && it->hash == key.hash && it->len == key.len; ++it) {
      if (it->index < sizeCount) {
        sizes[it->index] = entry.stat().uncompressedSize;
        ++matched;
      }
    }
    return matched < static_cast<int>(targetCount);
  });
  return matched;
}

int ZipFile::fillEntryIdentities(const EntryTarget* targets, const size_t targetCount, EntryIdentity* identities,
                                 const size_t identityCount) {
  if (targets == nullptr || identities == nullptr || targetCount == 0) {
    return 0;
  }

  int matched = 0;
  const EntryTarget* const targetEnd = targets + targetCount;
  forEachCentralDirEntry([&](const CentralDirEntry& entry) {
    const EntryTarget key = {fnvHash64(entry.name(), entry.nameLen), entry.nameLen, 0, nullptr};
    auto it = std::lower_bound(targets, targetEnd, key, [](const EntryTarget& a, const EntryTarget& b) {
      return a.hash < b.hash || (a.hash == b.hash && a.len < b.len);
    });
    for (; it != targetEnd && it->hash == key.hash && it->len == key.len; ++it) {
      if (it->index < identityCount && it->path != nullptr && strcmp(it->path, entry.name()) == 0) {
        const FileStatSlim stat = entry.stat();
        identities[it->index] = {entry.crc32(), stat.compressedSize, stat.uncompressedSize, true};
        ++matched;
      }
    }
    return matched < static_cast<int>(targetCount);
  });
  return matched;
}

uint8_t* ZipFile::readFileToMemory(const char* filename, size_t* size, const bool trailingNullByte) {
  const ScopedOpenClose zip{*this};
  if (!zip) return nullptr;

  FileStatSlim fileStat = {};
  if (!loadFileStatSlim(filename, &fileStat)) return nullptr;

  const long fileOffset = getDataOffset(fileStat);
  if (fileOffset < 0) return nullptr;

  const size_t deflatedDataSize = fileStat.compressedSize;
  const size_t inflatedDataSize = fileStat.uncompressedSize;
  if (!file.seek(fileOffset) || inflatedDataSize >= UINT32_MAX) return nullptr;
  // The null byte also keeps an empty member from looking like a failed allocation.
  HeapByteBuffer data = makeHeapByteBufferNoThrow(inflatedDataSize + 1);
  if (!data) {
    LOG_ERR("ZIP", "Failed to allocate memory for output buffer (%zu bytes)", inflatedDataSize);
    return nullptr;
  }

  if (fileStat.method == ZIP_METHOD_STORED) {
    const int readResult = file.read(data.get(), inflatedDataSize);
    if (readResult < 0 || static_cast<size_t>(readResult) != inflatedDataSize) {
      LOG_ERR("ZIP", "Failed to read stored data: %d", readResult);
      return nullptr;
    }
  } else if (fileStat.method == ZIP_METHOD_DEFLATED) {
    constexpr size_t SMALL_READ_BYTES = 1024;
    // Small members are read in one go when the memory is there.
    ZipInflateCtx ctx;
    ctx.file = &file;
    ctx.fileRemaining = deflatedDataSize;
    ctx.readBufSize = deflatedDataSize <= ONE_SHOT_DEFLATE_MAX_COMPRESSED_BYTES
                          ? std::max(deflatedDataSize, SMALL_READ_BYTES)
                          : SMALL_READ_BYTES;
    HeapByteBuffer readBuffer = makeHeapByteBufferNoThrow(ctx.readBufSize);
    if (!readBuffer && ctx.readBufSize > SMALL_READ_BYTES) {
      ctx.readBufSize = SMALL_READ_BYTES;
      readBuffer = makeHeapByteBufferNoThrow(ctx.readBufSize);
    }
    ctx.readBuf = readBuffer.get();

    // `data` holds the entire output, so back-references resolve inside it and
    // no 32KB window is allocated.
    InflateStream inflate;
    if (!readBuffer || !inflate.init(false)) {
      LOG_ERR("ZIP", "Failed to init inflate stream for %s", filename);
      return nullptr;
    }
    inflate.setFill(zipFillCallback, &ctx);
    if (!inflate.read(data.get(), inflatedDataSize)) {
      LOG_ERR("ZIP", "Failed to inflate file");
      return nullptr;
    }
  } else {
    LOG_ERR("ZIP", "Unsupported compression method");
    return nullptr;
  }

  if (trailingNullByte) data[inflatedDataSize] = '\0';
  if (size) *size = inflatedDataSize;
  return data.release();
}

bool ZipFile::readStoredFileToStream(const char* filename, Print& out) {
  const ScopedOpenClose zip{*this};
  if (!zip) return false;
  FileStatSlim stat = {};
  if (!loadFileStatSlim(filename, &stat)) return false;
  if (stat.method != ZIP_METHOD_STORED || stat.compressedSize != stat.uncompressedSize) {
    LOG_ERR("ZIP", "Optimizer entry must use STORE: %s", filename);
    return false;
  }
  const long offset = getDataOffset(stat);
  if (offset < 0 || !file.seek(offset)) return false;
  uint8_t buffer[256];
  size_t remaining = stat.uncompressedSize;
  while (remaining) {
    const size_t n = std::min(remaining, sizeof(buffer));
    if (file.read(buffer, n) != static_cast<int>(n) || out.write(buffer, n) != n) {
      LOG_ERR("ZIP", "Stored optimizer entry read/write failed: %s", filename);
      return false;
    }
    remaining -= n;
  }
  return true;
}

bool ZipFile::readFileToStream(const char* filename, Print& out, const size_t chunkSize, const bool allowEarlyStop) {
  const uint32_t started = micros();
  const ScopedOpenClose zip{*this};
  if (!zip) return false;

  FileStatSlim fileStat = {};
  if (!loadFileStatSlim(filename, &fileStat)) return false;

  const long fileOffset = getDataOffset(fileStat);
  if (fileOffset < 0) return false;

  file.seek(fileOffset);
  const auto deflatedDataSize = fileStat.compressedSize;
  const auto inflatedDataSize = fileStat.uncompressedSize;
  const uint32_t lookupUs = micros() - started;
  uint32_t readInflateUs = 0;
  uint32_t writeUs = 0;

  if (fileStat.method == ZIP_METHOD_STORED) {
    // no deflation, just read content
    const auto buffer = static_cast<uint8_t*>(malloc(chunkSize));
    if (!buffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for buffer");
      return false;
    }

    size_t remaining = inflatedDataSize;
    while (remaining > 0) {
      const uint32_t readStarted = micros();
      const int readResult = file.read(buffer, remaining < chunkSize ? remaining : chunkSize);
      readInflateUs += micros() - readStarted;
      if (readResult <= 0) {
        LOG_ERR("ZIP", "Could not read more stored bytes: %d", readResult);
        free(buffer);
        return false;
      }
      const size_t dataRead = static_cast<size_t>(readResult);

      const uint32_t writeStarted = micros();
      const size_t written = out.write(buffer, dataRead);
      writeUs += micros() - writeStarted;
      if (written != dataRead) {
        free(buffer);
        if (allowEarlyStop) return true;
        LOG_ERR("ZIP", "Failed to write all output bytes to stream");
        return false;
      }
      remaining -= dataRead;
    }

    free(buffer);
    LOG_DBG("ZIP", "Stream %s: lookup=%uus read=%uus write=%uus bytes=%u", filename, static_cast<unsigned>(lookupUs),
            static_cast<unsigned>(readInflateUs), static_cast<unsigned>(writeUs),
            static_cast<unsigned>(inflatedDataSize));
    return true;
  }

  if (fileStat.method == ZIP_METHOD_DEFLATED) {
    ZipInflateCtx ctx;
    ctx.file = &file;
    ctx.fileRemaining = deflatedDataSize;

    auto* fileReadBuffer = static_cast<uint8_t*>(malloc(chunkSize));
    if (!fileReadBuffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for zip file read buffer (free=%u, maxAlloc=%u, chunk=%zu)",
              ESP.getFreeHeap(), ESP.getMaxAllocHeap(), chunkSize);
      return false;
    }

    auto* outputBuffer = static_cast<uint8_t*>(malloc(chunkSize));
    if (!outputBuffer) {
      LOG_ERR("ZIP", "Failed to allocate memory for output buffer (free=%u, maxAlloc=%u, chunk=%zu)", ESP.getFreeHeap(),
              ESP.getMaxAllocHeap(), chunkSize);
      free(fileReadBuffer);
      return false;
    }

    ctx.readBuf = fileReadBuffer;
    ctx.readBufSize = chunkSize;

    InflateStream inflate;
    if (!inflate.init(true)) {
      LOG_ERR("ZIP", "Failed to init inflate stream for %s (free=%u, maxAlloc=%u, chunk=%zu)", filename,
              ESP.getFreeHeap(), ESP.getMaxAllocHeap(), chunkSize);
      free(outputBuffer);
      free(fileReadBuffer);
      return false;
    }
    inflate.setFill(zipFillCallback, &ctx);

    bool success = false;
    size_t totalProduced = 0;

    while (true) {
      size_t produced;
      const uint32_t inflateStarted = micros();
      const InflateStream::Status status = inflate.readAtMost(outputBuffer, chunkSize, &produced);
      readInflateUs += micros() - inflateStarted;

      totalProduced += produced;
      if (totalProduced > static_cast<size_t>(inflatedDataSize)) {
        LOG_ERR("ZIP", "Decompressed size exceeds expected (%zu > %zu)", totalProduced,
                static_cast<size_t>(inflatedDataSize));
        break;
      }

      if (produced > 0) {
        const uint32_t writeStarted = micros();
        const size_t written = out.write(outputBuffer, produced);
        writeUs += micros() - writeStarted;
        if (written != produced) {
          if (allowEarlyStop) {
            success = true;
          } else {
            LOG_ERR("ZIP", "Failed to write all output bytes to stream");
          }
          break;
        }
      }

      if (status == InflateStream::Status::Done) {
        if (totalProduced != static_cast<size_t>(inflatedDataSize)) {
          LOG_ERR("ZIP", "Decompressed size mismatch (expected %zu, got %zu)", static_cast<size_t>(inflatedDataSize),
                  totalProduced);
          break;
        }
        success = true;
        break;
      }

      if (status == InflateStream::Status::Error) {
        LOG_ERR("ZIP", "Decompression failed");
        break;
      }
      // InflateStream::Status::Ok: output buffer full, continue
    }

    free(outputBuffer);
    free(fileReadBuffer);
    LOG_DBG("ZIP", "Stream %s: ok=%d lookup=%uus read/inflate=%uus write=%uus bytes=%u", filename, success,
            static_cast<unsigned>(lookupUs), static_cast<unsigned>(readInflateUs), static_cast<unsigned>(writeUs),
            static_cast<unsigned>(totalProduced));
    return success;  // inflate destructor frees the decompressor state + window
  }

  LOG_ERR("ZIP", "Unsupported compression method");
  return false;
}
