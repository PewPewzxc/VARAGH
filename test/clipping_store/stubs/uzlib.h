#pragma once
#include <cstdint>
inline uint32_t uzlib_crc32(const void* data, unsigned int length, uint32_t crc) {
  for (unsigned int i = 0; i < length; ++i) crc = crc * 31 + static_cast<const uint8_t*>(data)[i];
  return crc;
}
