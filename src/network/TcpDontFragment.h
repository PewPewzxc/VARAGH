#pragma once

#include <cstddef>
#include <cstdint>

// Phone hotspots on IPv6-only mobile networks translate our IPv4 packets, and some drop the ones that
// allow fragmentation, so connections hang. lwIP never sets the flag itself. Idea from YACP (MIT).

// Sets "don't fragment" in an outgoing IPv4 header that carries TCP and corrects the header checksum.
inline void markTcpDontFragment(uint8_t* packet, const size_t length) {
  constexpr uint8_t TCP = 6;
  if (length < 20 || (packet[0] >> 4) != 4 || packet[9] != TCP) return;
  if (packet[6] != 0 || packet[7] != 0) return;  // Already set, or a fragment
  packet[6] = 0x40;
  uint32_t sum = static_cast<uint16_t>(~((packet[10] << 8) | packet[11])) + 0x4000u;
  sum = (sum & 0xffff) + (sum >> 16);
  packet[10] = static_cast<uint8_t>(~sum >> 8);
  packet[11] = static_cast<uint8_t>(~sum);
}

// Call after every Wi-Fi connection; does nothing when it is already in place.
void enableTcpDontFragment();
