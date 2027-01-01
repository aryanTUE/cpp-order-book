#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

#include "orderbook/contract.hpp"
#include "orderbook/detail/book_allocator.hpp"

namespace ob {

class FlatBook {
public: 
    explicit FlatBook(const BookConfig& config); 

    void load_snapshot(std::span<const Level> bids, std::span<const Level> asks); 
    void apply(Side side, Price price, Qty qty); 

    std::optional<Level> best(Side side) const;
    std::size_t size(Side side) const; 
    Qty qty_at(Side side, Price price) const;
    std::size_t top_n(Side side, std::span<Level> out) const; 

private:
    static std::size_t lower_bound_index(std::span<const Level> levels, Side side, Price price);

    // Both sides are stored worst to best
    std::vector<Level, detail::BookAllocator<Level>> bids_;
    std::vector<Level, detail::BookAllocator<Level>> asks_;
    std::size_t expected_levels_;
};

} // namespace ob
