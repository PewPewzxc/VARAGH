#pragma once

#include <string>

namespace FsHelpers {
inline bool hasJpgExtension(const std::string& name) { return name.ends_with(".jpg"); }
}  // namespace FsHelpers
