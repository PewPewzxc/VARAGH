#pragma once

#include <cstdint>

namespace LowBattery {

// The warning already given: 0 none, 1 at 10 %, 2 at 5 %. Each comes once, until the battery was charged again.
constexpr uint8_t nextWarning(const uint8_t given, const uint16_t percent, const bool usbConnected) {
  if (usbConnected || percent > 15) return 0;
  const uint8_t due = percent == 0 ? 0 : percent <= 5 ? 2 : percent <= 10 ? 1 : 0;  // 0 % = could not be read
  return due > given ? due : given;
}

}  // namespace LowBattery
