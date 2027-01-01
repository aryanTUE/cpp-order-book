#pragma once 

#include <memory>

#ifdef ORDERBOOK_TRACK_ALLOCATIONS
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#endif

namespace ob::detail {

#ifdef ORDERBOOK_TRACK_ALLOCATIONS

struct AllocationStats {
    std::size_t live_bytes = 0;
    std::size_t peak_bytes = 0; 
    std::size_t allocation_calls = 0;

    void start_phase() noexcept {
        peak_bytes = live_bytes; 
        allocation_calls = 0; 
    }
};

// The memory benchmark owns one book at a time on a single thread
inline AllocationStats book_allocations;

template <class T>
class BookAllocator {
public:
    using value_type = T;

    BookAllocator() noexcept = default; 

    template <class U>
    BookAllocator(const BookAllocator<U>&) noexcept {}

    [[nodiscard]] T* allocate(std::size_t count) {
        auto* storage = std::allocator<T>{}.allocate(count);
        auto& stats = book_allocations;
        stats.live_bytes += count * sizeof(T);
        stats.peak_bytes = std::max(stats.peak_bytes, stats.live_bytes);
        ++stats.allocation_calls;
        return storage;
    }

    void deallocate(T* storage, std::size_t count) noexcept {
        const auto bytes = count * sizeof(T);
        if (bytes > book_allocations.live_bytes) {
            std::abort();
        }

        book_allocations.live_bytes -= bytes;
        std::allocator<T>{}.deallocate(storage, count);
    }

    template <class U>
    bool operator==(const BookAllocator<U>&) const noexcept {
        return true; 
    }
};

#else

template <class T>
using BookAllocator = std::allocator<T>; 

#endif

} // namespace ob::detail
