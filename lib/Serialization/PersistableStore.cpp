#include "PersistableStore.h"

#include <HalStorage.h>
#include <Logging.h>

#include "BufferedFile.h"

namespace {
// The two calls ArduinoJson makes on a custom source, buffered so that each byte is not a card access.
struct JsonFileReader {
  serialization::BufferedFileReader in;
  int read() {
    uint8_t byte;
    return in.read(&byte, 1) == 1 ? byte : -1;
  }
  size_t readBytes(char* buffer, const size_t length) { return in.read(buffer, length); }
};
}  // namespace

bool PersistableStoreBase::writeDocToFile(const char* path, const JsonDocument& doc) {
  if (doc.overflowed()) {
    LOG_ERR("PERSIST", "Out of memory, keeping the previous %s", path);
    return false;
  }
  Storage.mkdir("/.crosspoint");
  const std::string tempPath = std::string(path) + ".tmp";
  HalFile file;
  bool ok = Storage.openFileForWrite("PERSIST", tempPath, file);
  if (ok) {
    uint8_t batch[256];
    file.beginWriteBatch(batch, sizeof(batch));
    ok = serializeJson(doc, file) == measureJson(doc);
    ok = file.endWriteBatch() && ok;
    ok = file.sync() && ok;
    ok = file.close() && ok;
  }
  if (ok && Storage.replaceFile(tempPath.c_str(), path)) return true;
  LOG_ERR("PERSIST", "Failed to write %s, keeping the previous one", path);
  Storage.remove(tempPath.c_str());
  return false;
}

bool PersistableStoreBase::readDocFromFile(const char* path, JsonDocument& doc, bool* unreadable) {
  if (unreadable) *unreadable = false;
  std::string readPath = path;
  if (!Storage.exists(path)) {
    readPath += ".bak";  // Left by a save that was cut off.
    if (!Storage.exists(readPath.c_str())) return false;  // Expected on first boot, not an error.
    if (Storage.rename(readPath.c_str(), path)) readPath = path;
  }

  HalFile file;
  bool damaged = false;
  if (Storage.openFileForRead("PERSIST", readPath, file)) {
    const size_t size = file.size();
    JsonFileReader reader{{file, 512}};
    const auto error = deserializeJson(doc, reader);
    if (!error) return true;
    LOG_ERR("PERSIST", "Cannot read %s: %s", readPath.c_str(), error.c_str());
    const bool cutShort = error == DeserializationError::IncompleteInput || error == DeserializationError::EmptyInput;
    damaged = error != DeserializationError::NoMemory && !(cutShort && reader.in.position() < size);
    file.close();
  }
  if (damaged) {
    // Out of the way of the next save, but still there to be repaired by hand.
    const std::string keptPath = std::string(path) + ".damaged";
    Storage.remove(keptPath.c_str());
    if (Storage.rename(readPath.c_str(), keptPath.c_str())) return false;
  }
  if (unreadable) *unreadable = true;
  return false;
}
