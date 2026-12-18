// Heap allocations and reallocations since the start of the process, for the
// frame budget. Port of the counting global allocator of
// examples/showcase/src/main.rs: this binary replaces operator new, counts
// each allocation and forwards to the C allocator, exactly as the reference
// wraps the system allocator.

#pragma once

#include <cstdint>

namespace fluido::showcase {

/// Heap allocations since program start. A growing container counts as one
/// allocation, like the reallocation it becomes in the reference.
std::uint64_t allocations();

}  // namespace fluido::showcase
