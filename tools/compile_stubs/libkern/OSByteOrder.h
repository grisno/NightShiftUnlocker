#pragma once
#include <cstdint>
inline uint32_t OSSwapInt32(uint32_t x) { return __builtin_bswap32(x); }
