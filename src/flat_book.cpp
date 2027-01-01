#include "orderbook/flat_book.hpp"

#include <algorithm>
#include <cassert>

static_assert(ob::OrderBook<ob::FlatBook>);

namespace ob {

FlatBook::FlatBook(const BookConfig& config) : expected_levels_(config.expected_levels) {
    bids_.reserve(expected_levels_);
    asks_.reserve(expected_levels_);
}

std::size_t FlatBook::lower_bound_index(std::span<const Level> levels, Side side, Price price) {
    const auto comes_before = [side](Price lhs, Price rhs) {
        return side == Side::Bid ? lhs < rhs : lhs > rhs; 
    };

    const auto it = std::ranges::lower_bound(levels, price, comes_before, &Level::price); 
    return static_cast<std::size_t>(it - levels.begin()); 
}

void FlatBook::load_snapshot(std::span<const Level> bids, std::span<const Level> asks) {
    decltype(bids_) new_bids;
    decltype(asks_) new_asks; 

    new_bids.reserve(std::max(expected_levels_, bids.size()));
    new_asks.reserve(std::max(expected_levels_, asks.size()));
    
    // The snapshot is best first. Store each side worst first.
    new_bids.assign(bids.rbegin(), bids.rend());
    new_asks.assign(asks.rbegin(), asks.rend()); 

    bids_.swap(new_bids);
    asks_.swap(new_asks);
}

void FlatBook::apply(Side side, Price price, Qty qty) {
    assert(qty >= 0);
    auto& levels = side == Side::Bid ? bids_ : asks_; 
    const auto index = lower_bound_index(levels, side, price); 
    const auto position = levels.begin() + static_cast<std::ptrdiff_t>(index);
    const bool found = position != levels.end() && position -> price == price; 

    if (qty == 0) {
        if (found) {
            levels.erase(position);
        }
    } else if (found) {
        position -> qty = qty; 
    } else {
        levels.insert(position, Level{price, qty});
    }
}

std::optional<Level> FlatBook::best(Side side) const {
    const auto& levels = side == Side::Bid ? bids_ : asks_;
    if (levels.empty()) {
        return std::nullopt; 
    }

    return levels.back(); 
}

std::size_t FlatBook::size(Side side) const {
    const auto& levels = side == Side::Bid ? bids_ : asks_;
    return levels.size(); 
}

Qty FlatBook::qty_at(Side side, Price price) const {
    const auto& levels = side == Side::Bid ? bids_ : asks_;
    const auto index = lower_bound_index(levels, side, price); 
    if (index == levels.size() || levels[index].price != price) {
        return 0;
    }

    return levels[index].qty;
}

std::size_t FlatBook::top_n(Side side, std::span<Level> out) const { 
    const auto& levels = side == Side::Bid ? bids_ : asks_;
    const auto count = std::min(out.size(), levels.size());
    std::copy_n(levels.rbegin(), count, out.begin());
    return count;
}

} // namespace ob
