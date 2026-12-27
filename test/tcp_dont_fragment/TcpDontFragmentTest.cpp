#include <gtest/gtest.h>

#include <array>

#include "network/TcpDontFragment.h"

namespace {
using Header = std::array<uint8_t, 20>;

uint16_t sumOf(const Header& header) {
  uint32_t sum = 0;
  for (size_t i = 0; i < header.size(); i += 2) sum += (header[i] << 8) | header[i + 1];
  while (sum >> 16) sum = (sum & 0xffff) + (sum >> 16);
  return static_cast<uint16_t>(sum);
}

Header headerWith(const uint8_t protocol, const uint8_t id) {
  Header header = {0x45, 0, 0, 60, 0, id, 0, 0, 64, protocol, 0, 0, 192, 168, 43, 7, 140, 82, 121, 3};
  const uint16_t checksum = static_cast<uint16_t>(~sumOf(header));
  header[10] = static_cast<uint8_t>(checksum >> 8);
  header[11] = static_cast<uint8_t>(checksum);
  return header;
}
}  // namespace

TEST(TcpDontFragment, SetsTheFlagAndKeepsTheChecksumRight) {
  for (int id = 0; id < 256; ++id) {
    Header header = headerWith(6, static_cast<uint8_t>(id));
    markTcpDontFragment(header.data(), header.size());
    EXPECT_EQ(header[6], 0x40);
    EXPECT_EQ(sumOf(header), 0xffff);
  }
}

TEST(TcpDontFragment, LeavesEverythingElseAlone) {
  Header udp = headerWith(17, 1);
  const Header before = udp;
  markTcpDontFragment(udp.data(), udp.size());
  EXPECT_EQ(udp, before);

  Header fragment = headerWith(6, 1);
  fragment[6] = 0x20;
  const Header fragmentBefore = fragment;
  markTcpDontFragment(fragment.data(), fragment.size());
  EXPECT_EQ(fragment, fragmentBefore);

  Header truncated = headerWith(6, 1);
  const Header truncatedBefore = truncated;
  markTcpDontFragment(truncated.data(), 12);
  EXPECT_EQ(truncated, truncatedBefore);
}
