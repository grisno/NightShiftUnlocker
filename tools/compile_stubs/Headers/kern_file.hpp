#pragma once
#include "../common.hpp"
using vnode_t = void*;
using vfs_context_t = void*;
inline vfs_context_t vfs_context_create(void*) { return reinterpret_cast<void*>(1); }
inline void vfs_context_rele(vfs_context_t) {}
inline int vnode_lookup(const char*, int, vnode_t *v, vfs_context_t) { *v=reinterpret_cast<void*>(1); return 0; }
inline void vnode_put(vnode_t) {}
namespace FileIO { inline int readFileData(void*, off_t, size_t, vnode_t, vfs_context_t) { return 0; } }
