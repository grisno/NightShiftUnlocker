#pragma once
#include "../common.hpp"
struct fat_header { uint32_t magic; uint32_t nfat_arch; };
struct fat_arch { cpu_type_t cputype; int32_t cpusubtype; uint32_t offset; uint32_t size; uint32_t align; };
static constexpr uint32_t FAT_MAGIC=0xcafebabeU;
static constexpr uint32_t FAT_CIGAM=0xbebafecaU;
