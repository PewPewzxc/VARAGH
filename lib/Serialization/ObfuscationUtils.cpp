#include "ObfuscationUtils.h"

#include <Logging.h>
#include <base64.h>
#include <esp_mac.h>
#include <mbedtls/base64.h>

#include <array>
#include <cstring>
#include <limits>

namespace obfuscation {

namespace {
constexpr size_t HW_KEY_LEN = 6;
constexpr char VALIDATED_PREFIX[] = {'C', 'P', 'V', '1'};
constexpr size_t VALIDATED_PREFIX_LEN = sizeof(VALIDATED_PREFIX);
constexpr size_t CHECKSUM_LEN = 4;
constexpr uint32_t FNV_OFFSET_BASIS = 2166136261UL;
constexpr uint32_t FNV_PRIME = 16777619UL;

const uint8_t* getHwKey() {
  // Function-local static initialization is synchronized by C++, including
  // on dual-core S3 targets.
  static const std::array<uint8_t, HW_KEY_LEN> key = [] {
    std::array<uint8_t, HW_KEY_LEN> value{};
    esp_efuse_mac_get_default(value.data());
    return value;
  }();
  return key.data();
}

void appendUint32LE(std::string& data, uint32_t value) {
  data.push_back(static_cast<char>(value & 0xFF));
  data.push_back(static_cast<char>((value >> 8) & 0xFF));
  data.push_back(static_cast<char>((value >> 16) & 0xFF));
  data.push_back(static_cast<char>((value >> 24) & 0xFF));
}

uint32_t readUint32LE(const std::string& data, size_t offset) {
  return static_cast<uint32_t>(static_cast<uint8_t>(data[offset])) |
         (static_cast<uint32_t>(static_cast<uint8_t>(data[offset + 1])) << 8) |
         (static_cast<uint32_t>(static_cast<uint8_t>(data[offset + 2])) << 16) |
         (static_cast<uint32_t>(static_cast<uint8_t>(data[offset + 3])) << 24);
}

uint32_t updateFnv1a(uint32_t hash, const uint8_t byte) {
  hash ^= byte;
  hash *= FNV_PRIME;
  return hash;
}

uint32_t checksumForPlaintext(const std::string& plaintext) {
  uint32_t hash = FNV_OFFSET_BASIS;
  const uint8_t* key = getHwKey();
  for (size_t i = 0; i < HW_KEY_LEN; i++) {
    hash = updateFnv1a(hash, key[i]);
  }
  for (char c : plaintext) {
    hash = updateFnv1a(hash, static_cast<uint8_t>(c));
  }
  return hash;
}

bool hasValidatedPrefix(const std::string& data) {
  return data.size() >= VALIDATED_PREFIX_LEN && memcmp(data.data(), VALIDATED_PREFIX, VALIDATED_PREFIX_LEN) == 0;
}

bool decodeValidatedPayload(const std::string& payload, std::string& plaintext) {
  if (payload.size() < VALIDATED_PREFIX_LEN + CHECKSUM_LEN) {
    LOG_ERR("OBF", "Validated credential payload is too short");
    return false;
  }

  const size_t checksumOffset = VALIDATED_PREFIX_LEN;
  const uint32_t expectedChecksum = readUint32LE(payload, checksumOffset);
  plaintext = payload.substr(VALIDATED_PREFIX_LEN + CHECKSUM_LEN);
  if (checksumForPlaintext(plaintext) != expectedChecksum) {
    LOG_ERR("OBF", "Validated credential checksum mismatch");
    return false;
  }

  return true;
}
}  // namespace

void xorTransform(std::string& data) {
  const uint8_t* key = getHwKey();
  for (size_t i = 0; i < data.size(); i++) {
    data[i] ^= key[i % HW_KEY_LEN];
  }
}

void xorTransform(std::string& data, const uint8_t* key, size_t keyLen) {
  if (keyLen == 0 || key == nullptr) return;
  for (size_t i = 0; i < data.size(); i++) {
    data[i] ^= key[i % keyLen];
  }
}

String obfuscateToBase64(const std::string& plaintext) {
  if (plaintext.empty()) return "";
  std::string payload;
  payload.reserve(VALIDATED_PREFIX_LEN + CHECKSUM_LEN + plaintext.size());
  payload.append(VALIDATED_PREFIX, VALIDATED_PREFIX_LEN);
  appendUint32LE(payload, checksumForPlaintext(plaintext));
  payload += plaintext;
  xorTransform(payload);
  return base64::encode(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
}

std::string deobfuscateFromBase64(const char* encoded, DecodeStatus* status) {
  return deobfuscateFromBase64(encoded, std::numeric_limits<size_t>::max(), status);
}

std::string deobfuscateFromBase64(const char* encoded, const size_t maxPlaintextLength, DecodeStatus* status) {
  if (status) *status = DecodeStatus::INVALID;
  if (encoded == nullptr || encoded[0] == '\0') {
    if (status) *status = DecodeStatus::EMPTY;
    return "";
  }
  size_t encodedLen = strlen(encoded);
  // First call: get required output buffer size
  size_t decodedLen = 0;
  int ret = mbedtls_base64_decode(nullptr, 0, &decodedLen, reinterpret_cast<const unsigned char*>(encoded), encodedLen);
  if (ret != 0 && ret != MBEDTLS_ERR_BASE64_BUFFER_TOO_SMALL) {
    LOG_ERR("OBF", "Base64 decode size query failed (ret=%d)", ret);
    return "";
  }
  const size_t maxPayloadLength =
      maxPlaintextLength > std::numeric_limits<size_t>::max() - VALIDATED_PREFIX_LEN - CHECKSUM_LEN
          ? std::numeric_limits<size_t>::max()
          : maxPlaintextLength + VALIDATED_PREFIX_LEN + CHECKSUM_LEN;
  if (decodedLen > maxPayloadLength) {
    LOG_ERR("OBF", "Decoded credential exceeds %zu byte limit", maxPlaintextLength);
    if (status) *status = DecodeStatus::TOO_LONG;
    return "";
  }
  std::string result(decodedLen, '\0');
  ret = mbedtls_base64_decode(reinterpret_cast<unsigned char*>(&result[0]), decodedLen, &decodedLen,
                              reinterpret_cast<const unsigned char*>(encoded), encodedLen);
  if (ret != 0) {
    LOG_ERR("OBF", "Base64 decode failed (ret=%d)", ret);
    return "";
  }
  result.resize(decodedLen);

  xorTransform(result);
  if (hasValidatedPrefix(result)) {
    std::string plaintext;
    if (!decodeValidatedPayload(result, plaintext)) {
      return "";
    }
    if (plaintext.size() > maxPlaintextLength) {
      LOG_ERR("OBF", "Decoded credential exceeds %zu byte limit", maxPlaintextLength);
      if (status) *status = DecodeStatus::TOO_LONG;
      return "";
    }

    if (status) *status = DecodeStatus::VALIDATED;
    return plaintext;
  }

  if (result.size() > maxPlaintextLength) {
    LOG_ERR("OBF", "Decoded legacy credential exceeds %zu byte limit", maxPlaintextLength);
    if (status) *status = DecodeStatus::TOO_LONG;
    return "";
  }

  if (status) *status = DecodeStatus::LEGACY;
  return result;
}

}  // namespace obfuscation
