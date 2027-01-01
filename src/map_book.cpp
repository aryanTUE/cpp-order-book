#include "orderbook/map_book.hpp"

#include <cassert>

static_assert(ob::OrderBook<ob::MapBook>);

namespace ob {

MapBook::MapBook(const BookConfig&) {}

void MapBook::load_snapshot(std::span<const Level> bids, std::span<const Level> asks) {
    decltype(bids_) new_bids;
    decltype(asks_) new_asks; 

    for (const Level& level : bids) {
        new_bids.emplace(level.price, level.qty);
    }

    for (const Level& level : asks) {
        new_asks.emplace(level.price, level.qty);
    }

    bids_.swap(new_bids);
    asks_.swap(new_asks);
}

void MapBook::apply(Side side, Price price, Qty qty) {
    assert(qty >= 0); 
    auto& levels = side == Side::Bid ? bids_ : asks_; // reference alias, we choose bids or asks depending on parameter passed

    if (qty == 0) {
        levels.erase(price); 
    } else {
        levels.insert_or_assign(price, qty);
    }
}

std::optional<Level> MapBook::best(Side side) const {
    const auto& levels = side == Side::Bid ? bids_ : asks_; 
    if (levels.empty()) return std::nullopt; 

    const auto& entry = side == Side::Bid ? *levels.rbegin() : *levels.begin(); 
    return Level{entry.first, entry.second}; 
}

std::size_t MapBook::size(Side side) const {
    const auto& levels = side == Side::Bid ? bids_ : asks_; 
    return levels.size(); 
}

Qty MapBook::qty_at(Side side, Price price) const {
    const auto& levels = side == Side::Bid ? bids_ : asks_; 
    const auto it = levels.find(price); 
    return it == levels.end() ? 0 : it -> second; // ::find() gives end of map if element is not in there
}

std::size_t MapBook::top_n(Side side, std::span<Level> out) const {
    std::size_t count = 0; 

    if (side == Side::Bid) {
        for (auto it = bids_.rbegin(); it != bids_.rend() && count < out.size(); ++it) {
            out[count++] = Level{it -> first, it -> second}; 
        }
    } else {
        for (auto it = asks_.begin(); it != asks_.end() && count < out.size(); ++it) {
            out[count++] = Level{it -> first, it -> second};
        }
    }

    return count; 
}

} // namespace ob
