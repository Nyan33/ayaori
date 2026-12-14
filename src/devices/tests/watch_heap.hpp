// SPDX-License-Identifier: GPL-3.0-only
// Test-only, include in one translation unit per executable.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <new>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace {
thread_local bool watching = false;
thread_local size_t allocatedBytes = 0;
thread_local long allocations = 0, frees = 0;
void* allocate(size_t n, size_t align = 0) {
    if (watching) { ++allocations; allocatedBytes += n; }
    n = std::max<size_t>(1,n);
    void* p;
    if (!align) p = std::malloc(n);
    else {
#ifdef _WIN32
        p = _aligned_malloc(n,align);
#else
        if (posix_memalign(&p,align,n)) p = nullptr;
#endif
    }
    if (!p) throw std::bad_alloc();
    return p;
}
void release(void* p, bool aligned = false) noexcept {
    if (watching && p) ++frees;
#ifdef _WIN32
    if (aligned) { _aligned_free(p); return; }
#else
    (void)aligned;
#endif
    std::free(p);
}
}
void* operator new(size_t n) { return allocate(n); }
void* operator new[](size_t n) { return allocate(n); }
void* operator new(size_t n, std::align_val_t a) { return allocate(n,size_t(a)); }
void* operator new[](size_t n, std::align_val_t a) { return allocate(n,size_t(a)); }
void* operator new(size_t n, const std::nothrow_t&) noexcept {
    try { return allocate(n); } catch(...) { return nullptr; }
}
void* operator new[](size_t n, const std::nothrow_t&) noexcept {
    try { return allocate(n); } catch(...) { return nullptr; }
}
void operator delete(void* p) noexcept { release(p); }
void operator delete[](void* p) noexcept { release(p); }
void operator delete(void* p, size_t) noexcept { release(p); }
void operator delete[](void* p, size_t) noexcept { release(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { release(p); }
void operator delete(void* p, std::align_val_t) noexcept { release(p,true); }
void operator delete[](void* p, std::align_val_t) noexcept { release(p,true); }
void operator delete(void* p, size_t, std::align_val_t) noexcept { release(p,true); }
void operator delete[](void* p, size_t, std::align_val_t) noexcept { release(p,true); }
