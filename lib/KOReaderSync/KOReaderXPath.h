#pragma once

#include <string>

// Since August 2026 KOReader writes the two body steps of a position with an index:
// /body[1]/DocFragment[3]/body[1]/p[2]. Everything here expects the older form without it.
// From CrossPoint #4688.
inline void normalizeEpubBodies(std::string& xpath) {
  if (xpath.rfind("/body[1]/DocFragment[", 0) == 0) xpath.erase(5, 3);
  if (xpath.rfind("/body/DocFragment[", 0) != 0) return;
  const size_t inner = xpath.find(']') + 1;
  if (inner == 0 || xpath.compare(inner, 8, "/body[1]") != 0) return;
  const char next = inner + 8 < xpath.size() ? xpath[inner + 8] : '/';
  if (next == '/' || next == '.') xpath.erase(inner + 5, 3);
}
