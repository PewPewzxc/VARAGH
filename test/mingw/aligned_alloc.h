// MinGW's C++ library has no std::aligned_alloc; its malloc is 16-byte aligned.
#pragma once
#ifdef __cplusplus
#include <cstdlib>
namespace std {
inline void* aligned_alloc(size_t, size_t size) { return ::malloc(size); }
}  // namespace std
#endif
