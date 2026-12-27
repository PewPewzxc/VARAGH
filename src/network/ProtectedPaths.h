#pragma once

#include <ctype.h>
#include <string.h>
#include <strings.h>

#include <algorithm>
#include <string>

// From CrossPoint #3824 and #4263.
// Credential stores no web request may read or write: their passwords are
// obfuscated with a device key, so the files must stay on the device. Mirrors the
// getFilePath() of WifiCredentialStore, OpdsServerStore and KOReaderCredentialStore.
// Prefix match, so temp/backup siblings and the old wifi.bin are covered too.
namespace protectedpaths {

inline constexpr const char* SENSITIVE_FILES[] = {"/.crosspoint/wifi.", "/.crosspoint/opds.json",
                                                  "/.crosspoint/koreader.json", "/.crosspoint/hotspot."};

// SdFat also opens a name by its generated 8.3 alias (".crosspoint" is
// CROSSP~1), which no spelling check can map back to the long name.
inline bool isShortAlias(const char* first, const char* last) {
  const char* tilde = static_cast<const char*>(memchr(first, '~', static_cast<size_t>(last - first)));
  if (!tilde || tilde + 1 >= last) return false;
  const char* dot = static_cast<const char*>(memchr(first, '.', static_cast<size_t>(last - first)));
  const char* baseEnd = dot ? dot : last;
  if (baseEnd - first > 8 || (dot && last - dot - 1 > 3)) return false;
  // Past ~9 SdFat numbers its aliases ~HHHH, which may start with a letter.
  return isdigit(static_cast<unsigned char>(tilde[1])) ||
         (baseEnd - tilde == 5 && std::all_of(tilde + 1, baseEnd, [](unsigned char c) { return isxdigit(c); }));
}

// With `includeParents` a folder that holds a credential store counts too: deleting
// or renaming that folder would reach the store through a path no check knows.
inline bool isSensitivePath(const char* path, const bool includeParents = false) {
  // Canonicalise first ("//", "/./" and ".." would otherwise dodge the prefix
  // match while still opening the same file).
  std::string canon;
  canon.reserve(strlen(path) + 1);
  int depth = 0;
  for (const char* seg = path; *seg;) {
    while (*seg == '/') seg++;
    const char* end = strchr(seg, '/');
    const size_t len = end ? static_cast<size_t>(end - seg) : strlen(seg);
    if (len == 2 && seg[0] == '.' && seg[1] == '.') {
      const size_t slash = canon.rfind('/');
      canon.erase(slash == std::string::npos ? 0 : slash);
      if (depth > 0) depth--;
    } else {
      // SdFat skips leading spaces and drops trailing dots and spaces when it
      // opens a name, so compare the name it would actually open.
      const char* first = seg;
      const char* last = seg + len;
      while (first < last && *first == ' ') first++;
      while (last > first && (last[-1] == '.' || last[-1] == ' ')) last--;
      // The stores sit two levels deep; an alias further down cannot reach one.
      if (depth < 2 && isShortAlias(first, last)) return true;
      if (first < last) {
        canon += '/';
        canon.append(first, static_cast<size_t>(last - first));
        depth++;
      }
    }
    seg += len;
  }
  for (const char* file : SENSITIVE_FILES) {
    // FAT names are case-insensitive.
    if (strncasecmp(canon.c_str(), file, strlen(file)) == 0) return true;
    if (includeParents && canon.size() < strlen(file) && file[canon.size()] == '/' &&
        strncasecmp(canon.c_str(), file, canon.size()) == 0) {
      return true;
    }
  }
  return false;
}

// A path segment as SdFat opens it: no leading spaces, no trailing dots or spaces.
// Without this "/ .crosspoint" passes a check for names that start with a dot.
inline std::string openedName(const char* segment) {
  while (*segment == ' ') segment++;
  std::string name(segment);
  while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
  return name;
}

// Names a file manager leaves out: hidden ones unless `showHidden`, and system folders unless `allowSystem`.
inline bool isProtectedName(const char* segment, const bool showHidden, const bool allowSystem = false) {
  const std::string name = openedName(segment);
  return name.empty() || (!showHidden && name.front() == '.') ||
         (!allowSystem && (strcasecmp(name.c_str(), "System Volume Information") == 0 ||
                           strcasecmp(name.c_str(), "XTCache") == 0));
}

// Every segment counts, so a hidden folder also protects what is inside it.
inline bool hasProtectedName(const char* path, const bool showHidden, const bool allowSystem = false) {
  for (const char* seg = path; *seg;) {
    if (*seg == '/') {
      seg++;
      continue;
    }
    const size_t len = strcspn(seg, "/");
    if (isProtectedName(std::string(seg, len).c_str(), showHidden, allowSystem)) return true;
    seg += len;
  }
  return false;
}

}  // namespace protectedpaths
