#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <span>

#include <tlx/container/btree_map.hpp>

#include "orderbook/contract.hpp"
#include "orderbook/detail/book_allocator.hpp"

namespace ob {

class BTreeBook {
public: 
    explicit BTreeBook(const BookConfig& config);

    void load_snapshot(std::span<const Level> bids, std::span<const Level> asks);
    void apply(Side side, Price price, Qty qty);

    std::optional<Level> best(Side side) const;
    std::size_t size(Side side) const;
    Qty qty_at(Side side, Price price) const;
    std::size_t top_n(Side side, std::span<Level> out) const;

private:
    template <class Compare>
    using SideTree = tlx::btree_map<Price, Qty, Compare, tlx::btree_default_traits<Price, std::pair<Price, Qty>>,
        detail::BookAllocator<std::pair<Price, Qty>>>;

    // Best price comes first on both sides
    SideTree<std::greater<Price>> bids_;
    SideTree<std::less<Price>> asks_; 
};

} // namespace ob
