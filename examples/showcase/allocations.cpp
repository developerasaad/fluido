// The counting allocator of the showcase binary. Replaces operator new for
// the whole program, including the Fluido library linked into it, and counts
// every allocation. Port of the Counting global allocator in main.rs.

#include "allocations.hpp"

#include <atomic>
#include <cstdlib>
#include <new>

namespace {

std::atomic<std::uint64_t> g_allocations{0};

/// Runs the new handler, if one is installed, as the standard requires
/// before giving up.
template <typename F>
void* try_allocate(F&& retry) {
    void* p = retry();
    while (!p) {
        const std::new_handler handler = std::get_new_handler();
        if (!handler) {
            throw std::bad_alloc();
        }
        handler();
        p = retry();
    }
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    return p;
}

void* allocate(std::size_t size) {
    if (size == 0) {
        size = 1;
    }
    return try_allocate([size]() -> void* { return std::malloc(size); });
}

void* allocate_aligned(std::size_t size, std::size_t align) {
    if (size == 0) {
        size = 1;
    }
    return try_allocate([size, align]() -> void* {
#ifdef _MSC_VER
        return _aligned_malloc(size, align);
#else
        void* p = nullptr;
        return posix_memalign(&p, align, size) == 0 ? p : nullptr;
#endif
    });
}

void release(void* p, std::size_t align) {
    (void)align;
    if (!p) {
        return;
    }
#ifdef _MSC_VER
    (void)align;
    _aligned_free(p);
#else
    std::free(p);
#endif
}

}  // namespace

namespace fluido::showcase {

std::uint64_t allocations() {
    return g_allocations.load(std::memory_order_relaxed);
}

}  // namespace fluido::showcase

void* operator new(std::size_t size) {
    return allocate(size);
}

void* operator new[](std::size_t size) {
    return allocate(size);
}

void* operator new(std::size_t size, std::align_val_t align) {
    return allocate_aligned(size, static_cast<std::size_t>(align));
}

void* operator new[](std::size_t size, std::align_val_t align) {
    return allocate_aligned(size, static_cast<std::size_t>(align));
}

void operator delete(void* p) noexcept {
    std::free(p);
}

void operator delete[](void* p) noexcept {
    std::free(p);
}

void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}

void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}

void operator delete(void* p, std::align_val_t align) noexcept {
    release(p, static_cast<std::size_t>(align));
}

void operator delete[](void* p, std::align_val_t align) noexcept {
    release(p, static_cast<std::size_t>(align));
}

void operator delete(void* p, std::size_t, std::align_val_t align) noexcept {
    release(p, static_cast<std::size_t>(align));
}

void operator delete[](void* p, std::size_t, std::align_val_t align) noexcept {
    release(p, static_cast<std::size_t>(align));
}
