#include <gtest/gtest.h>

#include "network/ProtectedPaths.h"

using protectedpaths::hasProtectedName;
using protectedpaths::isSensitivePath;
using protectedpaths::openedName;

TEST(ProtectedPaths, CredentialStoresAreSensitive) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/opds.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/koreader.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.json.tmp"));
  EXPECT_TRUE(isSensitivePath("/.CrossPoint/WIFI.json"));
}

TEST(ProtectedPaths, SpellingVariantsCannotDodgeTheMatch) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/./wifi.json"));
  EXPECT_TRUE(isSensitivePath("//.crosspoint//wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/plugins/../wifi.json"));
  EXPECT_TRUE(isSensitivePath(".crosspoint/opds.json"));
}

TEST(ProtectedPaths, NamesSdFatWouldTrimOrAliasStillMatch) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.json."));
  EXPECT_TRUE(isSensitivePath("/.crosspoint./wifi.json"));
  EXPECT_TRUE(isSensitivePath("/ .crosspoint/ wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint ./opds.json"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/wifi.json"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/WIFI~1.JSO"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1/WIFI~1.JSO"));
  EXPECT_TRUE(isSensitivePath("/CROSSP~1"));                 // WebDAV PROPFIND would list the stores
  EXPECT_FALSE(isSensitivePath("/Books/Photos/IMG~1.JPG"));  // too deep to reach a store
  EXPECT_FALSE(isSensitivePath("/Books/a~b.epub"));
}

TEST(ProtectedPaths, EverythingElseStaysReachable) {
  EXPECT_FALSE(isSensitivePath("/.crosspoint/settings.json"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/library.idx"));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/month-wallpaper.json"));
  EXPECT_FALSE(isSensitivePath("/.fonts/Noto/Noto_14.cpfont"));
  EXPECT_FALSE(isSensitivePath("/Books/wifi.json"));
}

TEST(ProtectedPaths, OldWifiFileIsSensitive) {
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.bin"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint/wifi.bin.bak"));
}

TEST(ProtectedPaths, OpenedNameMatchesWhatSdFatOpens) {
  EXPECT_EQ(openedName("  .crosspoint. ."), ".crosspoint");
  EXPECT_EQ(openedName("My book.epub"), "My book.epub");
  EXPECT_EQ(openedName("..."), "");
}

TEST(ProtectedPaths, HexAliasesOfTheStoresAreSensitive) {
  EXPECT_TRUE(isSensitivePath("/CRO~A1F3/wifi.json"));
  EXPECT_FALSE(isSensitivePath("/a~book.txt"));
}

TEST(ProtectedPaths, FoldersThatHoldAStoreCountOnlyWhenAsked) {
  EXPECT_FALSE(isSensitivePath("/.crosspoint"));
  EXPECT_TRUE(isSensitivePath("/.crosspoint", true));
  EXPECT_TRUE(isSensitivePath("/.CROSSPOINT/", true));
  EXPECT_FALSE(isSensitivePath("/.cross", true));
  EXPECT_FALSE(isSensitivePath("/.crosspoint/epub_123", true));
  EXPECT_FALSE(isSensitivePath("/Books", true));
}

TEST(ProtectedPaths, HiddenAndSystemNamesProtectTheirContents) {
  EXPECT_TRUE(hasProtectedName("/.fonts/a.cpfont", false));
  EXPECT_FALSE(hasProtectedName("/.fonts/a.cpfont", true));
  EXPECT_TRUE(hasProtectedName("/Books/system volume information/x", true));
  EXPECT_TRUE(hasProtectedName("/XTCACHE.", true));
  EXPECT_FALSE(hasProtectedName("/XTCache", true, true));
  EXPECT_FALSE(hasProtectedName("/Books/My book.epub", false));
  EXPECT_FALSE(hasProtectedName("/", false));
}
