#pragma once
#include <cstddef>

namespace research {
struct Allocations {
    std::size_t count = 0;
    std::size_t bytes = 0;
};
#ifdef RESEARCH_ALLOCATIONS
void allocation_start();
Allocations allocation_stop();
#else
inline void allocation_start() {}
inline Allocations allocation_stop() {
    return {};
}
#endif
} // namespace research
