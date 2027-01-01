#include "orderbook/btree_book.hpp"

#include <cassert>
#include <ranges>
#include <utility>

static_assert(ob::OrderBook<ob::BTreeBook>);

namespace ob {
namespace {

template <class Tree>
void apply_to(Tree& tree, Price price, Qty qty) {
    if (qty == 0) {
        tree.erase(price);
        return; 
    }

    auto it = tree.find(price);
    if (it != tree.end()) {
        it -> second = qty;
    } else {
        tree.insert2(price, qty);
    }
}

template <class Tree>
std::optional<Level> best_of(const Tree& tree) {
    if (tree.empty()) {
        return std::nullopt;
    }

    const auto it = tree.begin();
    return Level{it -> first, it -> second};
}

template <class Tree>
Qty quantity_at(const Tree& tree, Price price) {
    const auto it = tree.find(price);
    return it == tree.end() ? Qty{0} : it -> second;
}

template <class Tree>
std::size_t copy_top_levels(const Tree& tree, std::span<Level> out) {
    std::size_t count = 0;
    for (auto it = tree.begin(); count < out.size() && it != tree.end(); ++it) {
        out[count++] = Level{it -> first, it -> second};
    }

    return count;
}

} // namespace

BTreeBook::BTreeBook(const BookConfig&) {}

void BTreeBook::load_snapshot(std::span<const Level> bids, std::span<const Level> asks) {
    decltype(bids_) new_bids;
    decltype(asks_) new_asks;

    // Present each level in the key-value format TLX expects.
    const auto as_entry = [](const Level& level) {
        return std::pair<Price, Qty>{level.price, level.qty};
    };

    // The snapshots are already sorted in each tree's comparator order.
    if (!bids.empty()) {
        auto entries = bids | std::views::transform(as_entry);
        new_bids.bulk_load(entries.begin(), entries.end());
    }

    if (!asks.empty()) {
        auto entries = asks | std::views::transform(as_entry);
        new_asks.bulk_load(entries.begin(), entries.end());
    }

    bids_.swap(new_bids);
    asks_.swap(new_asks);
}

void BTreeBook::apply(Side side, Price price, Qty qty) {
    assert(qty >= 0); 
    if (side == Side::Bid) {
        apply_to(bids_, price, qty); 
    } else {
        apply_to(asks_, price, qty);
    }
}

std::optional<Level> BTreeBook::best(Side side) const {
    return side == Side::Bid ? best_of(bids_) : best_of(asks_);
}

std::size_t BTreeBook::size(Side side) const {
    return side == Side::Bid ? bids_.size() : asks_.size();
}

Qty BTreeBook::qty_at(Side side, Price price) const {
    return side == Side::Bid ? quantity_at(bids_, price) : quantity_at(asks_, price);
}

std::size_t BTreeBook::top_n(Side side, std::span<Level> out) const {
    return side == Side::Bid ? copy_top_levels(bids_, out) : copy_top_levels(asks_, out);
}

} // namespace ob
