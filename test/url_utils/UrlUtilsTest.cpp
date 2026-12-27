#include <gtest/gtest.h>

#include "UrlUtils.h"

using UrlUtils::isForeignHost;
using UrlUtils::isForeignOrigin;

TEST(UrlUtils, OnlineChecksOfPhonesAreForeignHosts) {
  EXPECT_TRUE(isForeignHost("connectivitycheck.gstatic.com"));
  EXPECT_TRUE(isForeignHost("detectportal.firefox.com:80"));
  EXPECT_TRUE(isForeignHost("notlocal.com"));
  EXPECT_TRUE(isForeignHost("a.co"));
}

TEST(UrlUtils, AddressesOfTheReaderAreNotForeign) {
  for (const char* host : {"192.168.4.1", "192.168.4.1:80", "varagh.local", "Varagh.LOCAL:8080", "varagh",
                           "[fe80::1]:80", "", static_cast<const char*>(nullptr)}) {
    EXPECT_FALSE(isForeignHost(host)) << (host ? host : "null");
  }
}

TEST(UrlUtils, OnlyOurOwnPagesMaySendRequests) {
  EXPECT_FALSE(isForeignOrigin("http://192.168.1.7", "192.168.1.7"));
  EXPECT_FALSE(isForeignOrigin("http://varagh.fritz.box", "varagh.fritz.box"));
  EXPECT_FALSE(isForeignOrigin("", "192.168.1.7"));
  EXPECT_FALSE(isForeignOrigin("chrome-extension://abcdef", "192.168.1.7"));
  EXPECT_TRUE(isForeignOrigin("https://example.com", "192.168.1.7"));
  EXPECT_TRUE(isForeignOrigin("null", "192.168.1.7"));
}

TEST(UrlUtils, WithoutAHostOnlyLocalOriginsPass) {
  EXPECT_FALSE(isForeignOrigin("http://192.168.4.1", nullptr));
  EXPECT_FALSE(isForeignOrigin("http://varagh.local", nullptr));
  EXPECT_TRUE(isForeignOrigin("https://example.com", nullptr));
}
