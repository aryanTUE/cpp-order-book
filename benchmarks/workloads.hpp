#pragma once

#include "orderbook/contract.hpp"

#include <array>
#include <cstddef>
#include <random>
#include <utility>
#include <vector>

namespace ob::bench {

inline constexpr unsigned seed = 42; 
inline constexpr int updates_per_pass = 4096;

enum class Action { Overwrite, Insert, Delete };
enum class RankSelection { NearTop, Uniform };

struct Update {
    Side side;
    Price price;
    Qty qty;
};

using Snapshot = std::array<std::vector<Level>, 2>;

struct Trace {
    std::vector<Update> updates;
    std::vector<Update> undo;
    std::vector<std::array<Level, 2>> expected_best;
    Snapshot final_book;
};

inline Snapshot make_snapshot(std::size_t depth) {
    Snapshot snapshot;
    for (std::size_t rank = 0; rank < depth; ++rank) {
        const auto offset = 2 * static_cast<Price>(rank); 
        snapshot[0].push_back({100000 - offset, 1});
        snapshot[1].push_back({100010 + offset, 1});
    }

    return snapshot;
}

inline Trace make_trace(Snapshot model, bool churn, RankSelection ranks) {
    Trace trace; 
    std::mt19937 rng(seed);
    std::bernoulli_distribution choose_bid(0.5);
    std::geometric_distribution<std::size_t> near_top(1.0 / 6.0);
    std::uniform_int_distribution<Qty> positive_qty(1, 100);

    using enum Action;
    std::array actions{Overwrite, Overwrite, Overwrite, Overwrite}; 
    if (churn) {
        actions = {Overwrite, Overwrite, Insert, Delete}; 
    }

    for (int group = 0; group < updates_per_pass / 4; ++group) {
        std::shuffle(actions.begin(), actions.end(), rng); 
        const Side side = choose_bid(rng) ? Side::Bid : Side::Ask; 
        auto& levels = model[side == Side::Bid ? 0 : 1]; 

        for (const Action action : actions) {
            const auto rank = ranks == RankSelection::Uniform 
                ? std::uniform_int_distribution<std::size_t>{0, levels.size() - 1}(rng)
                : std::min(near_top(rng), levels.size() - 1); 
            
            auto it = levels.begin() + static_cast<std::ptrdiff_t>(rank); 

            Price price = it -> price;
            Qty previous_qty = it -> qty; 
            Qty qty = 0; 

            switch (action) {
            case Overwrite:
                qty = positive_qty(rng); 
                if (qty == previous_qty) {
                    ++qty;
                }
                it -> qty = qty; 
                break;
            case Insert: {
                // Find the first vacant tick behind the selected level
                const Price tick = side == Side::Bid ? -1 : 1; // choosing direction
                price += tick; 
                ++it;
                
                while (it != levels.end() && it -> price == price) {
                    price += tick;
                    ++it; 
                }
                
                qty = positive_qty(rng); 
                previous_qty = 0; 
                levels.insert(it, {price, qty}); 
                break;  
            }
            case Delete:
                levels.erase(it); 
                break;
            }

            trace.updates.push_back({side, price, qty});
            trace.undo.push_back({side, price, previous_qty});
            if (churn) {
                trace.expected_best.push_back({model[0].front(), model[1].front()});
            }
        }
    }

    std::reverse(trace.undo.begin(), trace.undo.end()); 
    trace.final_book = std::move(model); 
    return trace;
}

template <ob::OrderBook Book> 
bool matches_snapshot(const Book& book, const Snapshot& expected) {
    for (std::size_t i = 0; i < expected.size(); ++i) {
        const Side side = i == 0 ? Side::Bid : Side::Ask;
        std::vector<Level> actual(expected[i].size()); 
        
        if (book.size(side) != expected[i].size() || book.top_n(side, actual) != actual.size() 
            || actual != expected[i]) {
            return false; 
        }
    }

    return true; 
}

} // namespace ob::bench
