#include "allocations.hpp"

#include <cstdlib>
#include <new>
#include <string>
#include <vector>
#ifdef _WIN32
#include <malloc.h>
#endif

namespace {
thread_local bool enabled = false;
thread_local research::Allocations totals;
void record(std::size_t bytes) {
    if (enabled) {
        ++totals.count;
        totals.bytes += bytes;
    }
}
void* allocate(std::size_t size) {
    void* pointer = std::malloc(size ? size : 1);
    if (!pointer)
        throw std::bad_alloc();
    record(size);
    return pointer;
}
void* aligned_allocate(std::size_t size, std::size_t alignment) {
#ifdef _WIN32
    void* pointer = _aligned_malloc(size ? size : 1, alignment);
#else
    void* pointer = nullptr;
    if (posix_memalign(&pointer, alignment, size ? size : 1))
        pointer = nullptr;
#endif
    if (!pointer)
        throw std::bad_alloc();
    record(size);
    return pointer;
}
void aligned_free(void* pointer) {
#ifdef _WIN32
    _aligned_free(pointer);
#else
    std::free(pointer);
#endif
}
} // namespace
namespace research {
void allocation_start() {
    totals = {};
    enabled = true;
}
Allocations allocation_stop() {
    enabled = false;
    return totals;
}
} // namespace research

void* operator new(std::size_t size) {
    return allocate(size);
}
void* operator new[](std::size_t size) {
    return allocate(size);
}
void operator delete(void* pointer) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, std::size_t) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer, std::size_t) noexcept {
    std::free(pointer);
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    return aligned_allocate(size, static_cast<std::size_t>(alignment));
}
void* operator new[](std::size_t size, std::align_val_t alignment) {
    return aligned_allocate(size, static_cast<std::size_t>(alignment));
}
void operator delete(void* pointer, std::align_val_t) noexcept {
    aligned_free(pointer);
}
void operator delete[](void* pointer, std::align_val_t) noexcept {
    aligned_free(pointer);
}
void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    aligned_free(pointer);
}
void operator delete[](void* pointer, std::size_t, std::align_val_t) noexcept {
    aligned_free(pointer);
}

#define RESEARCH_NOTHROW_NEW(signature, expression)                                                \
    void* signature noexcept {                                                                     \
        try {                                                                                      \
            return expression;                                                                     \
        } catch (...) {                                                                            \
            return nullptr;                                                                        \
        }                                                                                          \
    }
RESEARCH_NOTHROW_NEW(operator new(std::size_t size, const std::nothrow_t&), allocate(size))
RESEARCH_NOTHROW_NEW(operator new[](std::size_t size, const std::nothrow_t&), allocate(size))
RESEARCH_NOTHROW_NEW(operator new(std::size_t size,
                                  std::align_val_t alignment,
                                  const std::nothrow_t&),
                     aligned_allocate(size, static_cast<std::size_t>(alignment)))
RESEARCH_NOTHROW_NEW(operator new[](std::size_t size,
                                    std::align_val_t alignment,
                                    const std::nothrow_t&),
                     aligned_allocate(size, static_cast<std::size_t>(alignment)))
#undef RESEARCH_NOTHROW_NEW
void operator delete(void* pointer, const std::nothrow_t&) noexcept {
    std::free(pointer);
}
void operator delete[](void* pointer, const std::nothrow_t&) noexcept {
    std::free(pointer);
}
void operator delete(void* pointer, std::align_val_t, const std::nothrow_t&) noexcept {
    aligned_free(pointer);
}
void operator delete[](void* pointer, std::align_val_t, const std::nothrow_t&) noexcept {
    aligned_free(pointer);
}

namespace {
const void* volatile escaped_probe = nullptr;
struct CoverageProbe {
    CoverageProbe() {
        // A direct-new selfcheck alone misses a dynamically linked library's bypass.
        research::allocation_start();
        {
            std::string text(80, 'x');
            std::vector<std::size_t> values(7);
            escaped_probe = text.data();
            escaped_probe = values.data();
            const auto counts = research::allocation_stop();
            if (counts.count < 2 || counts.bytes < 81 + 7 * sizeof(std::size_t))
                std::abort();
        }
    }
} coverage_probe;
} // namespace
