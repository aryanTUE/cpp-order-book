#pragma once

#include <map>

#include "orderbook/contract.hpp"
#include "orderbook/detail/book_allocator.hpp"

namespace ob {

class MapBook {
public:
    explicit MapBook(const BookConfig& config);

    void load_snapshot(std::span<const Level> bids, std::span<const Level> asks); 
    void apply(Side side, Price price, Qty qty);

    std::optional<Level> best(Side side) const; 
    std::size_t size(Side side) const; 
    Qty qty_at(Side side, Price price) const; 
    std::size_t top_n(Side side, std::span<Level> out) const; 

private:
    using SideMap = std::map<Price, Qty, std::less<Price>, detail::BookAllocator<std::pair<const Price, Qty>>>;    

    SideMap bids_;
    SideMap asks_;
};

} // namespace ob

